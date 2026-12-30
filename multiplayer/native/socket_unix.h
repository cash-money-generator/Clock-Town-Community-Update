// A WebSocket and random numbers, on Linux and Mac. The secret part comes from the system: OpenSSL on Linux, which every
// desktop has, and Security on a Mac. Neither is needed for the other ways to host.
#define WS_WAIT 8000

typedef struct {
    s32 fd;
    void* secret;
    void* context;
    volatile s32 lock; // The secret part can only do one thing at a time.
    volatile s32 isSending; // A whole message goes before the next one.
    volatile s32 isClosing;
    volatile s32 isReceiving;
    u32 from, to;
    u8 buffer[4096];
    u8 frame[32768];
} WebSocket;

static void Ws_Random(void* data, u32 size) {
    s32 file = Sys_open("/dev/urandom", 0);
    u32 at = 0;

    while ((file >= 0) && (at < size)) {
        s64 got = Sys_read(file, (u8*)data + at, size - at);

        if (got <= 0) { break; }
        at += (u32)got;
    }
    if (file >= 0) { Sys_close(file); }
    if (at < size) { // Never happens, but then at least not always the same
        s64 now;

        QueryPerformanceCounter(&now);
        while (at < size) {
            now = (now * 6364136223846793005LL) + 1442695040888963407LL;
            ((u8*)data)[at++] = (u8)(now >> 40);
        }
    }
}

static void Ws_Lock(WebSocket* ws) {
    while (__sync_lock_test_and_set(&ws->lock, 1)) { Sleep(0); }
}
static void Ws_Unlock(WebSocket* ws) { __sync_lock_release(&ws->lock); }

static s32 Ws_Wait(s32 fd, s32 what, s32 ms) {
    PollFd wait = { fd, (s16)what, 0 };

    return Sys_poll(&wait, 1, ms) > 0;
}

// How much went through, 0 to try again, or -1 when it's over
static s32 Ws_Raw(s32 fd, void* data, u32 size, s32 isSending) {
    s64 got = isSending ? Sys_write(fd, data, size) : Sys_read(fd, data, size);

    if (got > 0) {
        return (s32)got;
    }
    return ((got < 0) && ((*Sys_errno() == TRY_AGAIN) || (*Sys_errno() == 4))) ? 0 : -1;
}

#ifdef __APPLE__
#define WOULD_BLOCK (-9803)
#define CLOSED (-9806)
static void* (*sCreate)(void* how, s32 side, s32 kind);
static s32 (*sSetIo)(void* context, s32 (*read)(const void*, void*, u64*), s32 (*write)(const void*, const void*, u64*));
static s32 (*sSetConnection)(void* context, const void* connection);
static s32 (*sSetName)(void* context, const char* name, u64 size);
static s32 (*sSetLeast)(void* context, s32 version);
static s32 (*sHandshake)(void* context);
static s32 (*sRead)(void* context, void* data, u64 size, u64* done);
static s32 (*sWrite)(void* context, const void* data, u64 size, u64* done);
static void (*sRelease)(const void* thing);

static s32 Secret_Read(const void* connection, void* data, u64* size) {
    const WebSocket* ws = connection;
    u64 at = 0;

    while (at < *size) {
        s32 got = Ws_Raw(ws->fd, (u8*)data + at, (u32)(*size - at), 0);

        if (got <= 0) {
            *size = at;
            return (got == 0) ? WOULD_BLOCK : CLOSED;
        }
        at += (u32)got;
    }
    return 0;
}

static s32 Secret_Write(const void* connection, const void* data, u64* size) {
    const WebSocket* ws = connection;
    u64 at = 0;

    while (at < *size) {
        s32 got = Ws_Raw(ws->fd, (u8*)data + at, (u32)(*size - at), 1);

        if ((got < 0) || ((got == 0) && !Ws_Wait(ws->fd, CAN_WRITE, WS_WAIT))) {
            *size = at;
            return CLOSED;
        }
        at += (u32)got;
    }
    return 0;
}

static s32 Secret_Find(void) {
    void* library = Sys_dlopen("/System/Library/Frameworks/Security.framework/Security", 2);

    if (library == 0) {
        return 0;
    }
    *(void**)&sCreate = Sys_dlsym(library, "SSLCreateContext");
    *(void**)&sSetIo = Sys_dlsym(library, "SSLSetIOFuncs");
    *(void**)&sSetConnection = Sys_dlsym(library, "SSLSetConnection");
    *(void**)&sSetName = Sys_dlsym(library, "SSLSetPeerDomainName");
    *(void**)&sSetLeast = Sys_dlsym(library, "SSLSetProtocolVersionMin");
    *(void**)&sHandshake = Sys_dlsym(library, "SSLHandshake");
    *(void**)&sRead = Sys_dlsym(library, "SSLRead");
    *(void**)&sWrite = Sys_dlsym(library, "SSLWrite");
    *(void**)&sRelease = Sys_dlsym(library, "CFRelease");
    return sCreate && sSetIo && sSetConnection && sSetName && sSetLeast && sHandshake && sRead && sWrite && sRelease;
}

static s32 Secret_Start(WebSocket* ws, const char* name) {
    u32 size = 0;
    s32 result;

    if (!Secret_Find()) {
        return 0;
    }
    while (name[size] != 0) { size++; }
    ws->secret = sCreate(0, 1, 0);
    if ((ws->secret == 0) || (sSetIo(ws->secret, Secret_Read, Secret_Write) != 0) || (sSetConnection(ws->secret, ws) != 0) ||
        (sSetName(ws->secret, name, size) != 0) || (sSetLeast(ws->secret, 8) != 0)) {
        return 0;
    }
    while ((result = sHandshake(ws->secret)) == WOULD_BLOCK) {
        if (!Ws_Wait(ws->fd, CAN_READ, WS_WAIT)) {
            return 0;
        }
    }
    return result == 0; // Also not when it isn't who it says it is
}

static s32 Secret_Do(WebSocket* ws, void* data, u32 size, s32 isSending, s32* what) {
    u64 done = 0;
    s32 result = isSending ? sWrite(ws->secret, data, size, &done) : sRead(ws->secret, data, size, &done);

    *what = CAN_READ;
    return (done > 0) ? (s32)done : ((result == WOULD_BLOCK) ? 0 : -1);
}

static void Secret_Stop(WebSocket* ws) {
    if (ws->secret != 0) { sRelease(ws->secret); }
    ws->secret = 0;
}
#else
static void* (*sMethod)(void);
static void* (*sNewContext)(const void* method);
static s32 (*sSetPaths)(void* context);
static void (*sSetVerify)(void* context, s32 how, void* callback);
static void* (*sNew)(void* context);
static s32 (*sSetFd)(void* secret, s32 fd);
static s64 (*sControl)(void* secret, s32 command, s64 value, void* data);
static s32 (*sSetHost)(void* secret, const char* name);
static s32 (*sConnect)(void* secret);
static s32 (*sRead)(void* secret, void* data, s32 size);
static s32 (*sWrite)(void* secret, const void* data, s32 size);
static s32 (*sGetError)(const void* secret, s32 result);
static void (*sClearErrors)(void);
static void (*sFree)(void* secret);
static void (*sFreeContext)(void* context);

static s32 Secret_Find(void) {
    static const char* const sNames[] = { "libssl.so.3", "libssl.so.1.1", "libssl.so", "libssl.so.4", "msys-ssl-4.dll" };
    void* library = 0;
    s32 i;

    for (i = 0; (library == 0) && (i < (s32)(sizeof(sNames) / sizeof(sNames[0]))); i++) {
        library = Sys_dlopen(sNames[i], 2);
    }
    if (library == 0) {
        return 0;
    }
    *(void**)&sMethod = Sys_dlsym(library, "TLS_client_method");
    *(void**)&sNewContext = Sys_dlsym(library, "SSL_CTX_new");
    *(void**)&sSetPaths = Sys_dlsym(library, "SSL_CTX_set_default_verify_paths");
    *(void**)&sSetVerify = Sys_dlsym(library, "SSL_CTX_set_verify");
    *(void**)&sNew = Sys_dlsym(library, "SSL_new");
    *(void**)&sSetFd = Sys_dlsym(library, "SSL_set_fd");
    *(void**)&sControl = Sys_dlsym(library, "SSL_ctrl");
    *(void**)&sSetHost = Sys_dlsym(library, "SSL_set1_host");
    *(void**)&sConnect = Sys_dlsym(library, "SSL_connect");
    *(void**)&sRead = Sys_dlsym(library, "SSL_read");
    *(void**)&sWrite = Sys_dlsym(library, "SSL_write");
    *(void**)&sGetError = Sys_dlsym(library, "SSL_get_error");
    *(void**)&sClearErrors = Sys_dlsym(library, "ERR_clear_error"); // From the library that this one uses
    *(void**)&sFree = Sys_dlsym(library, "SSL_free");
    *(void**)&sFreeContext = Sys_dlsym(library, "SSL_CTX_free");
    return sMethod && sNewContext && sSetPaths && sSetVerify && sNew && sSetFd && sControl && sSetHost && sConnect && sRead &&
           sWrite && sGetError && sFree && sFreeContext;
}

// What it waits for, or 0 when it's over
static s32 Secret_Why(WebSocket* ws, s32 result) {
    s32 error = sGetError(ws->secret, result);

    return (error == 2) ? CAN_READ : ((error == 3) ? CAN_WRITE : 0);
}

static s32 Secret_Start(WebSocket* ws, const char* name) {
    s32 result;

    if (!Secret_Find()) {
        return 0;
    }
    ws->context = sNewContext(sMethod());
    if (ws->context == 0) {
        return 0;
    }
    sSetPaths(ws->context);
    sSetVerify(ws->context, 1, 0);
    ws->secret = sNew(ws->context);
    if ((ws->secret == 0) || (sSetFd(ws->secret, ws->fd) != 1) || (sSetHost(ws->secret, name) != 1)) {
        return 0;
    }
    sControl(ws->secret, 55, 0, (void*)name); // Which server it is about
    sControl(ws->secret, 33, 1 | 2, 0);       // Part of a message may go first.
    for (;;) {
        s32 what;

        if (sClearErrors != 0) { sClearErrors(); }
        result = sConnect(ws->secret);
        if (result == 1) {
            return 1;
        }
        what = Secret_Why(ws, result);
        if ((what == 0) || !Ws_Wait(ws->fd, what, WS_WAIT)) {
            return 0; // Also when it isn't who it says it is
        }
    }
}

static s32 Secret_Do(WebSocket* ws, void* data, u32 size, s32 isSending, s32* what) {
    s32 result;

    if (sClearErrors != 0) { sClearErrors(); }
    result = isSending ? sWrite(ws->secret, data, (s32)size) : sRead(ws->secret, data, (s32)size);
    if (result > 0) {
        return result;
    }
    *what = Secret_Why(ws, result);
    return (*what != 0) ? 0 : -1;
}

static void Secret_Stop(WebSocket* ws) {
    if (ws->secret != 0) { sFree(ws->secret); }
    if (ws->context != 0) { sFreeContext(ws->context); }
    ws->secret = ws->context = 0;
}
#endif

static s32 Ws_Do(WebSocket* ws, void* data, u32 size, s32 isSending, s32* what) {
    s32 done = -1;

    *what = isSending ? CAN_WRITE : CAN_READ;
    Ws_Lock(ws);
    if (!ws->isClosing) {
        done = (ws->secret != 0) ? Secret_Do(ws, data, size, isSending, what) : Ws_Raw(ws->fd, data, size, isSending);
    }
    Ws_Unlock(ws);
    return done;
}

static s32 Ws_SendAll(WebSocket* ws, u8* data, u32 size) {
    while (size > 0) {
        s32 what;
        s32 done = Ws_Do(ws, data, size, 1, &what);

        if ((done < 0) || ((done == 0) && !Ws_Wait(ws->fd, what, WS_WAIT))) {
            return 0;
        }
        data += done;
        size -= (u32)done;
    }
    return 1;
}

// The next bytes, all of them. With most of 0 it waits for as long as it takes.
static s32 Ws_ReadAll(WebSocket* ws, u8* data, u32 size, s32 most) {
    s32 waited = 0;

    while (size > 0) {
        if (ws->from == ws->to) {
            s32 what;
            s32 done = Ws_Do(ws, ws->buffer, sizeof(ws->buffer), 0, &what);

            if (done < 0) {
                return 0;
            }
            ws->from = 0;
            ws->to = (u32)done;
            if ((done == 0) && !Ws_Wait(ws->fd, what, 250)) {
                waited += 250;
                if ((most != 0) && (waited >= most)) {
                    return 0;
                }
            }
            continue;
        }
        *data++ = ws->buffer[ws->from++];
        size--;
    }
    return 1;
}

static void Ws_Close(WebSocket* ws) {
    Ws_Lock(ws);
    ws->isClosing = 1;
    Ws_Unlock(ws);
    if (ws->fd > 0) {
        Sys_shutdown(ws->fd, 2); // The receiver stops waiting.
    }
    while (ws->isReceiving) { Sleep(1); }
    Secret_Stop(ws);
    if (ws->fd > 0) {
        Sys_close(ws->fd);
    }
    ws->fd = 0;
}

static s32 Ws_ConnectTo(const char* name, u16 port) {
    AddressInfo hints;
    AddressInfo* found = 0;
    AddressInfo* info;
    char text[8];
    s32 size = 0;
    s32 part;
    s32 fd = -1;

    for (part = 10000; part > 0; part /= 10) {
        if ((port >= part) || (part == 1)) { text[size++] = (char)('0' + ((port / part) % 10)); }
    }
    text[size] = 0;
    memset(&hints, 0, sizeof(hints));
    hints.type = 1;
    if (Sys_getaddrinfo(name, text, &hints, &found) != 0) {
        return -1;
    }
    for (info = found; info != 0; info = info->next) {
        s32 error = 1;
        u32 errorSize = sizeof(error);

        fd = Sys_socket(info->family, 1, 6);
        if (fd < 0) {
            continue;
        }
        DontWait(fd);
        if (Sys_connect(fd, info->address, info->size) == 0) {
            break;
        }
        if (Ws_Wait(fd, CAN_WRITE, WS_WAIT / 2) && (Sys_getsockopt(fd, OF_SOCKET, LAST_ERROR, &error, &errorSize) == 0) &&
            (error == 0)) {
            break;
        }
        Sys_close(fd);
        fd = -1;
    }
    Sys_freeaddrinfo(found);
    if (fd >= 0) {
        s32 yes = 1;

        Sys_setsockopt(fd, 6, 1, &yes, sizeof(yes)); // Small messages don't wait for each other.
    }
    return fd;
}

static char* Ws_Add(char* to, const char* text) {
    while (*text != 0) { *to++ = *text++; }
    return to;
}

// Returns 101 when it worked, another number from the server, or 0 when there is none.
static u32 Ws_Open(WebSocket* ws, const char* name, u16 port, s32 isSecret, const char* path) {
    static const char sLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char text[1024];
    char* to = text;
    u8 key[18];
    u8 line[16];
    u32 status = 0;
    s32 ends = 0;
    s32 i;

    memset(ws, 0, sizeof(WebSocket));
    i = Ws_ConnectTo(name, port);
    if (i < 0) {
        return 0;
    }
    ws->fd = i;
    if (isSecret && !Secret_Start(ws, name)) {
        Ws_Close(ws);
        return 0;
    }
    Ws_Random(key, 16);
    key[16] = key[17] = 0;
    to = Ws_Add(to, "GET ");
    to = Ws_Add(to, path);
    to = Ws_Add(to, " HTTP/1.1\r\nHost: ");
    to = Ws_Add(to, name);
    if (port != (isSecret ? 443 : 80)) {
        s32 part;

        *to++ = ':';
        for (part = 10000; part > 0; part /= 10) {
            if (port >= part) { *to++ = (char)('0' + ((port / part) % 10)); }
        }
    }
    to = Ws_Add(to, "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ");
    for (i = 0; i < 22; i++) {
        s32 bit = i * 6;
        u32 two = (u32)(key[bit / 8] << 8) | key[(bit / 8) + 1];

        *to++ = sLetters[(two >> (10 - (bit % 8))) & 63];
    }
    to = Ws_Add(to, "==\r\n\r\n");
    if (Ws_SendAll(ws, (u8*)text, (u32)(to - text)) && Ws_ReadAll(ws, line, 12, WS_WAIT) && (line[0] == 'H') && (line[8] == ' ')) {
        status = (u32)(((line[9] - '0') * 100) + ((line[10] - '0') * 10) + (line[11] - '0'));
    }
    // After an empty line come the messages.
    for (i = 0; (status == 101) && (ends < 2); i++) {
        if ((i > 16000) || !Ws_ReadAll(ws, line, 1, WS_WAIT)) {
            status = 0;
        } else if (line[0] == '\n') {
            ends++;
        } else if (line[0] != '\r') {
            ends = 0;
        }
    }
    if (status != 101) {
        Ws_Close(ws);
    }
    return status;
}

// Only one thread sends messages, but the receiver answers when the server asks whether we are still there.
static s32 Ws_SendFrame(WebSocket* ws, u8* frame, s32 kind, const u8* data, u32 size) {
    u32 at = 2;
    s32 isDone;
    u32 i;

    frame[0] = (u8)(0x80 | kind);
    if (size < 126) {
        frame[1] = (u8)(0x80 | size);
    } else {
        frame[1] = 0x80 | 126;
        frame[2] = (u8)(size >> 8);
        frame[3] = (u8)size;
        at = 4;
    }
    Ws_Random(&frame[at], 4);
    for (i = 0; i < size; i++) {
        frame[at + 4 + i] = data[i] ^ frame[at + (i & 3)];
    }
    while (__sync_lock_test_and_set(&ws->isSending, 1)) { Sleep(1); }
    isDone = Ws_SendAll(ws, frame, at + 4 + size);
    __sync_lock_release(&ws->isSending);
    return isDone;
}

static s32 Ws_Send(WebSocket* ws, void* data, u32 size) {
    return ((size + 8) <= sizeof(ws->frame)) && Ws_SendFrame(ws, ws->frame, 2, data, size);
}

static s32 Ws_ReceiveMessage(WebSocket* ws, u8* data, u32 most) {
    u32 size = 0;

    for (;;) {
        u8 head[8];
        u8 mask[4];
        u32 kind;
        u32 length;
        u32 i;

        if (!Ws_ReadAll(ws, head, 2, 0)) {
            return -1;
        }
        kind = head[0];
        length = head[1] & 127;
        if ((length == 127) || ((length == 126) && !Ws_ReadAll(ws, &head[2], 2, WS_WAIT))) {
            return -1; // The server never sends anything that long.
        }
        if (length == 126) {
            length = (u32)(head[2] << 8) | head[3];
        }
        if ((head[1] & 0x80) && !Ws_ReadAll(ws, mask, 4, WS_WAIT)) {
            return -1;
        }
        if (kind & 8) {
            u8 small[128];
            u8 answer[140];

            if ((length > 125) || !Ws_ReadAll(ws, small, length, WS_WAIT) || ((kind & 15) == 8)) {
                return -1;
            }
            if (((kind & 15) == 9) && !Ws_SendFrame(ws, answer, 10, small, length)) {
                return -1;
            }
            continue;
        }
        if (((size + length) > most) || !Ws_ReadAll(ws, data + size, length, WS_WAIT)) {
            return -1;
        }
        if (head[1] & 0x80) {
            for (i = 0; i < length; i++) { data[size + i] ^= mask[i & 3]; }
        }
        size += length;
        if (kind & 0x80) {
            return (s32)size;
        }
    }
}

// The size of the next whole message, or -1 when the connection is over
static s32 Ws_Receive(WebSocket* ws, u8* data, u32 most) {
    s32 size = -1;

    Ws_Lock(ws);
    ws->isReceiving = !ws->isClosing;
    Ws_Unlock(ws);
    if (ws->isReceiving) {
        size = Ws_ReceiveMessage(ws, data, most);
        ws->isReceiving = 0;
    }
    return size;
}
