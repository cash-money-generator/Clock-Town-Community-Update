// Typing. While somebody types, the keys go into the message instead of into the game.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef long long s64;
typedef unsigned long long u64;

typedef struct {
    void* window;
    u32 message;
    u32 pad;
    u64 key;
    s64 info;
    u32 time;
    s32 x;
    s32 y;
} Message;

#define IMPORT __declspec(dllimport)
IMPORT void* __stdcall FindWindowExA(void* parent, void* after, const char* kind, const char* title);
IMPORT u32 __stdcall GetWindowThreadProcessId(void* window, u32* process);
IMPORT void* __stdcall SetWindowsHookExA(s32 kind, s64(__stdcall* hook)(s32, u64, s64), void* module, u32 thread);
IMPORT s64 __stdcall CallNextHookEx(void* hook, s32 code, u64 w, s64 l);
IMPORT s32 __stdcall TranslateMessage(const Message* message);
IMPORT short __stdcall GetKeyState(s32 key);
IMPORT u32 __stdcall GetCurrentProcessId(void);
IMPORT void* __stdcall GetModuleHandleA(const char* name);
IMPORT void* __stdcall GetProcAddress(void* module, const char* name);

#define HOOK_GET_MESSAGE 3
#define WM_NULL 0
#define WM_KEYDOWN 0x100
#define WM_KEYUP 0x101
#define WM_CHAR 0x102
#define KEY_REPEAT 0x40000000
#define KEY_BACKSPACE 8
#define KEY_ENTER 13
#define KEY_CONTROL 17
#define KEY_ESCAPE 27
#define KEY_OPEN 'T'

#define QUEUE 128 // A power of two
#define OPEN 1    // Told to the mod as if it were a letter

static volatile u8 sQueue[QUEUE];
static volatile u32 sWritten;
static volatile u32 sRead;
static volatile s32 sIsTyping; // 2 for a name, which begins with a key that is still held
static volatile u32 sStale; // Held since before, so it doesn't count
static s32 (*sIsMouseLocked)(void);
static s32 sWasLocked;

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

static s32 IsMenuOpen(void) {
    if (sIsMouseLocked == 0) {
        return 0;
    }
    if (sIsMouseLocked()) {
        sWasLocked = 1;
        return 0;
    }
    return sWasLocked; // The game holds on to the mouse, except while its own menu is open.
}

static s64 __stdcall OnMessage(s32 code, u64 isRemoved, s64 where) {
    Message* message = (Message*)where;

    if ((code != 0) || (isRemoved != 1)) {
        return CallNextHookEx(0, code, isRemoved, where);
    }
    if (message->message == WM_KEYUP) {
        if (message->key == sStale) {
            sStale = 0;
        }
    } else if (message->message == WM_KEYDOWN) {
        if (message->key == sStale) {
            message->message = WM_NULL;
        } else if (!sIsTyping) {
            if ((message->key == KEY_OPEN) && !(message->info & KEY_REPEAT) && !(GetKeyState(KEY_CONTROL) & 0x8000) &&
                !IsMenuOpen()) {
                Put(OPEN);
            }
        } else if ((message->key == KEY_ENTER) || (message->key == KEY_ESCAPE)) {
            Put((u8)message->key);
            sIsTyping = 0;
            sStale = (u32)message->key;
            message->message = WM_NULL;
        } else if ((sIsTyping == 2) && (message->info & KEY_REPEAT) && (message->key != KEY_BACKSPACE)) {
            message->message = WM_NULL;
        } else if (message->key == KEY_BACKSPACE) {
            Put(KEY_BACKSPACE);
            message->message = WM_NULL;
        } else {
            TranslateMessage(message); // Comes back as a letter
            message->message = WM_NULL;
        }
    } else if ((message->message == WM_CHAR) && sIsTyping) {
        u8 letter = Simplify((u32)message->key);

        if (letter != 0) {
            Put(letter);
        }
        message->message = WM_NULL;
    }
    return CallNextHookEx(0, code, isRemoved, where);
}

static void Prepare(void) {
    static s32 sIsReady;
    void* window = 0;
    void* sdl;
    u32 process;
    u32 thread;

    if (sIsReady) {
        return;
    }
    while ((window = FindWindowExA(0, window, "SDL_app", 0)) != 0) {
        thread = GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) {
            sdl = GetModuleHandleA("SDL2.dll");
            if (sdl != 0) {
                *(void**)&sIsMouseLocked = GetProcAddress(sdl, "SDL_GetRelativeMouseMode");
            }
            sIsReady = SetWindowsHookExA(HOOK_GET_MESSAGE, OnMessage, 0, thread) != 0;
            return;
        }
    }
}

// s32 chat_take(void): the next letter, 1 when it was asked to open, or 0
__declspec(dllexport) void chat_take(u8* rdram, s64* registers) {
    Prepare();
    registers[2] = 0;
    if (sRead != sWritten) {
        __sync_synchronize();
        registers[2] = sQueue[sRead % QUEUE];
        sRead++;
    }
}

// void chat_type(s32 isTyping)
__declspec(dllexport) void chat_type(u8* rdram, s64* registers) {
    if (((s32)registers[4] == 1) && !sIsTyping) {
        sStale = KEY_OPEN;
    }
    sIsTyping = (s32)registers[4];
}

// s32 chat_blocks(void): never needed here, because the game does not even hear of the keys
__declspec(dllexport) void chat_blocks(u8* rdram, s64* registers) { registers[2] = 0; }
