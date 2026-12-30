// What the network part needs from Linux or Mac, under the names that Windows has for it. There are no headers of those
// systems here, so everything that they have in common is written down, and what differs is at the top.
#include "sdl_unix.h"

#define THREAD
#ifdef __APPLE__
#define CLOCK_STEADY 6
#define NO_WAITING 4
#define OPEN_NEW (1 | 0x200 | 0x400)
#define OF_SOCKET 0xFFFF
#define TO_EVERYONE 0x20
#define LAST_ERROR 0x1007
#define BLOCK_SIGNAL 1
#define TRY_AGAIN 35
#define ERROR_NAME "__error"
#elif defined(UNIX_TEST) // Cygwin
#define CLOCK_STEADY 4
#define NO_WAITING 0x4000
#define OPEN_NEW (1 | 0x200 | 0x400)
#define OF_SOCKET 0xFFFF
#define TO_EVERYONE 0x20
#define LAST_ERROR 0x1007
#define BLOCK_SIGNAL 1
#define TRY_AGAIN 11
#define ERROR_NAME "__errno"
#else
#define CLOCK_STEADY 1
#define NO_WAITING 0x800
#define OPEN_NEW (1 | 0x40 | 0x200)
#define OF_SOCKET 1
#define TO_EVERYONE 6
#define LAST_ERROR 4
#define BLOCK_SIGNAL 0
#define TRY_AGAIN 11
#define ERROR_NAME "__errno_location"
#endif

typedef struct { s64 sec; s64 nsec; } TimeSpec;
typedef struct { s32 fd; s16 events; s16 got; } PollFd;
#define CAN_READ 1
#define CAN_WRITE 4
typedef struct HomeInfo { struct HomeInfo* next; char* name; u32 flags; const void* address; } HomeInfo;
typedef struct AddressInfo {
    s32 flags, family, type, protocol;
    u32 size;
#if defined(__APPLE__) || defined(UNIX_TEST)
    char* name;
    void* address;
#else
    void* address;
    char* name;
#endif
    struct AddressInfo* next;
} AddressInfo;

s32 Sys_socket(s32 family, s32 type, s32 protocol) SYSTEM("socket");
s32 Sys_bind(s32 s, const void* address, u32 size) SYSTEM("bind");
s32 Sys_connect(s32 s, const void* address, u32 size) SYSTEM("connect");
s32 Sys_shutdown(s32 s, s32 how) SYSTEM("shutdown");
s64 Sys_sendto(s32 s, const void* data, u64 size, s32 flags, const void* to, u32 toSize) SYSTEM("sendto");
s64 Sys_recvfrom(s32 s, void* data, u64 size, s32 flags, void* from, u32* fromSize) SYSTEM("recvfrom");
s32 Sys_setsockopt(s32 s, s32 level, s32 option, const void* value, u32 size) SYSTEM("setsockopt");
s32 Sys_getsockopt(s32 s, s32 level, s32 option, void* value, u32* size) SYSTEM("getsockopt");
s32 Sys_poll(PollFd* fds, u64 count, s32 ms) SYSTEM("poll");
s32 Sys_fcntl(s32 fd, s32 command, ...) SYSTEM("fcntl");
s32 Sys_open(const char* path, s32 how, ...) SYSTEM("open");
s64 Sys_read(s32 fd, void* data, u64 size) SYSTEM("read");
s64 Sys_write(s32 fd, const void* data, u64 size) SYSTEM("write");
s32 Sys_close(s32 fd) SYSTEM("close");
s32 Sys_pipe(s32* fds) SYSTEM("pipe");
s32* Sys_errno(void) SYSTEM(ERROR_NAME);
s32 Sys_getaddrinfo(const char* name, const char* port, const AddressInfo* hints, AddressInfo** result) SYSTEM("getaddrinfo");
void Sys_freeaddrinfo(AddressInfo* info) SYSTEM("freeaddrinfo");
s32 Sys_getifaddrs(HomeInfo** result) SYSTEM("getifaddrs");
void Sys_freeifaddrs(HomeInfo* info) SYSTEM("freeifaddrs");
s32 Sys_clock_gettime(s32 clock, TimeSpec* time) SYSTEM("clock_gettime");
s32 Sys_nanosleep(const TimeSpec* time, TimeSpec* left) SYSTEM("nanosleep");
s32 Sys_sched_yield(void) SYSTEM("sched_yield");
s32 Sys_pthread_create(void** thread, const void* how, void* (*start)(void*), void* arg) SYSTEM("pthread_create");
s32 Sys_pthread_detach(void* thread) SYSTEM("pthread_detach");
s32 Sys_pthread_sigmask(s32 how, const void* set, void* old) SYSTEM("pthread_sigmask");
#ifdef UNIX_TEST
void* memcpy(void* to, const void* from, u64 size);
void* memset(void* to, int value, u64 size);
#else
extern void* memcpy(void* to, const void* from, unsigned long size);
extern void* memset(void* to, int value, unsigned long size);
#endif

// ---- Time and threads ----

static s32 QueryPerformanceFrequency(s64* value) {
    *value = 1000000000;
    return 1;
}

static s32 QueryPerformanceCounter(s64* value) {
    TimeSpec time;

    Sys_clock_gettime(CLOCK_STEADY, &time);
    *value = (time.sec * 1000000000) + time.nsec;
    return 1;
}

static void Sleep(u32 ms) {
    TimeSpec time = { ms / 1000, (s64)(ms % 1000) * 1000000 };

    if (ms == 0) {
        Sys_sched_yield();
    } else {
        Sys_nanosleep(&time, 0);
    }
}

typedef struct { u32 (*start)(void*); void* arg; volatile s32 isUsed; } ThreadStart;

static void* RunThread(void* data) {
    ThreadStart* job = data;
    u32 (*start)(void*) = job->start;
    void* arg = job->arg;
    u32 signals[32];

    __sync_lock_release(&job->isUsed);
    // Sending to someone who is gone would otherwise stop the whole game.
    memset(signals, 0, sizeof(signals));
    signals[0] = 1u << (13 - 1);
    Sys_pthread_sigmask(BLOCK_SIGNAL, signals, 0);
    start(arg);
    return 0;
}

static void* CreateThread(void* security, u64 stack, u32 (*start)(void*), void* arg, u32 flags, u32* id) {
    static ThreadStart sStarts[16];
    void* thread = 0;
    s32 i;

    StayLoaded();
    for (i = 0; i < 16; i++) {
        if (__sync_lock_test_and_set(&sStarts[i].isUsed, 1) == 0) {
            sStarts[i].start = start;
            sStarts[i].arg = arg;
            __sync_synchronize();
            if (Sys_pthread_create(&thread, 0, RunThread, &sStarts[i]) != 0) {
                __sync_lock_release(&sStarts[i].isUsed);
                return 0;
            }
            Sys_pthread_detach(thread);
            return (void*)1;
        }
    }
    return 0;
}

// Something to wait for is a pipe, with a byte in it when it's set.
static void DontWait(s32 fd) { Sys_fcntl(fd, 4, Sys_fcntl(fd, 3, 0) | NO_WAITING); }

static void* CreateEventA(void* security, s32 isManual, s32 isSet, const char* name) {
    static s32 sPipes[64][2];
    static volatile s32 sCount;
    s32 i = __sync_fetch_and_add(&sCount, 1);

    if ((i >= 64) || (Sys_pipe(sPipes[i]) != 0)) {
        return 0;
    }
    DontWait(sPipes[i][0]);
    DontWait(sPipes[i][1]);
    return sPipes[i];
}

static s32 SetEvent(void* event) {
    u8 one = 1;

    return (event != 0) && (Sys_write(((s32*)event)[1], &one, 1) == 1);
}

static u32 WaitForSingleObject(void* event, u32 ms) {
    u8 all[256];
    PollFd wait = { 0, CAN_READ, 0 };

    if (event == 0) {
        Sleep((ms > 5) ? 5 : ms);
        return 0;
    }
    wait.fd = ((s32*)event)[0];
    if (Sys_poll(&wait, 1, (s32)ms) <= 0) {
        return 0x102;
    }
    while (Sys_read(wait.fd, all, sizeof(all)) == sizeof(all)) {}
    return 0;
}

// ---- Sockets ----
// A Mac has the size of an address in it, and the others don't.
// Under names of their own, or they would call themselves instead of the system.
#define socket Net_socket
#define bind Net_bind
#define sendto Net_sendto
#define recvfrom Net_recvfrom
#define setsockopt Net_setsockopt

static void ToSystem(Address* to, const Address* from) {
    *to = *from;
#ifdef __APPLE__
    to->family = (u16)(sizeof(Address) | (from->family << 8));
#endif
}

static s32 WSAStartup(u16 version, void* data) { return 0; }
static SOCKET socket(s32 family, s32 type, s32 protocol) { return (SOCKET)(s64)Sys_socket(family, type, protocol); }
static s32 closesocket(SOCKET s) { return Sys_close((s32)s); }

static s32 bind(SOCKET s, const Address* address, s32 size) {
    Address to;

    ToSystem(&to, address);
    return Sys_bind((s32)s, &to, sizeof(to));
}

static s32 sendto(SOCKET s, const void* data, s32 size, s32 flags, const Address* to, s32 toSize) {
    Address address;

    ToSystem(&address, to);
    return (s32)Sys_sendto((s32)s, data, (u64)size, 0, &address, sizeof(address));
}

static s32 recvfrom(SOCKET s, void* data, s32 size, s32 flags, Address* from, s32* fromSize) {
    u32 length = sizeof(Address);
    s32 got = (s32)Sys_recvfrom((s32)s, data, (u64)size, 0, from, &length);

    from->family = 2;
    return got;
}

static s32 setsockopt(SOCKET s, s32 level, s32 option, const void* value, s32 size) {
    return Sys_setsockopt((s32)s, OF_SOCKET, (option == 0x20) ? TO_EVERYONE : option, value, (u32)size);
}

static s32 ioctlsocket(SOCKET s, s32 command, u32* value) {
    if (command == (s32)0x8004667E) {
        DontWait((s32)s);
    }
    return 0; // The other one is about something that only Windows does.
}

static s32 WaitForMessage(SOCKET s) {
    PollFd wait = { (s32)s, CAN_READ, 0 };

    return Sys_poll(&wait, 1, 2);
}

static u32 LookUp(const char* name) {
    AddressInfo hints;
    AddressInfo* found = 0;
    u32 ip = 0;

    memset(&hints, 0, sizeof(hints));
    hints.family = 2;
    hints.type = 2;
    if ((Sys_getaddrinfo(name, 0, &hints, &found) == 0) && (found != 0)) {
        ip = ((Address*)found->address)->ip;
        Sys_freeaddrinfo(found);
    }
    return ip;
}

// The addresses of this computer itself. Its own name often only leads to 127.0.1.1 here.
static s32 FindHomes(u32* homes, s32 most) {
    HomeInfo* found = 0;
    HomeInfo* info;
    s32 count = 0;

    if (Sys_getifaddrs(&found) != 0) {
        return 0;
    }
    for (info = found; (info != 0) && (count < most); info = info->next) {
        const u8* address = info->address;

#ifdef __APPLE__
        if ((address != 0) && (address[1] == 2) && (address[4] != 127) && (address[4] != 0)) {
#else
        if ((address != 0) && (address[0] == 2) && (address[1] == 0) && (address[4] != 127) && (address[4] != 0)) {
#endif
            memcpy(&homes[count++], &address[4], 4);
        }
    }
    Sys_freeifaddrs(found);
    return count;
}

// ---- Files and the clipboard ----

#ifndef TEST
static void* OpenPath(const char* path, s32 isWriting) {
    return (void*)(s64)(isWriting ? Sys_open(path, OPEN_NEW, 0644) : Sys_open(path, 0));
}

static s32 ReadFile(void* file, void* data, u32 size, u32* done, void* overlapped) {
    s64 got = Sys_read((s32)(s64)file, data, size);

    *done = (got > 0) ? (u32)got : 0;
    return got >= 0;
}

static s32 WriteFile(void* file, const void* data, u32 size, u32* done, void* overlapped) {
    s64 got = Sys_write((s32)(s64)file, data, size);

    *done = (got > 0) ? (u32)got : 0;
    return got >= 0;
}

static s32 CloseHandle(void* handle) { return Sys_close((s32)(s64)handle) == 0; }

static s32 ReadClipboard(char* text, s32 most) {
    char* (*get)(void);
    void (*release)(void*);
    char* from;
    s32 size = 0;

    *(void**)&get = FindSdl("SDL_GetClipboardText");
    *(void**)&release = FindSdl("SDL_free");
    from = (get != 0) ? get() : 0;
    if (from != 0) {
        while ((size < most) && (from[size] != 0)) {
            text[size] = from[size];
            size++;
        }
        if (release != 0) {
            release(from);
        }
    }
    return size;
}

static s32 WriteClipboard(const char* text) {
    s32 (*set)(const char*);

    *(void**)&set = FindSdl("SDL_SetClipboardText");
    return (set != 0) && (set(text) == 0);
}
#endif
