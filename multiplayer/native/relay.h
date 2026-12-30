// Short codes. A server introduces the players to each other, after which they play directly if that's possible in any
// way. Only who can't, plays through the server. Part of net.c, and it isn't used for the other ways to host.
//
// The connection with the server has its own threads. What they receive waits until the network thread takes it.

#ifndef TEST_SOCKET
#ifdef _WIN32
#include "socket_windows.h"
#else
#include "socket_unix.h"
#endif
#endif

#define PACKETS 256
#define PACKET_MAX 1400
#define MOST_WAITING 160 // More than this only makes everything later. What has to arrive is sent again.
#define BUNDLE 24000
#define SERVER_MAX 128

typedef struct { u32 who; u32 size; u8 data[PACKET_MAX]; } Packet;

struct Relay {
    volatile s32 users; // Threads, and the hub
    volatile s32 isStopped;
    volatile s32 isWanted;
    volatile s32 state; // CS_LOOKING, CS_READY or CS_FAILED
    volatile s32 isOpen;
    volatile s32 isHostThere;
    s32 isHost;
    char server[SERVER_MAX];
    u32 letters[SHORT_LETTERS];
    char key[17];
    void* wake;
    WebSocket socket;
    volatile u32 inFrom, inTo, outFrom, outTo;
    Packet in[PACKETS];
    Packet out[PACKETS];
    u8 bundle[BUNDLE + PACKET_MAX + 3];
    u8 received[65536];
};

static Relay sRelays[4];

// A player who is reached through the server has an address that doesn't exist anywhere else.
static s32 IsRelayed(const Address* address) { return ((address->ip & 0xFF) == 0) && (address->ip != 0); }

static Address GetRelayAddress(u32 who) {
    Address address = { 2, 1, 0x00000100 | (who << 16), { 0 } };

    return address;
}

// ---- The code: seven letters by chance and one to notice mistakes ----

static u32 GetShortCheck(const u32* letters) {
    u32 sum = 0;
    s32 i;

    // Every wrong letter, and two that changed places, give another one.
    for (i = 0; i < (SHORT_LETTERS - 1); i++) {
        sum = (sum ^ (letters[i] & 31)) << 1;
        sum = (sum & 32) ? (sum ^ 0x25) : sum;
    }
    return sum ^ 21;
}

static s32 IsShortCode(const u32* letters) { return GetShortCheck(letters) == letters[SHORT_LETTERS - 1]; }

static u32 GetRoomId(const u32* letters) {
    u32 sum = 7;
    s32 i;

    for (i = 0; i < SHORT_LETTERS; i++) {
        sum = Mix((sum * 32) + letters[i] + 1);
    }
    return sum | 1;
}

static void MakeShortCode(u32* letters) {
    u8 random[SHORT_LETTERS];
    s32 i;

    Ws_Random(random, sizeof(random));
    for (i = 0; i < SHORT_LETTERS; i++) {
        letters[i] = random[i] & 31;
    }
    letters[SHORT_LETTERS - 1] = GetShortCheck(letters);
}

// Written like XXXX-XXXX somewhere in a text, or as the only thing there is
static s32 FindShortCode(const char* text, s32 size, u32* letters) {
    s32 from;

    for (from = 0; (from < size) && (text[from] != 0); from++) {
        s32 at = from;
        s32 count = 0;
        s32 hasDash = 0;

        if ((from > 0) && ((GetLetter(text[from - 1]) >= 0) || (text[from - 1] == '-'))) {
            continue;
        }
        while ((at < size) && (count < SHORT_LETTERS)) {
            s32 letter = GetLetter(text[at]);

            if ((count == 4) && !hasDash && (text[at] == '-')) {
                hasDash = 1;
                at++;
                continue;
            }
            if (letter < 0) {
                break;
            }
            letters[count++] = letter;
            at++;
        }
        if ((count < SHORT_LETTERS) || ((at < size) && ((GetLetter(text[at]) >= 0) || (text[at] == '-') ||
            (text[at] == 'u') || (text[at] == 'U'))) || !IsShortCode(letters)) {
            continue;
        }
        if (!hasDash) {
            s32 i;

            // An ordinary word could look like this too.
            for (i = 0; (i < size) && (text[i] != 0) && (((i >= from) && (i < at)) || ((u8)text[i] <= ' ')); i++) {}
            if ((i < size) && (text[i] != 0)) {
                continue;
            }
        }
        return 1;
    }
    return 0;
}

static s32 GetRelayState(Relay* relay) { return relay->state; }
static void GetRelayLetters(Relay* relay, u32* letters) { memcpy(letters, relay->letters, sizeof(relay->letters)); }

// ---- The connection ----

static u32 ConnectToRoom(Relay* relay) {
    char name[SERVER_MAX];
    char path[64] = "/room/";
    const char* at = relay->server;
    s32 isSecret = 1;
    u32 port = 0;
    s32 size = 0;
    s32 i;

    for (i = 0; (at[i] != 0) && (at[i] != ':'); i++) {}
    if ((at[i] == ':') && (at[i + 1] == '/') && (at[i + 2] == '/')) {
        isSecret = (at[i - 1] == 's') || (at[i - 1] == 'S'); // https or wss, against http or ws
        at += i + 3;
    }
    while ((*at != 0) && (*at != ':') && (*at != '/')) { name[size++] = *at++; }
    name[size] = 0;
    if (*at == ':') {
        at++;
        while ((*at >= '0') && (*at <= '9')) { port = (port * 10) + (*at++ - '0'); }
    }
    size = 6;
    for (i = 0; i < SHORT_LETTERS; i++) {
        path[size++] = LETTERS[relay->letters[i] & 31];
    }
    if (relay->isHost) {
        memcpy(&path[size], "?host=", 6);
        memcpy(&path[size + 6], relay->key, sizeof(relay->key));
    } else {
        path[size] = 0;
    }
    return Ws_Open(&relay->socket, name, (u16)((port != 0) ? port : (isSecret ? 443 : 80)), isSecret, path);
}

static void FreeRelay(Relay* relay) { __sync_sub_and_fetch(&relay->users, 1); }

static u32 THREAD Relay_Receive(void* arg) {
    Relay* relay = arg;
    s32 size;

    while ((size = Ws_Receive(&relay->socket, relay->received, sizeof(relay->received))) >= 0) {
        const u8* data = relay->received;
        s32 at = 0;

        while ((at + 3) <= size) {
            u32 who = data[at];
            s32 length = (data[at + 1] << 8) | data[at + 2];
            Packet* packet = &relay->in[relay->inTo % PACKETS];

            at += 3;
            if ((at + length) > size) {
                break;
            }
            if (who == 0xFF) {
                if (length >= 2) {
                    if ((data[at] == 1) && (data[at + 1] == 0)) { relay->isHostThere = 1; }
                    if (((data[at] == 2) && (data[at + 1] == 0)) || (data[at] == 3)) { relay->isHostThere = 0; }
                }
            } else if ((length <= PACKET_MAX) && ((relay->inTo - relay->inFrom) < PACKETS)) {
                packet->who = who;
                packet->size = length;
                memcpy(packet->data, &data[at], length);
                __sync_synchronize();
                relay->inTo++;
            }
            at += length;
        }
    }
    relay->isOpen = 0;
    SetEvent(relay->wake);
    FreeRelay(relay);
    return 0;
}

static u32 THREAD Relay_Thread(void* arg) {
    Relay* relay = arg;
    u32 wait = 500;

    while (!relay->isStopped) {
        u32 status;

        if (!relay->isWanted) {
            WaitForSingleObject(relay->wake, 200);
            continue;
        }
        status = ConnectToRoom(relay);
        if (status != 101) {
            if ((status == 409) && relay->isHost) {
                MakeShortCode(relay->letters); // Someone else has this one.
                continue;
            }
            relay->state = CS_FAILED;
            WaitForSingleObject(relay->wake, wait); // The server may be back later.
            wait = (wait < 8000) ? (wait * 2) : 8000;
            continue;
        }
        wait = 500;
        relay->outFrom = relay->outTo;
        relay->isHostThere = 0;
        relay->isOpen = 1;
        relay->state = CS_READY;
        __sync_add_and_fetch(&relay->users, 1);
        if (CreateThread(0, 0, Relay_Receive, relay, 0, 0) == 0) {
            relay->isOpen = 0;
            FreeRelay(relay);
        }
        while (relay->isOpen && relay->isWanted && !relay->isStopped) {
            u32 size = 0;

            WaitForSingleObject(relay->wake, 500);
            Sleep(2); // Everything from one moment goes together, because the server counts messages.
            while ((relay->outFrom != relay->outTo) && (size < BUNDLE)) {
                Packet* packet = &relay->out[relay->outFrom % PACKETS];

                __sync_synchronize();
                relay->bundle[size] = (u8)packet->who;
                relay->bundle[size + 1] = (u8)(packet->size >> 8);
                relay->bundle[size + 2] = (u8)packet->size;
                memcpy(&relay->bundle[size + 3], packet->data, packet->size);
                size += 3 + packet->size;
                __sync_synchronize();
                relay->outFrom++;
            }
            if ((size != 0) && !Ws_Send(&relay->socket, relay->bundle, size)) {
                break;
            }
            if (relay->outFrom != relay->outTo) {
                SetEvent(relay->wake);
            }
        }
        Ws_Close(&relay->socket);
        while (relay->isOpen) { Sleep(1); } // The receiver still uses the same places.
    }
    FreeRelay(relay);
    return 0;
}

static Relay* StartRelay(const char* server, const u32* letters) {
    static u32 sOwnLetters[SHORT_LETTERS]; // The same for as long as the game runs, so that friends can come back
    static char sKey[17];
    s32 i;
    s32 k;

    if (server[0] == 0) {
        return 0;
    }
    if (sKey[0] == 0) {
        u8 random[8];

        Ws_Random(random, sizeof(random));
        for (i = 0; i < 16; i++) {
            sKey[i] = "0123456789abcdef"[(random[i / 2] >> ((i & 1) * 4)) & 15];
        }
        MakeShortCode(sOwnLetters);
    }
    for (i = 0; i < 4; i++) {
        Relay* relay = &sRelays[i];
        void* wake = relay->wake;

        if (!__sync_bool_compare_and_swap(&relay->users, 0, 2)) {
            continue;
        }
        relay->wake = (wake != 0) ? wake : CreateEventA(0, 0, 0, 0);
        relay->isStopped = relay->isOpen = relay->isHostThere = 0;
        relay->inFrom = relay->inTo = relay->outFrom = relay->outTo = 0;
        relay->isWanted = 1;
        relay->state = CS_LOOKING;
        relay->isHost = letters == 0;
        memcpy(relay->letters, (letters != 0) ? letters : sOwnLetters, sizeof(relay->letters));
        memcpy(relay->key, sKey, sizeof(sKey));
        for (k = 0; (server[k] != 0) && (k < (SERVER_MAX - 1)); k++) {
            relay->server[k] = server[k];
        }
        relay->server[k] = 0;
        if (CreateThread(0, 0, Relay_Thread, relay, 0, 0) == 0) {
            relay->users = 0;
            return 0;
        }
        return relay;
    }
    return 0;
}

static void StopRelay(Relay* relay) {
    if (relay != 0) {
        relay->isStopped = 1;
        SetEvent(relay->wake);
        FreeRelay(relay);
    }
}

static void Relay_Send(Relay* relay, u32 who, const void* data, s32 size) {
    Packet* packet;

    if ((relay == 0) || !relay->isOpen || (size > PACKET_MAX) || ((relay->outTo - relay->outFrom) >= MOST_WAITING)) {
        return;
    }
    packet = &relay->out[relay->outTo % PACKETS];
    packet->who = who;
    packet->size = size;
    memcpy(packet->data, data, size);
    __sync_synchronize();
    relay->outTo++;
    SetEvent(relay->wake);
}

// ---- Introducing ----
// Both tell where they are on the internet, and then do the same as with two long codes.

enum { INTRO_STRICT = 1, INTRO_LOOKING = 2 };

static void SendIntro(Hub* hub, u32 who) {
    Header intro;
    s32 isStrict = (hub->place.ip != 0) && IsStrict(hub);
    s32 isLooking = (hub->place.ip == 0) && ((Now() - hub->startedAt) < GIVE_UP_MS);

    FillHeader(&hub->nets[0], &intro, MSG_INTRO);
    intro.token = hub->token;
    intro.ack = hub->place.ip;
    intro.route = hub->place.port | ((u32)hub->port << 16);
    intro.roster = (isStrict ? INTRO_STRICT : 0) | (isLooking ? INTRO_LOOKING : 0);
    Relay_Send(hub->relay, who, &intro, sizeof(intro));
}

static void ReceiveIntro(Hub* hub, u32 who, const Header* intro) {
    Place place = { CODE_SWAP, intro->ack, (u16)intro->route };

    if (hub->role == ROLE_HOST) {
        SendIntro(hub, who);
        if ((place.ip != 0) && (place.port != 0)) {
            AddFriend(hub, &place);
        }
        return;
    }
    if (who != 0) {
        return;
    }
    if ((place.ip != 0) && (place.port != 0)) {
        AddRoute(hub, place.ip, place.port, 0);
        AddRoute(hub, place.ip, (u16)(intro->route >> 16), 0); // In case he has opened it
    }
    if (hub->introducedAt == 0.0) {
        // Directly is better, so that gets some time first.
        hub->introducedAt = Now();
    }
    if (!(intro->roster & INTRO_LOOKING) && (hub->readyAt == 0.0) && ((hub->place.ip != 0) || ((Now() - hub->startedAt) > GIVE_UP_MS))) {
        hub->readyAt = Now();
        hub->patience = ((intro->roster & INTRO_STRICT) && IsStrict(hub)) ? 1500.0 : 4000.0;
    }
}

static void UpdateRelay(Hub* hub, double now) {
    Relay* relay = hub->relay;
    Net* host = &hub->nets[0];
    s32 isConnected = host->link == LINK_CONNECTED;

    if (relay == 0) {
        return;
    }
    while (relay->inFrom != relay->inTo) {
        Packet* packet = &relay->in[relay->inFrom % PACKETS];
        Address from = GetRelayAddress(packet->who);
        const Header* header = (const Header*)packet->data;

        __sync_synchronize();
        if ((packet->size >= sizeof(Header)) && (header->magic == MAGIC) && (header->type == MSG_INTRO)) {
            ReceiveIntro(hub, packet->who, header);
        } else {
            memcpy(&hub->received, packet->data, packet->size);
            Hub_Receive(hub, &hub->received, packet->size, &from);
        }
        __sync_synchronize();
        relay->inFrom++;
    }
    if (hub->role == ROLE_HOST) {
        hub->roomId = GetRoomId(relay->letters); // Changes if someone else had the same
        return;
    }
    // Once it goes directly, the server isn't needed any more, until the connection is lost.
    if (!isConnected || IsRelayed(&host->peer)) {
        hub->directSince = 0.0;
        relay->isWanted = 1;
    } else if (hub->directSince == 0.0) {
        hub->directSince = now;
    } else if ((now - hub->directSince) > 5000.0) {
        relay->isWanted = 0;
        hub->introducedAt = hub->readyAt = 0.0;
    }
    if (!relay->isHostThere || !relay->isOpen) {
        return;
    }
    if (!isConnected && ((now - hub->lastIntro) > 500.0)) {
        hub->lastIntro = now;
        SendIntro(hub, 0);
    }
    if (!isConnected && (hub->introducedAt != 0.0) &&
        (((hub->readyAt != 0.0) && ((now - hub->readyAt) > hub->patience)) || ((now - hub->introducedAt) > 12000.0))) {
        Address server = GetRelayAddress(0);

        AddRoute(hub, server.ip, Swap16(server.port), 0);
    }
    if (isConnected && IsRelayed(&host->peer) && ((now - hub->lastHello) > 2000.0)) {
        hub->lastHello = now;
        Hub_SayHello(hub, now); // There may still be a direct way.
    }
}
