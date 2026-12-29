// Tells the mod which mouse buttons are held and how far the triggers are pressed, because the game can't do that itself.
// It only looks at the mouse while the game's own window is in front.
typedef unsigned char u8;
typedef unsigned int u32;
typedef void* HWND;

__declspec(dllimport) short __stdcall GetAsyncKeyState(int key);
__declspec(dllimport) HWND __stdcall GetForegroundWindow(void);
__declspec(dllimport) u32 __stdcall GetWindowThreadProcessId(HWND window, u32* process);
__declspec(dllimport) int __stdcall GetSystemMetrics(int index);
__declspec(dllimport) u32 __stdcall GetCurrentProcessId(void);

#define VK_LBUTTON 1
#define VK_RBUTTON 2
#define SM_SWAPBUTTON 23

__declspec(dllimport) void* __stdcall GetModuleHandleA(const char* name);
__declspec(dllimport) void* __stdcall GetProcAddress(void* module, const char* name);

__declspec(dllexport) u32 recomp_api_version = 1;

int _DllMainCRTStartup(void* module, u32 reason, void* reserved) {
    return 1;
}

// The port passes its registers. The result goes in r2, the third of them, and each takes up 8 bytes.
__declspec(dllexport) void mouse_buttons_get(u8* rdram, long long* registers) {
    u32 process = 0;
    u32 buttons = 0;
    HWND window = GetForegroundWindow();

    if (window != 0) {
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) {
            int swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;

            if (GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) & 0x8000) {
                buttons |= 1;
            }
            if (GetAsyncKeyState(swapped ? VK_LBUTTON : VK_RBUTTON) & 0x8000) {
                buttons |= 2;
            }
        }
    }
    registers[2] = (int)buttons;
}

// Asks the library that the game itself uses for controllers, about the controllers that the game has opened.
typedef int (*CountFunc)(void);
typedef int (*InstanceFunc)(int index);
typedef void* (*FindFunc)(int instance);
typedef short (*AxisFunc)(void* controller, int axis);

#define AXIS_TRIGGER_LEFT 4
#define AXIS_TRIGGER_RIGHT 5

// 15 bits for the left one, and 15 for the right one
__declspec(dllexport) void triggers_get(u8* rdram, long long* registers) {
    static CountFunc sCount;
    static InstanceFunc sGetInstance;
    static FindFunc sFind;
    static AxisFunc sGetAxis;
    int left = 0;
    int right = 0;
    int count;
    int i;

    registers[2] = 0;
    if (sGetAxis == 0) {
        void* sdl = GetModuleHandleA("SDL2.dll");

        if (sdl == 0) {
            return;
        }
        sCount = (CountFunc)GetProcAddress(sdl, "SDL_NumJoysticks");
        sGetInstance = (InstanceFunc)GetProcAddress(sdl, "SDL_JoystickGetDeviceInstanceID");
        sFind = (FindFunc)GetProcAddress(sdl, "SDL_GameControllerFromInstanceID");
        if ((sCount == 0) || (sGetInstance == 0) || (sFind == 0)) {
            return;
        }
        sGetAxis = (AxisFunc)GetProcAddress(sdl, "SDL_GameControllerGetAxis");
        if (sGetAxis == 0) {
            return;
        }
    }
    count = sCount();
    for (i = 0; i < count; i++) {
        int instance = sGetInstance(i);
        void* controller = (instance >= 0) ? sFind(instance) : 0;

        if (controller != 0) {
            int value = sGetAxis(controller, AXIS_TRIGGER_LEFT);

            left = (value > left) ? value : left;
            value = sGetAxis(controller, AXIS_TRIGGER_RIGHT);
            right = (value > right) ? value : right;
        }
    }
    registers[2] = left | (right << 15);
}
