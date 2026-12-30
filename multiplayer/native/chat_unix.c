// Typing, on Linux and Mac. While somebody types, the keys go into the message instead of into the game.
//
// SDL shows us what happens before the game hears of it. The game also asks which keys are held, and that can't be
// changed here, so the mod lets go of the buttons itself while chat_blocks says so.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef long long s64;

#ifdef SDL_ON_WINDOWS // Only to try this out
__declspec(dllimport) void* __stdcall GetModuleHandleA(const char* name);
__declspec(dllimport) void* __stdcall GetProcAddress(void* module, const char* name);
#define EXPORT __declspec(dllexport)
static void* FindSdl(const char* name) { return GetProcAddress(GetModuleHandleA("SDL2.dll"), name); }
static void StayLoaded(void) {}
#else
#include "sdl_unix.h"
#endif

typedef union {
    u32 type;
    struct { u32 type, time, window; u8 isDown, repeat, pad[2]; s32 scancode, key; u16 mod; u16 pad2; u32 unused; } key;
    struct { u32 type, time, window; char text[32]; } text;
} Event;
typedef s32 (*Filter)(void* data, Event* event);

#define EVENT_KEYDOWN 0x300
#define EVENT_KEYUP 0x301
#define EVENT_TEXT 0x303
#define KEY_BACKSPACE 8
#define KEY_ENTER 13
#define KEY_ESCAPE 27
#define KEY_OPEN 't'
#define KEY_PAD_ENTER 0x40000058
#define MOD_NOT_A_LETTER 0xCC0 // Control, or the command key of a Mac
#define SETTLE_MS 150

#define QUEUE 128 // A power of two
#define OPEN 1    // Told to the mod as if it were a letter

static volatile u8 sQueue[QUEUE];
static volatile u32 sWritten;
static volatile u32 sRead;
static volatile s32 sIsTyping; // 2 for a name, which begins with a key that is still held
static volatile s32 sIsLettingGo; // Done, but maybe with a key still held
static volatile s32 sStale; // Held since before, so it doesn't count
static volatile s32 sIsSkipping; // The letter of a key that doesn't count
static volatile s32 sWantsText; // 1 to start, 2 to stop
static volatile u32 sLastKey;
static s32 sWasTextOn;
static s32 sWasLocked;

static Filter sOther;
static void* sOtherData;
static s32 (*sGetFilter)(Filter* filter, void** data);
static void (*sSetFilter)(Filter filter, void* data);
static s32 (*sIsMouseLocked)(void);
static void (*sStartText)(void);
static void (*sStopText)(void);
static s32 (*sIsTextOn)(void);
static const u8* (*sGetKeys)(s32* count);
static u32 (*sGetTicks)(void);
static s32 (*sSetHint)(const char* name, const char* value);

static void Put(u8 letter) {
    if ((sWritten - sRead) < QUEUE) {
        sQueue[sWritten % QUEUE] = letter;
        __sync_synchronize();
        sWritten++;
    }
}

// The game's letters have no accents.
static u8 Simplify(u32 letter) {
    static const char sLatin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";

    if ((letter >= 32) && (letter < 127)) {
        return (u8)letter;
    }
    if ((letter >= 0xC0) && (letter < 0x100)) {
        return (u8)sLatin[letter - 0xC0];
    }
    if ((letter == 0x2019) || (letter == 0xB4)) {
        return '\'';
    }
    return 0;
}

static void PutText(const char* text) {
    s32 i = 0;

    while ((i < 32) && (text[i] != 0)) {
        u32 letter = (u8)text[i++];
        s32 more = (letter >= 0xF0) ? 3 : ((letter >= 0xE0) ? 2 : ((letter >= 0xC0) ? 1 : 0));

        letter &= (more == 0) ? 0x7F : (0x3F >> more);
        while ((more > 0) && (i < 32) && ((text[i] & 0xC0) == 0x80)) {
            letter = (letter << 6) | (text[i++] & 0x3F);
            more--;
        }
        letter = Simplify(letter);
        if (letter != 0) {
            Put((u8)letter);
        }
    }
}

static s32 IsMenuOpen(void) {
    if (sIsMouseLocked()) {
        sWasLocked = 1;
        return 0;
    }
    return sWasLocked; // The game holds on to the mouse, except while its own menu is open.
}

static void StopTyping(void) {
    if (sIsTyping) {
        sIsLettingGo = 1;
        sIsTyping = 0;
        sWantsText = 2;
    }
}

// Whether the game may have it
static s32 Look(Event* event) {
    if (event->type == EVENT_KEYUP) {
        if (event->key.key == sStale) {
            sStale = 0;
        }
        sLastKey = sGetTicks();
    } else if (event->type == EVENT_KEYDOWN) {
        s32 key = (event->key.key == KEY_PAD_ENTER) ? KEY_ENTER : event->key.key;

        sIsSkipping = 0;
        if (sIsTyping || sIsLettingGo) {
            sLastKey = sGetTicks();
        }
        if ((sStale != 0) && (event->key.key == sStale)) {
            sIsSkipping = 1;
            return 0;
        }
        if (!sIsTyping) {
            if ((key == KEY_OPEN) && !event->key.repeat && !(event->key.mod & MOD_NOT_A_LETTER) && !IsMenuOpen()) {
                Put(OPEN);
            }
            return 1;
        }
        if ((key == KEY_ENTER) || (key == KEY_ESCAPE)) {
            Put((u8)key);
            sStale = event->key.key;
            StopTyping();
        } else if ((sIsTyping == 2) && event->key.repeat && (key != KEY_BACKSPACE)) {
            sIsSkipping = 1;
        } else if (key == KEY_BACKSPACE) {
            Put(KEY_BACKSPACE);
        }
        return 0; // A letter also comes as text.
    } else if ((event->type == EVENT_TEXT) && sIsTyping) {
        if (!sIsSkipping) {
            PutText(event->text.text);
        }
        return 0;
    }
    return 1;
}

static s32 OnEvent(void* data, Event* event) {
    s32 wants = sWantsText;

    if (wants != 0) {
        // Here, because a Mac only allows it from where the events come in. On a Steam Deck it also shows a keyboard.
        sWantsText = 0;
        if (wants == 1) {
            sWasTextOn = sIsTextOn();
            sStartText();
        } else if (!sWasTextOn) {
            sStopText();
        }
    }
    return Look(event) && ((sOther == 0) || sOther(sOtherData, event));
}

static s32 Prepare(void) {
    static s32 sIsReady;

    if (sIsReady) {
        return 1;
    }
    *(void**)&sGetFilter = FindSdl("SDL_GetEventFilter");
    *(void**)&sSetFilter = FindSdl("SDL_SetEventFilter");
    *(void**)&sIsMouseLocked = FindSdl("SDL_GetRelativeMouseMode");
    *(void**)&sStartText = FindSdl("SDL_StartTextInput");
    *(void**)&sStopText = FindSdl("SDL_StopTextInput");
    *(void**)&sIsTextOn = FindSdl("SDL_IsTextInputActive");
    *(void**)&sGetKeys = FindSdl("SDL_GetKeyboardState");
    *(void**)&sGetTicks = FindSdl("SDL_GetTicks");
    *(void**)&sSetHint = FindSdl("SDL_SetHint");
    if (!sGetFilter || !sSetFilter || !sIsMouseLocked || !sStartText || !sStopText || !sIsTextOn || !sGetKeys || !sGetTicks ||
        !sSetHint) {
        return 0;
    }
    StayLoaded();
    sIsReady = 1;
    if (!sGetFilter(&sOther, &sOtherData)) {
        sOther = 0;
    }
    sSetFilter(OnEvent, 0);
    return 1;
}

// s32 chat_take(void): the next letter, 1 when it was asked to open, or 0
EXPORT void chat_take(u8* rdram, s64* registers) {
    registers[2] = 0;
    if (Prepare() && (sRead != sWritten)) {
        __sync_synchronize();
        registers[2] = sQueue[sRead % QUEUE];
        sRead++;
    }
}

// void chat_type(s32 isTyping)
EXPORT void chat_type(u8* rdram, s64* registers) {
    s32 wants = (s32)registers[4];

    if (!Prepare()) {
        return;
    }
    if (wants == 0) {
        StopTyping();
        return;
    }
    if (!sIsTyping) {
        if (wants == 1) {
            sStale = KEY_OPEN;
        }
        sWantsText = 1;
        sLastKey = sGetTicks();
        sSetHint("MULTIPLAYER_TYPING", "1"); // For Keys and Mouse
    }
    sIsTyping = wants;
}

// s32 chat_blocks(void): whether the keyboard is busy with a message, so that the game shouldn't listen to it
EXPORT void chat_blocks(u8* rdram, s64* registers) {
    const u8* keys;
    s32 isBusy;
    s32 count = 0;
    s32 i;

    registers[2] = 0;
    if (!sIsTyping && !sIsLettingGo) {
        return;
    }
    isBusy = (sGetTicks() - sLastKey) < SETTLE_MS;
    keys = sGetKeys(&count);
    for (i = 0; i < count; i++) {
        isBusy |= keys[i] != 0;
    }
    if (!isBusy && !sIsTyping) {
        sIsLettingGo = 0;
        sSetHint("MULTIPLAYER_TYPING", "0");
    }
    registers[2] = isBusy;
}
