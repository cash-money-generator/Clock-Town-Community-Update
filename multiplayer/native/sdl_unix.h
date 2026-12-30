// Finds the SDL that the game itself uses, on Linux and Mac.
#ifdef __APPLE__
#define SYSTEM(name) __asm__("_" name)
#define EVERYWHERE ((void*)-2)
#define ALREADY_THERE 0x10
#else
#define SYSTEM(name) __asm__(name)
#define EVERYWHERE ((void*)0)
#define ALREADY_THERE 4
#endif
#define EXPORT __attribute__((visibility("default")))

typedef struct { const char* file; void* base; const char* name; void* address; } SymbolInfo;
void* Sys_dlopen(const char* name, int how) SYSTEM("dlopen");
void* Sys_dlsym(void* library, const char* name) SYSTEM("dlsym");
int Sys_dladdr(const void* address, SymbolInfo* info) SYSTEM("dladdr");

static void* FindSdl(const char* name) {
    static const char* const sNames[] = {
        "libSDL2-2.0.so.0", "libSDL2-2.0.so", "libSDL2-2.0.0.dylib", "@executable_path/../Frameworks/libSDL2-2.0.0.dylib",
        "@executable_path/../Frameworks/SDL2.framework/SDL2",
    };
    void* found = Sys_dlsym(EVERYWHERE, name);
    int i;

    for (i = 0; (found == 0) && (i < (int)(sizeof(sNames) / sizeof(sNames[0]))); i++) {
        void* library = Sys_dlopen(sNames[i], 2 | ALREADY_THERE);

        found = (library != 0) ? Sys_dlsym(library, name) : 0;
    }
    return found;
}

// The game lets go of its libraries when it stops, but our threads and SDL may still be using this one.
static void StayLoaded(void) {
    static int sIsDone;
    SymbolInfo info;

    if (!sIsDone) {
        sIsDone = 1;
        if (Sys_dladdr(&sIsDone, &info) != 0) {
            Sys_dlopen(info.file, 2);
        }
    }
}
