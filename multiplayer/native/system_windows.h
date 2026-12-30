// What the network part needs from Windows. system_unix.h has the same for Linux and Mac.
#define IMPORT __declspec(dllimport)
#define EXPORT __declspec(dllexport)
#define THREAD __stdcall

typedef struct { u32 count; SOCKET sockets[64]; } FdSet;
typedef struct { s32 sec; s32 usec; } TimeVal;
typedef struct AddressInfo {
    s32 flags, family, type, protocol;
    u64 size;
    char* name;
    Address* address;
    struct AddressInfo* next;
} AddressInfo;

IMPORT s32 __stdcall WSAStartup(u16 version, void* data);
IMPORT SOCKET __stdcall socket(s32 family, s32 type, s32 protocol);
IMPORT s32 __stdcall bind(SOCKET s, const Address* address, s32 size);
IMPORT s32 __stdcall sendto(SOCKET s, const void* data, s32 size, s32 flags, const Address* to, s32 toSize);
IMPORT s32 __stdcall recvfrom(SOCKET s, void* data, s32 size, s32 flags, Address* from, s32* fromSize);
IMPORT s32 __stdcall select(s32 n, FdSet* read, FdSet* write, FdSet* except, const TimeVal* timeout);
IMPORT s32 __stdcall ioctlsocket(SOCKET s, s32 command, u32* value);
IMPORT s32 __stdcall closesocket(SOCKET s);
IMPORT void* __stdcall CreateThread(void* security, u64 stack, u32(__stdcall* start)(void*), void* arg, u32 flags, u32* id);
IMPORT s32 __stdcall QueryPerformanceCounter(s64* value);
IMPORT s32 __stdcall QueryPerformanceFrequency(s64* value);
IMPORT void __stdcall Sleep(u32 ms);
IMPORT s32 __stdcall GetModuleHandleExA(u32 flags, const void* address, void** module);

// The game takes its libraries away before it ends, and the thread would go on in what is gone.
static void StayLoaded(void) {
    void* module;

    GetModuleHandleExA(1 | 4, (const void*)StayLoaded, &module); // pinned, by address
}
#ifndef TEST
IMPORT void* __stdcall CreateFileW(const u16* name, u32 access, u32 share, void* security, u32 how, u32 flags, void* like);
IMPORT s32 __stdcall ReadFile(void* file, void* data, u32 size, u32* done, void* overlapped);
IMPORT s32 __stdcall WriteFile(void* file, const void* data, u32 size, u32* done, void* overlapped);
IMPORT s32 __stdcall CloseHandle(void* handle);
IMPORT s32 __stdcall MultiByteToWideChar(u32 page, u32 flags, const char* from, s32 size, u16* to, s32 toSize);
IMPORT void* __stdcall GlobalLock(void* memory);
IMPORT s32 __stdcall GlobalUnlock(void* memory);
IMPORT u64 __stdcall GlobalSize(void* memory);
IMPORT s32 __stdcall OpenClipboard(void* window);
IMPORT s32 __stdcall CloseClipboard(void);
IMPORT void* __stdcall GetClipboardData(u32 format);
IMPORT s32 __stdcall EmptyClipboard(void);
IMPORT void* __stdcall SetClipboardData(u32 format, void* memory);
IMPORT void* __stdcall GlobalAlloc(u32 flags, u64 size);
IMPORT void* __stdcall GlobalFree(void* memory);
#endif
IMPORT s32 __stdcall getaddrinfo(const char* name, const char* port, const AddressInfo* hints, AddressInfo** result);
IMPORT void __stdcall freeaddrinfo(AddressInfo* info);
IMPORT s32 __stdcall gethostname(char* name, s32 size);
IMPORT s32 __stdcall setsockopt(SOCKET s, s32 level, s32 option, const void* value, s32 size);
IMPORT void* __stdcall CreateEventA(void* security, s32 isManual, s32 isSet, const char* name);
IMPORT s32 __stdcall SetEvent(void* event);
IMPORT u32 __stdcall WaitForSingleObject(void* event, u32 ms);

int _fltused = 1;

void* memcpy(void* to, const void* from, u64 size) {
    u8* t = to;
    const u8* f = from;
    while (size-- != 0) { *t++ = *f++; }
    return to;
}
void* memset(void* to, int value, u64 size) {
    u8* t = to;
    while (size-- != 0) { *t++ = (u8)value; }
    return to;
}

static s32 WaitForMessage(SOCKET s) {
    FdSet set = { 1, { s } };
    TimeVal wait = { 0, 2000 };

    return select(0, &set, 0, 0, &wait);
}

static u32 LookUp(const char* name) {
    AddressInfo hints;
    AddressInfo* found = 0;
    u32 ip = 0;

    memset(&hints, 0, sizeof(hints));
    hints.family = 2;
    hints.type = 2;
    if ((getaddrinfo(name, 0, &hints, &found) == 0) && (found != 0)) {
        ip = found->address->ip;
        freeaddrinfo(found);
    }
    return ip;
}

// The addresses of this computer itself
static s32 FindHomes(u32* homes, s32 most) {
    AddressInfo hints;
    AddressInfo* found = 0;
    char name[256];
    s32 count = 0;

    memset(&hints, 0, sizeof(hints));
    hints.family = 2;
    hints.type = 2;
    if ((gethostname(name, sizeof(name)) == 0) && (getaddrinfo(name, 0, &hints, &found) == 0)) {
        AddressInfo* info;

        for (info = found; (info != 0) && (count < most); info = info->next) {
            homes[count++] = info->address->ip;
        }
        freeaddrinfo(found);
    }
    return count;
}

#ifndef TEST
int _DllMainCRTStartup(void* module, u32 reason, void* reserved) { return 1; }

static void* OpenPath(const char* path, s32 isWriting) {
    static u16 sWide[1024];

    if (MultiByteToWideChar(65001, 0, path, -1, sWide, 1024) == 0) {
        return (void*)-1;
    }
    return CreateFileW(sWide, isWriting ? 0x40000000 : 0x80000000, 1, 0, isWriting ? 2 : 3, 0x80, 0);
}

static s32 ReadClipboard(char* text, s32 most) {
    void* memory;
    const char* from;
    s32 size = 0;

    if (!OpenClipboard(0)) {
        return 0;
    }
    memory = GetClipboardData(1);
    from = (memory != 0) ? GlobalLock(memory) : 0;
    if (from != 0) {
        u64 all = GlobalSize(memory);

        size = (all > (u64)most) ? most : (s32)all;
        memcpy(text, from, size);
        GlobalUnlock(memory);
    }
    CloseClipboard();
    return size;
}

static s32 WriteClipboard(const char* text) {
    void* memory = GlobalAlloc(2, 64);
    char* to;
    s32 isDone = 0;
    s32 i;

    if (memory == 0) {
        return 0;
    }
    to = GlobalLock(memory);
    for (i = 0; (i < 63) && (text[i] != 0); i++) { to[i] = text[i]; }
    to[i] = 0;
    GlobalUnlock(memory);
    if (OpenClipboard(0)) {
        EmptyClipboard();
        isDone = SetClipboardData(1, memory) != 0;
        CloseClipboard();
    }
    if (!isDone) {
        GlobalFree(memory);
    }
    return isDone;
}
#endif
