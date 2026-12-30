// A WebSocket and random numbers, from Windows. Everything else in relay.h is the same on every system.
IMPORT void* __stdcall WinHttpOpen(const u16* agent, u32 access, const u16* proxy, const u16* bypass, u32 flags);
IMPORT void* __stdcall WinHttpConnect(void* session, const u16* name, u16 port, u32 reserved);
IMPORT void* __stdcall WinHttpOpenRequest(void* to, const u16* verb, const u16* path, const u16* version, const u16* from,
                                          const u16** types, u32 flags);
IMPORT s32 __stdcall WinHttpSetOption(void* handle, u32 option, void* value, u32 size);
IMPORT s32 __stdcall WinHttpSetTimeouts(void* handle, s32 name, s32 connect, s32 send, s32 receive);
IMPORT s32 __stdcall WinHttpSendRequest(void* request, const u16* headers, u32 size, void* data, u32 dataSize, u32 total, u64 context);
IMPORT s32 __stdcall WinHttpReceiveResponse(void* request, void* reserved);
IMPORT s32 __stdcall WinHttpQueryHeaders(void* request, u32 what, const u16* name, void* value, u32* size, u32* index);
IMPORT s32 __stdcall WinHttpCloseHandle(void* handle);
IMPORT void* __stdcall WinHttpWebSocketCompleteUpgrade(void* request, u64 context);
IMPORT u32 __stdcall WinHttpWebSocketSend(void* socket, u32 type, void* data, u32 size);
IMPORT u32 __stdcall WinHttpWebSocketReceive(void* socket, void* data, u32 size, u32* done, u32* type);
IMPORT u8 __stdcall SystemFunction036(void* data, u32 size);

typedef struct { void* session; void* connection; void* socket; } WebSocket;

static void Ws_Random(void* data, u32 size) { SystemFunction036(data, size); }

static void Ws_Close(WebSocket* ws) {
    // The receiver stops waiting when its handle is gone.
    if (ws->socket != 0) { WinHttpCloseHandle(ws->socket); }
    if (ws->connection != 0) { WinHttpCloseHandle(ws->connection); }
    if (ws->session != 0) { WinHttpCloseHandle(ws->session); }
    ws->socket = ws->connection = ws->session = 0;
}

// Returns 101 when it worked, another number from the server, or 0 when there is none.
static u32 Ws_Open(WebSocket* ws, const char* name, u16 port, s32 isSecret, const char* path) {
    u16 wide[2][160];
    u32 status = 0;
    u32 size = sizeof(status);
    void* request;
    s32 i;

    for (i = 0; i < 159; i++) {
        if ((wide[0][i] = (u8)name[i]) == 0) { break; }
    }
    wide[0][159] = 0;
    for (i = 0; i < 159; i++) {
        if ((wide[1][i] = (u8)path[i]) == 0) { break; }
    }
    wide[1][159] = 0;
    memset(ws, 0, sizeof(WebSocket));
    ws->session = WinHttpOpen(L"Multiplayer", 4, 0, 0, 0); // With the proxy of the system, if it has one
    if (ws->session == 0) {
        return 0;
    }
    WinHttpSetTimeouts(ws->session, 8000, 8000, 8000, 8000);
    ws->connection = WinHttpConnect(ws->session, wide[0], port, 0);
    request = (ws->connection != 0) ? WinHttpOpenRequest(ws->connection, L"GET", wide[1], 0, 0, 0, isSecret ? 0x00800000 : 0) : 0;
    if (request != 0) {
        if (WinHttpSetOption(request, 114, 0, 0) && WinHttpSendRequest(request, 0, 0, 0, 0, 0, 0) &&
            WinHttpReceiveResponse(request, 0)) {
            WinHttpQueryHeaders(request, 19 | 0x20000000, 0, &status, &size, 0);
        }
        if (status == 101) {
            ws->socket = WinHttpWebSocketCompleteUpgrade(request, 0);
            if (ws->socket != 0) {
                WinHttpSetTimeouts(ws->socket, 8000, 8000, 8000, 0); // Waits for the next message for as long as it takes.
            }
        }
        WinHttpCloseHandle(request);
    }
    if (ws->socket == 0) {
        Ws_Close(ws);
        return (status == 101) ? 0 : status;
    }
    return 101;
}

static s32 Ws_Send(WebSocket* ws, void* data, u32 size) { return WinHttpWebSocketSend(ws->socket, 0, data, size) == 0; }

// The size of the next whole message, or -1 when the connection is over
static s32 Ws_Receive(WebSocket* ws, u8* data, u32 most) {
    u32 size = 0;

    for (;;) {
        u32 done = 0;
        u32 type = 0;

        if ((size >= most) || (WinHttpWebSocketReceive(ws->socket, data + size, most - size, &done, &type) != 0) || (type == 4)) {
            return -1;
        }
        size += done;
        if ((type == 0) || (type == 2)) {
            return (s32)size;
        }
    }
}
