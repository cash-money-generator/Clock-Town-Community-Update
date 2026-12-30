// Tells the mod which keys and mouse buttons are held, and how far the triggers are pressed, because the game can't do
// that itself. It asks the library that the game itself uses, so it only hears what the game's own window hears.
typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
__declspec(dllimport) void* __stdcall GetModuleHandleA(const char* name);
__declspec(dllimport) void* __stdcall GetProcAddress(void* module, const char* name);

int _DllMainCRTStartup(void* module, u32 reason, void* reserved) {
    return 1;
}

static void* FindSdl(const char* name) {
    void* sdl = GetModuleHandleA("SDL2.dll");

    return (sdl != 0) ? GetProcAddress(sdl, name) : 0;
}
static void StayLoaded(void) {}
#else
#include "sdl_unix.h"
#endif

EXPORT u32 recomp_api_version = 1;

#define ACTIONS 32
#define NAME_MAX 32
#define KEYS 512
#define CODE_MOUSE 1000 // And the number of the button
#define CODE_WHEEL_UP 2000
#define CODE_WHEEL_DOWN 2001
#define EVENT_WHEEL 0x403

typedef struct {
    u32 type;
    u32 time;
    u32 window;
    u32 which;
    s32 x;
    s32 y;
} WheelEvent;

static const u8* (*sGetKeys)(s32* count);
static u32 (*sGetMouse)(s32* x, s32* y);
static s32 (*sGetKeyFromName)(const char* name);
static s32 (*sGetScancodeFromKey)(s32 key);
static s32 (*sGetScancodeFromName)(const char* name);
static s32 (*sIsMouseLocked)(void);
static void (*sAddWatch)(s32 (*watch)(void* data, WheelEvent* event), void* data);
static s32 (*sCount)(void);
static s32 (*sGetInstance)(s32 index);
static void* (*sFindController)(s32 instance);
static short (*sGetAxis)(void* controller, s32 axis);
static s32 (*sGetHint)(const char* name, s32 other);

static s32 sCodes[ACTIONS];
static volatile long sWheelUp;
static volatile long sWheelDown;
static s32 sWasLocked;

static s32 OnEvent(void* data, WheelEvent* event) {
    if (event->type == EVENT_WHEEL) {
        if (event->y > 0) {
            __sync_fetch_and_add(&sWheelUp, 1);
        } else if (event->y < 0) {
            __sync_fetch_and_add(&sWheelDown, 1);
        }
    }
    return 1;
}

static s32 Prepare(void) {
    static s32 sIsReady;

    if (sIsReady) {
        return 1;
    }
    *(void**)&sGetKeys = FindSdl("SDL_GetKeyboardState");
    *(void**)&sGetMouse = FindSdl("SDL_GetMouseState");
    *(void**)&sGetKeyFromName = FindSdl("SDL_GetKeyFromName");
    *(void**)&sGetScancodeFromKey = FindSdl("SDL_GetScancodeFromKey");
    *(void**)&sGetScancodeFromName = FindSdl("SDL_GetScancodeFromName");
    *(void**)&sIsMouseLocked = FindSdl("SDL_GetRelativeMouseMode");
    *(void**)&sAddWatch = FindSdl("SDL_AddEventWatch");
    *(void**)&sCount = FindSdl("SDL_NumJoysticks");
    *(void**)&sGetInstance = FindSdl("SDL_JoystickGetDeviceInstanceID");
    *(void**)&sFindController = FindSdl("SDL_GameControllerFromInstanceID");
    *(void**)&sGetAxis = FindSdl("SDL_GameControllerGetAxis");
    *(void**)&sGetHint = FindSdl("SDL_GetHintBoolean");
    if (!sGetKeys || !sGetMouse || !sGetKeyFromName || !sGetScancodeFromKey || !sGetScancodeFromName || !sIsMouseLocked ||
        !sAddWatch || !sCount || !sGetInstance || !sFindController || !sGetAxis || !sGetHint) {
        return 0;
    }
    StayLoaded();
    sAddWatch(OnEvent, 0);
    sIsReady = 1;
    return 1;
}

static s32 IsSame(const char* a, const char* b) {
    while ((*a != 0) && (((*a >= 'A') && (*a <= 'Z') ? *a + 32 : *a) == *b)) {
        a++;
        b++;
    }
    return (*a == 0) && (*b == 0);
}

static const struct { const char* name; s32 code; } sNames[] = {
    { "mouse left", CODE_MOUSE + 1 },     { "left mouse", CODE_MOUSE + 1 },    { "mouse 1", CODE_MOUSE + 1 },
    { "mouse right", CODE_MOUSE + 3 },    { "right mouse", CODE_MOUSE + 3 },   { "mouse 2", CODE_MOUSE + 3 },
    { "mouse middle", CODE_MOUSE + 2 },   { "middle mouse", CODE_MOUSE + 2 },  { "mouse 3", CODE_MOUSE + 2 },
    { "mouse 4", CODE_MOUSE + 4 },        { "mouse 5", CODE_MOUSE + 5 },       { "wheel up", CODE_WHEEL_UP },
    { "wheel down", CODE_WHEEL_DOWN },    { "shift", 225 },                    { "ctrl", 224 },
    { "control", 224 },                   { "alt", 226 },                      { "enter", 40 },
    { "esc", 41 },                        { "page up", 75 },                   { "page down", 78 },
};

// s32 keys_set(s32 action, const char* name): whether there is a key like that. An empty name is no key.
EXPORT void keys_set(u8* rdram, long long* registers) {
    u32 action = (u32)registers[4];
    u32 from = (u32)registers[5] - 0x80000000u;
    char name[NAME_MAX];
    s32 code = 0;
    s32 length = 0;
    s32 i;

    registers[2] = 0;
    if ((action >= ACTIONS) || ((u32)registers[5] < 0x80000000u) || !Prepare()) {
        return;
    }
    for (i = 0; i < 200; i++) {
        char c = (char)rdram[(from + i) ^ 3];

        if (c == 0) {
            break;
        }
        if (((c != ' ') || (length > 0)) && (length < (NAME_MAX - 1))) {
            name[length++] = c;
        }
    }
    while ((length > 0) && (name[length - 1] == ' ')) {
        length--;
    }
    name[length] = 0;
    if (length == 0) {
        sCodes[action] = 0;
        registers[2] = 1;
        return;
    }
    for (i = 0; i < (s32)(sizeof(sNames) / sizeof(sNames[0])); i++) {
        if (IsSame(name, sNames[i].name)) {
            code = sNames[i].code;
        }
    }
    if (code == 0) {
        s32 key = sGetKeyFromName(name); // What is written on the key, whatever the layout

        code = (key != 0) ? sGetScancodeFromKey(key) : 0;
        if (code == 0) {
            code = sGetScancodeFromName(name);
        }
    }
    sCodes[action] = code;
    registers[2] = code != 0;
}

// u32 keys_get(void): a bit for each action
EXPORT void keys_get(u8* rdram, long long* registers) {
    const u8* keys;
    u32 mouse;
    u32 held = 0;
    s32 count = 0;
    s32 up;
    s32 isTyping;
    s32 down;
    s32 i;

    registers[2] = 0;
    if (!Prepare()) {
        return;
    }
    up = (s32)__sync_lock_test_and_set(&sWheelUp, 0) > 0;
    down = (s32)__sync_lock_test_and_set(&sWheelDown, 0) > 0;
    // The game holds on to the mouse, except while a menu is open. With a mouse sensitivity of 0 it never does.
    if (sIsMouseLocked()) {
        sWasLocked = 1;
    } else if (sWasLocked) {
        return;
    }
    isTyping = sGetHint("MULTIPLAYER_TYPING", 0); // On Linux and Mac. On Windows the keys never get here then.
    keys = sGetKeys(&count);
    mouse = sGetMouse(0, 0);
    for (i = 0; i < ACTIONS; i++) {
        s32 code = sCodes[i];
        s32 isHeld = 0;

        if (code == CODE_WHEEL_UP) {
            isHeld = up;
        } else if (code == CODE_WHEEL_DOWN) {
            isHeld = down;
        } else if (code >= CODE_MOUSE) {
            isHeld = (mouse >> (code - CODE_MOUSE - 1)) & 1;
        } else if ((code > 0) && (code < count) && (keys != 0) && !isTyping) {
            isHeld = keys[code] != 0;
        }
        held |= isHeld ? (1u << i) : 0;
    }
    registers[2] = (s32)held;
}

#define AXIS_TRIGGER_LEFT 4
#define AXIS_TRIGGER_RIGHT 5

// 15 bits for the left one, and 15 for the right one
EXPORT void triggers_get(u8* rdram, long long* registers) {
    s32 left = 0;
    s32 right = 0;
    s32 count;
    s32 i;

    registers[2] = 0;
    if (!Prepare()) {
        return;
    }
    count = sCount();
    for (i = 0; i < count; i++) {
        s32 instance = sGetInstance(i);
        void* controller = (instance >= 0) ? sFindController(instance) : 0;

        if (controller != 0) {
            s32 value = sGetAxis(controller, AXIS_TRIGGER_LEFT);

            left = (value > left) ? value : left;
            value = sGetAxis(controller, AXIS_TRIGGER_RIGHT);
            right = (value > right) ? value : right;
        }
    }
    registers[2] = left | (right << 15);
}
