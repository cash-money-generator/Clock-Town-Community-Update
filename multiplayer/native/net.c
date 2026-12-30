// The network part. It runs beside the game, so that the game never waits for it.
//
// Each side sends its own player 20 times a second. The other side keeps the last few of those and shows the player a
// moment in the past, blending between them. How far in the past depends on how unevenly the messages arrive.
#include "net.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef short s16;
typedef long long s64;
typedef unsigned long long u64;
typedef u64 SOCKET;
typedef struct { u16 family; u16 port; u32 ip; u8 zero[8]; } Address;

#ifdef _WIN32
#include "system_windows.h"
#else
#include "system_unix.h"
#endif

#define TICK_MS 50.0
#define HISTORY 64
#define WINDOW 80     // messages looked at to see how unevenly they arrive: four seconds
#define COPIES 3      // each message also has the two before it, in case those were lost
#define MAX_GUESS 4.0 // ticks that a player keeps moving without news
#define QUEUE 512
#define SILENCE_MS 5000.0

typedef struct { u32 tick; u32 words[ST_WORDS]; } Snapshot;

enum { MSG_HELLO = 1, MSG_WELCOME, MSG_STATE, MSG_WORLD, MSG_EVENTS, MSG_SHOW, MSG_FULL, MSG_KNOCK, MSG_INTRO };
#define MAGIC 0x4F4F4354

typedef struct {
    u32 magic;
    u16 version;
    u16 type;
    u32 token;   // chosen by who joins, so that nobody else can butt in
    u32 sentAt;  // ms
    u32 echo;    // the other's last sentAt...
    u32 echoAge; // ...and how long ago that came
    u32 count;
    u32 ack; // the first event that hasn't come yet
    u32 route;  // from and to whom: two numbers of 8 bits
    u32 roster; // from the host: who is there, 8 bits each that change with whoever takes the place
} Header;
typedef struct { Header header; Snapshot snapshots[COPIES]; } Message;

typedef struct { Header header; u32 tick; u32 scene; u32 words[WD_PACKET]; } WorldMessage;
// One behind the other: number, tick << 8 | size, words
typedef struct { Header header; u32 words[WD_PACKET]; } EventMessage;
typedef struct { Header header; u32 tick; u32 part; u32 parts; u32 words[WD_PACKET]; } ShowMessage;
typedef union { Header header; Message state; WorldMessage world; EventMessage events; ShowMessage show; } AnyMessage;

// Everything that is only there to be looked at: each tick has a whole new one, and a lost one is skipped.
#define SHOWS 32
typedef struct { u32 tick; u32 parts; u32 has; u32 sizes[SHOW_PACKETS]; u32 words[SHOW_PACKETS][WD_PACKET]; } Show;

#define EVENTS 4096
typedef struct { u32 number; u32 info; double sentAt; s32 sends; u32 words[EV_MAX]; } Event;

#define SEEN 8
typedef struct { u32 tick; u32 words[WD_MAX_WORDS]; } Sight;
typedef struct {
    u32 key;
    u32 scene;
    u32 newest; // 0: nobody
    u8 at;
    u8 wasGuessing;
    Sight seen[SEEN];
    float shown[3];
    float error[3];
} Entity;

typedef struct { double due; s32 size; Address to; AnyMessage message; } Queued;

typedef struct Hub Hub;
typedef struct Relay Relay;

// One for each of the others
typedef struct {
    Hub* hub;
    u32 id;
    s32 link;
    Address peer;
    u32 token;
    double lastHeard;
    u32 lastSentAt;
    double lastSentAtArrived;
    double ping;
    // Sending
    u32 tick;
    Snapshot sent[COPIES];
    // Receiving
    Snapshot history[HISTORY];
    u8 has[HISTORY];
    u32 newest;
    u32 firstTick;
    s32 any;
    double arrival[WINDOW]; // compared to when it was sent, by the other's ticks
    u32 arrivals;
    s32 lost;
    // Playing back
    double head; // the moment shown, in the other's ticks
    s32 started;
    double delay;
    double lastPlay;
    s32 late;
    s32 wasGuessing;
    float shown[3];
    float error[3];
    u32 out[ST_WORDS];
    WorldMessage sending;
    Entity entities[WD_ENTITIES];
    // Events
    u32 session;
    u32 nextOut; // numbers start at 1
    u32 acked;   // everything before this one has arrived
    u32 nextIn;  // the first that hasn't come
    u32 nextTaken;
    EventMessage eventMessage;
    Event outbox[EVENTS];
    Event inbox[EVENTS];
    ShowMessage showMessage;
    Show shows[SHOWS];
    u32 lastShow;
} Net;

#define SERVERS 4
#define HOMES 8
#define ROUTES 32
#define FRIENDS 6
#define IDS 4
#define NAMES_MAX 256
typedef struct { u32 kind; u32 ip; u16 port; } Place;
typedef struct { Address to; s32 isHome; } Route;
typedef struct { Address to; u32 id; double until; double last; } Friend;
typedef struct {
    volatile s32 state; // 0 free, 1 busy, 2 done
    char names[NAMES_MAX];
    Address servers[SERVERS];
    s32 serverCount;
    u32 homes[HOMES]; // Our own addresses at home
    s32 homeCount;
} NameJob;

struct Hub {
    volatile s32 lock;
    volatile s32 running;
    s32 role;
    s32 link; // as long as there is nobody
    SOCKET socket;
    u32 me;
    u32 token; // towards the host
    u32 roster;
    u32 rosterAt;
    u32 places;
    double lastHello;
    // Finding each other
    u16 port; // From the settings
    Place target; // From the code of the host
    Route routes[ROUTES];
    s32 routeCount;
    s32 hasHomes;
    double lastHomeHello;
    Friend friends[FRIENDS];
    s32 wantsCode;
    Place place; // Where we are, on the internet
    u32 ids[IDS]; // Of the codes that we have had
    u32 idAt;
    NameJob* names;
    u32 askToken;
    u32 askServer;
    double startedAt;
    double lastAsk;
    double lastAskAll;
    u32 seenIp[SERVERS];
    u16 seenPort[SERVERS];
    // With a short code
    s32 isAuto;
    Relay* relay;
    u32 roomId;
    double lastIntro;
    double introducedAt;
    double readyAt;
    double patience;
    double directSince;
    // Pretended distance
    double lagMs;
    double jitterMs;
    s32 lossPercent;
    u32 random;
    Queued queue[QUEUE];
    AnyMessage received;
    Net nets[MAX_PLAYERS];
};

static u16 Swap16(u16 value) { return (u16)((value << 8) | (value >> 8)); }

static double Now(void) {
    static double sPerMs;
    s64 value;

    if (sPerMs == 0.0) {
        QueryPerformanceFrequency(&value);
        sPerMs = value / 1000.0;
    }
    QueryPerformanceCounter(&value);
    return value / sPerMs;
}

static void LockHub(Hub* hub) {
    while (__sync_lock_test_and_set(&hub->lock, 1)) { Sleep(0); }
}
static void UnlockHub(Hub* hub) { __sync_lock_release(&hub->lock); }
static void Lock(Net* net) { LockHub(net->hub); }
static void Unlock(Net* net) { UnlockHub(net->hub); }

static u32 Random(Hub* net) {
    net->random ^= net->random << 13;
    net->random ^= net->random >> 17;
    net->random ^= net->random << 5;
    return net->random;
}

static float AsFloat(u32 word) { float f; __builtin_memcpy(&f, &word, 4); return f; }
static u32 AsWord(float f) { u32 word; __builtin_memcpy(&word, &f, 4); return word; }
static float Abs(float f) { return (f < 0.0f) ? -f : f; }

// ---- Sending ----

static s32 IsRelayed(const Address* address);
static void Relay_Send(Relay* relay, u32 who, const void* data, s32 size);

static void SendNow(Hub* net, const void* message, s32 size, const Address* to) {
    if (IsRelayed(to)) {
        Relay_Send(net->relay, (to->ip >> 16) & 0xFF, message, size);
    } else {
        sendto(net->socket, message, size, 0, to, sizeof(Address));
    }
}

static void SendTo(Hub* net, const void* message, s32 size, const Address* to) {
    s32 i;

    if ((net->lagMs <= 0.0) && (net->jitterMs <= 0.0) && (net->lossPercent <= 0)) {
        SendNow(net, message, size, to);
        return;
    }
    if ((s32)(Random(net) % 100) < net->lossPercent) {
        return;
    }
    for (i = 0; i < QUEUE; i++) {
        Queued* queued = &net->queue[i];

        if (queued->size == 0) {
            queued->due = Now() + net->lagMs + (net->jitterMs * (Random(net) % 1000) / 1000.0);
            queued->to = *to;
            memcpy(&queued->message, message, size);
            queued->size = size;
            return;
        }
    }
}

static void Send(Net* net, const void* message, s32 size, const Address* to) { SendTo(net->hub, message, size, to); }

static void SendQueued(Hub* net) {
    double now = Now();
    s32 i;

    for (i = 0; i < QUEUE; i++) {
        if ((net->queue[i].size != 0) && (net->queue[i].due <= now)) {
            SendNow(net, &net->queue[i].message, net->queue[i].size, &net->queue[i].to);
            net->queue[i].size = 0;
        }
    }
}

static void FillHeader(Net* net, Header* header, s32 type) {
    double now = Now();

    header->magic = MAGIC;
    header->version = PROTOCOL_VERSION;
    header->type = type;
    header->token = net->token;
    header->sentAt = (u32)(s64)now;
    header->echo = net->lastSentAt;
    header->echoAge = (net->lastSentAt != 0) ? (u32)(now - net->lastSentAtArrived) : 0;
    header->count = 0;
    header->ack = net->nextIn;
    header->route = (net->hub->me << 8) | net->id;
    header->roster = net->hub->roster;
}

// Whoever is in another area doesn't need to know what goes on here.
static s32 IsSameArea(Net* net) {
    return !net->any || (net->history[net->newest % HISTORY].words[ST_SCENE] == net->sent[0].words[ST_SCENE]);
}

// The game calls this once per tick.
static void Net_Send(Net* net, const u32* words) {
    Message message;
    s32 i;

    Lock(net);
    for (i = COPIES - 1; i > 0; i--) {
        net->sent[i] = net->sent[i - 1];
    }
    net->sent[0].tick = ++net->tick;
    memcpy(net->sent[0].words, words, sizeof(net->sent[0].words));
    if (net->link == LINK_CONNECTED) {
        FillHeader(net, &message.header, MSG_STATE);
        while ((message.header.count < COPIES) && (message.header.count < net->tick)) {
            message.snapshots[message.header.count] = net->sent[message.header.count];
            message.header.count++;
        }
        Send(net, &message, sizeof(Header) + (message.header.count * sizeof(Snapshot)), &net->peer);
    }
    Unlock(net);
}

// The game calls this once per tick, right after the other: records one behind the other, the most important first.
static void Net_SendWorld(Net* net, const u32* words, s32 size, u32 scene) {
    WorldMessage* message = &net->sending;
    s32 packets = 0;
    s32 at = 0;

    Lock(net);
    while ((net->link == LINK_CONNECTED) && IsSameArea(net) && (at < size) && (packets++ < WD_PACKETS)) {
        s32 filled = 0;

        while (at < size) {
            s32 length = WD_LENGTH(words[at + WD_INFO]);

            if ((length > WD_MAX_WORDS) || ((at + length) > size)) {
                size = 0;
                break;
            }
            if ((filled + length) > WD_PACKET) {
                break;
            }
            memcpy(&message->words[filled], &words[at], length * sizeof(u32));
            filled += length;
            at += length;
        }
        FillHeader(net, &message->header, MSG_WORLD);
        message->header.count = filled;
        message->tick = net->tick;
        message->scene = scene;
        Send(net, message, sizeof(Header) + ((2 + filled) * sizeof(u32)), &net->peer);
    }
    Unlock(net);
}

// ---- Events ----

static void ForgetEvents(Net* net) {
    net->nextOut = net->acked = net->nextIn = net->nextTaken = 1;
    memset(net->inbox, 0, sizeof(net->inbox));
    memset(net->shows, 0, sizeof(net->shows));
    net->lastShow = 0;
    net->session++;
}

static s32 Net_SendEvent(Net* net, const u32* words, s32 size) {
    s32 isSent = 0;

    Lock(net);
    if ((net->link == LINK_CONNECTED) && (size > 0) && (size <= EV_MAX) && ((net->nextOut - net->acked) < (EVENTS - 1))) {
        Event* event = &net->outbox[net->nextOut % EVENTS];

        event->number = net->nextOut++;
        event->info = (net->tick << 8) | size;
        event->sentAt = 0.0;
        event->sends = 0;
        memcpy(event->words, words, size * sizeof(u32));
        isSent = 1;
    }
    Unlock(net);
    return isSent;
}

// Everything that hasn't arrived yet, the oldest first. New ones go out twice, so that a lost one is hardly noticed.
static void SendEvents(Net* net, double now) {
    EventMessage* message = &net->eventMessage;
    double wait = (net->ping * 1.3) + 80.0;
    u32 number = net->acked;
    s32 packets;

    for (packets = 0; packets < 2; packets++) {
        s32 filled = 0;

        for (; number != net->nextOut; number++) {
            Event* event = &net->outbox[number % EVENTS];
            s32 size = event->info & 0xFF;

            if ((number - net->acked) > 400) {
                break; // Not more than the line can take
            }
            if ((event->sends > 0) && ((now - event->sentAt) < ((event->sends == 1) ? 45.0 : wait))) {
                continue;
            }
            if ((filled + 2 + size) > WD_PACKET) {
                break;
            }
            message->words[filled] = number;
            message->words[filled + 1] = event->info;
            memcpy(&message->words[filled + 2], event->words, size * sizeof(u32));
            filled += 2 + size;
            event->sends++;
            event->sentAt = now;
        }
        if (filled == 0) {
            break;
        }
        FillHeader(net, &message->header, MSG_EVENTS);
        message->header.count = filled;
        Send(net, message, sizeof(Header) + (filled * sizeof(u32)), &net->peer);
    }
}

static void StoreEvents(Net* net, const EventMessage* message) {
    s32 size = message->header.count;
    s32 at = 0;

    while ((at + 2) <= size) {
        u32 number = message->words[at];
        u32 info = message->words[at + 1];
        s32 length = info & 0xFF;
        Event* event = &net->inbox[number % EVENTS];

        if ((length == 0) || (length > EV_MAX) || ((at + 2 + length) > size)) {
            return;
        }
        // The ones that haven't been taken yet stay where they are.
        if (((number - net->nextTaken) < (EVENTS - 1)) && (event->number != number)) {
            event->number = number;
            event->info = info;
            memcpy(event->words, &message->words[at + 2], length * sizeof(u32));
        }
        at += 2 + length;
    }
    while (net->inbox[net->nextIn % EVENTS].number == net->nextIn) {
        net->nextIn++;
    }
}

// The next one, when what is shown of the other player has come to the moment at which it happened
static s32 Net_TakeEvent(Net* net, u32* words) {
    s32 size = 0;

    Lock(net);
    if ((net->link == LINK_CONNECTED) && (net->nextTaken != net->nextIn) && net->started) {
        Event* event = &net->inbox[net->nextTaken % EVENTS];
        double early = (double)(s32)((event->info >> 8) - ((u32)net->head & 0xFFFFFF));

        if ((early <= 0.5) || (early > 40.0)) {
            size = event->info & 0xFF;
            memcpy(words, event->words, size * sizeof(u32));
            net->nextTaken++;
        }
    }
    Unlock(net);
    return size;
}

// ---- Things to look at ----

static void Net_SendShow(Net* net, const u32* words, s32 size) {
    ShowMessage* message = &net->showMessage;
    s32 parts = (size + WD_PACKET - 1) / WD_PACKET;
    s32 i;

    Lock(net);
    if ((net->link == LINK_CONNECTED) && IsSameArea(net) && (size >= 0) && (parts <= SHOW_PACKETS)) {
        if (parts == 0) {
            parts = 1; // Nothing is news too.
        }
        for (i = 0; i < parts; i++) {
            s32 count = size - (i * WD_PACKET);

            count = (count > WD_PACKET) ? WD_PACKET : count;
            FillHeader(net, &message->header, MSG_SHOW);
            message->header.count = count;
            message->tick = net->tick;
            message->part = i;
            message->parts = parts;
            memcpy(message->words, &words[i * WD_PACKET], count * sizeof(u32));
            Send(net, message, sizeof(Header) + ((3 + count) * sizeof(u32)), &net->peer);
        }
    }
    Unlock(net);
}

static void StoreShow(Net* net, const ShowMessage* message) {
    Show* show = &net->shows[message->tick % SHOWS];

    if ((message->parts == 0) || (message->parts > SHOW_PACKETS) || (message->part >= message->parts) ||
        ((s32)(message->tick - show->tick) < 0)) {
        return;
    }
    if (show->tick != message->tick) {
        show->tick = message->tick;
        show->has = 0;
    }
    show->parts = message->parts;
    show->has |= 1 << message->part;
    show->sizes[message->part] = message->header.count;
    memcpy(show->words[message->part], message->words, message->header.count * sizeof(u32));
}

// The last one before the moment that is shown. Returns -1 if that was given already.
static s32 Net_TakeShow(Net* net, u32* words) {
    Show* best = 0;
    s32 size = -1;
    s32 i;

    Lock(net);
    if ((net->link == LINK_CONNECTED) && net->started) {
        for (i = 0; i < SHOWS; i++) {
            Show* show = &net->shows[i];

            if ((show->has == 0) || (show->has != ((1u << show->parts) - 1)) || ((double)show->tick > (net->head + 0.5)) ||
                ((s32)(show->tick - net->lastShow) <= 0)) {
                continue;
            }
            if ((best == 0) || (show->tick > best->tick)) {
                best = show;
            }
        }
    }
    if (best != 0) {
        size = 0;
        for (i = 0; i < (s32)best->parts; i++) {
            memcpy(&words[size], best->words[i], best->sizes[i] * sizeof(u32));
            size += best->sizes[i];
        }
        net->lastShow = best->tick;
    }
    Unlock(net);
    return size;
}

// ---- Receiving ----

static void ForgetPeer(Net* net) {
    net->any = 0;
    net->started = 0;
    net->arrivals = 0;
    net->lost = 0;
    net->late = 0;
    net->lastSentAt = 0;
    net->ping = 0.0;
    memset(net->has, 0, sizeof(net->has));
    memset(net->entities, 0, sizeof(net->entities));
    ForgetEvents(net);
}

// When the other game itself stood still, such as while loading, everything after that comes later by the same amount.
// That's not a bad connection, so what came before doesn't count any more.
static void NoticeBreak(Net* net) {
    double last[4];
    double low = 1e300;
    double high = -1e300;
    s32 i;

    if (net->arrivals < 8) {
        return;
    }
    for (i = 0; i < 4; i++) {
        last[i] = net->arrival[(net->arrivals - 1 - i) % WINDOW];
        low = (last[i] < low) ? last[i] : low;
        high = (last[i] > high) ? last[i] : high;
    }
    if (((high - low) < 150.0) && ((low - net->arrival[(net->arrivals - 5) % WINDOW]) > 250.0)) {
        for (i = 0; i < 4; i++) {
            net->arrival[i] = last[3 - i];
        }
        net->arrivals = 4;
    }
}

static void Store(Net* net, const Snapshot* snapshot, double now) {
    u32 slot = snapshot->tick % HISTORY;
    u32 i;

    if (net->any) {
        s32 ahead = (s32)(snapshot->tick - net->newest);

        if ((ahead > 2000) || (ahead < -2000)) {
            return;
        }
        if ((ahead <= -HISTORY) || (net->has[slot] && (net->history[slot].tick == snapshot->tick))) {
            return; // Too old, or already here
        }
        if (ahead > 0) {
            for (i = 1; (i < (u32)ahead) && (i < HISTORY); i++) {
                net->has[(net->newest + i) % HISTORY] = 0;
            }
            net->newest = snapshot->tick;
        }
    } else {
        net->any = 1;
        net->newest = snapshot->tick;
        net->firstTick = snapshot->tick;
    }
    net->history[slot] = *snapshot;
    net->has[slot] = 1;
    net->arrival[net->arrivals++ % WINDOW] = now - (snapshot->tick * TICK_MS);
    NoticeBreak(net);
}

static Entity* FindEntity(Net* net, u32 key, u32 scene) {
    Entity* oldest = &net->entities[0];
    s32 i;

    for (i = 0; i < WD_ENTITIES; i++) {
        Entity* entity = &net->entities[i];

        if ((entity->newest != 0) && (entity->key == key) && (entity->scene == scene)) {
            return entity;
        }
        if (entity->newest < oldest->newest) {
            oldest = entity;
        }
    }
    memset(oldest, 0, sizeof(Entity));
    oldest->key = key;
    oldest->scene = scene;
    return oldest;
}

static void StoreWorld(Net* net, const WorldMessage* message) {
    s32 size = message->header.count;
    s32 at = 0;

    if (!net->any || ((s32)(message->tick - net->newest) > 200) || ((s32)(message->tick - net->newest) < -HISTORY)) {
        return;
    }
    while ((at + WD_SIZE) <= size) {
        const u32* words = &message->words[at];
        s32 length = WD_LENGTH(words[WD_INFO]);
        Entity* entity;

        if (((words[WD_INFO] >> 24) > WD_MAX_LIMBS) || ((at + length) > size)) {
            return;
        }
        at += length;
        entity = FindEntity(net, words[WD_KEY], message->scene);
        // One that comes late, or twice, doesn't matter any more.
        if (message->tick > entity->newest) {
            Sight* sight = &entity->seen[entity->at++ % SEEN];

            entity->newest = sight->tick = message->tick;
            memcpy(sight->words, words, length * sizeof(u32));
        }
    }
}

static void Receive(Net* net, const AnyMessage* any, s32 size) {
    const Message* message = &any->state;
    const Header* header = &message->header;
    double now = Now();
    s32 i;

    net->lastHeard = now;
    if (header->echo != 0) {
        double ping = (double)(s32)((u32)(s64)now - header->echo - header->echoAge);

        if ((ping >= 0.0) && (ping < 5000.0)) {
            net->ping = (net->ping == 0.0) ? ping : (net->ping + ((ping - net->ping) * 0.1));
        }
    }
    if (((s32)(header->ack - net->acked) > 0) && ((s32)(net->nextOut - header->ack) >= 0)) {
        net->acked = header->ack;
    }
    net->lastSentAt = header->sentAt;
    net->lastSentAtArrived = now;
    if ((header->type == MSG_STATE) && (header->count <= COPIES) &&
        (size == (s32)(sizeof(Header) + (header->count * sizeof(Snapshot))))) {
        for (i = (s32)header->count - 1; i >= 0; i--) {
            Store(net, &message->snapshots[i], now);
        }
    } else if ((header->type == MSG_WORLD) && (header->count <= WD_PACKET) &&
               (size == (s32)(sizeof(Header) + ((2 + header->count) * sizeof(u32))))) {
        StoreWorld(net, &any->world);
    } else if ((header->type == MSG_EVENTS) && (header->count <= WD_PACKET) &&
               (size == (s32)(sizeof(Header) + (header->count * sizeof(u32))))) {
        StoreEvents(net, &any->events);
    } else if ((header->type == MSG_SHOW) && (header->count <= WD_PACKET) &&
               (size == (s32)(sizeof(Header) + ((3 + header->count) * sizeof(u32))))) {
        StoreShow(net, &any->show);
    }
}

// ---- Who is there ----

#define PLACE(roster, id) (((roster) >> ((id) * 8)) & 0xFF)

static void Leave(Net* net) {
    net->link = LINK_WAITING;
    ForgetPeer(net);
}

static void SetPlace(Hub* hub, u32 id, u32 value) {
    hub->roster = (hub->roster & ~(0xFFu << (id * 8))) | (value << (id * 8));
}

static void TakePlace(Hub* hub, u32 id, const Address* from, u32 token) {
    Net* net = &hub->nets[id];

    ForgetPeer(net);
    net->peer = *from;
    net->token = token;
    net->link = LINK_CONNECTED;
    net->lastHeard = Now();
    hub->places = (hub->places % 255) + 1;
    SetPlace(hub, id, hub->places);
}

static void Answer(Hub* hub, u32 id, u32 token, s32 type, const Address* to) {
    Header answer;

    FillHeader(&hub->nets[(id < MAX_PLAYERS) ? id : 0], &answer, type);
    answer.token = token;
    answer.route = id;
    SendTo(hub, &answer, sizeof(Header), to);
}

static void Welcome(Hub* hub, const Header* header, const Address* from) {
    u32 free = MAX_PLAYERS;
    u32 id;

    // The same one can come in over several ways at once. He picks one, and then talks to us over that one.
    for (id = 1; id < MAX_PLAYERS; id++) {
        if ((hub->nets[id].link == LINK_CONNECTED) && (hub->nets[id].token == header->token)) {
            hub->nets[id].lastHeard = Now();
            Answer(hub, id, header->token, MSG_WELCOME, from);
            return;
        }
    }
    for (id = MAX_PLAYERS - 1; id > 0; id--) {
        Net* net = &hub->nets[id];

        if (net->link != LINK_CONNECTED) {
            free = id;
        } else if ((net->peer.ip == from->ip) && (net->peer.port == from->port)) {
            TakePlace(hub, id, from, header->token); // The same one, who started the game again
            Answer(hub, id, header->token, MSG_WELCOME, from);
            return;
        }
    }
    if (free == MAX_PLAYERS) {
        Answer(hub, 0xFF, header->token, MSG_FULL, from);
        return;
    }
    TakePlace(hub, free, from, header->token);
    Answer(hub, free, header->token, MSG_WELCOME, from);
}

// Everyone who joined talks to the others through the host, who tells who they are.
static void FollowRoster(Hub* hub, const Header* header) {
    u32 id;

    if ((hub->rosterAt != 0) && ((s32)(header->sentAt - hub->rosterAt) < 0)) {
        return; // Overtaken by a newer one
    }
    hub->rosterAt = header->sentAt;
    if (header->roster == hub->roster) {
        return;
    }
    for (id = 1; id < MAX_PLAYERS; id++) {
        Net* net = &hub->nets[id];
        u32 place = PLACE(header->roster, id);
        u32 mine = PLACE(header->roster, hub->me);

        if ((id == hub->me) ||
            ((place == PLACE(hub->roster, id)) && (mine == PLACE(hub->roster, hub->me)))) {
            continue;
        }
        Leave(net);
        if (place != 0) {
            net->link = LINK_CONNECTED;
            net->peer = hub->nets[0].peer;
            net->token = 0x4A000000 | ((id < hub->me) ? ((place << 8) | mine) : ((mine << 8) | place));
            net->lastHeard = Now();
        }
    }
    hub->roster = header->roster;
}

#include "route.h"

static void Hub_Receive(Hub* hub, const AnyMessage* any, s32 size, const Address* from) {
    const Header* header = &any->header;
    u32 sender;
    u32 target;
    Net* net;

    if ((size < (s32)sizeof(Header)) || (header->magic != MAGIC)) {
        return;
    }
    sender = (header->route >> 8) & 0xFF;
    target = header->route & 0xFF;
    if (hub->role == ROLE_HOST) {
        if (header->type == MSG_HELLO) {
            if (header->version != PROTOCOL_VERSION) {
                Answer(hub, 0xFF, header->token, MSG_WELCOME, from); // Lets the other know why it doesn't work
            } else if (IsForUs(hub, header->ack)) {
                Welcome(hub, header, from);
            }
            return;
        }
        if ((header->version != PROTOCOL_VERSION) || (sender == 0) || (sender >= MAX_PLAYERS) || (target >= MAX_PLAYERS)) {
            return;
        }
        net = &hub->nets[sender];
        if (net->link != LINK_CONNECTED) {
            return;
        }
        if ((net->peer.ip != from->ip) || (net->peer.port != from->port)) {
            if ((target != 0) || (header->token != net->token)) {
                return;
            }
            net->peer = *from; // The way he picked, or his router gave him another port
        }
        if (target != 0) {
            net->lastHeard = Now();
            if ((target != sender) && (hub->nets[target].link == LINK_CONNECTED)) {
                SendTo(hub, any, size, &hub->nets[target].peer);
            }
            return;
        }
        if (header->token == net->token) {
            Receive(net, any, size);
        }
        return;
    }
    net = &hub->nets[0];
    if (header->type == MSG_KNOCK) {
        // The host has our code. His router may use another port for us than for others.
        if ((net->link != LINK_CONNECTED) && (header->ack != 0) && (hub->ids[0] != 0) && IsForUs(hub, header->ack)) {
            AddRoute(hub, from->ip, Swap16(from->port), 0);
        }
        return;
    }
    if (net->link != LINK_CONNECTED) {
        if (header->token != hub->token) {
            return; // Only the host knows it, wherever he answers from.
        }
        net->peer = *from;
    } else if ((net->peer.ip != from->ip) || (net->peer.port != from->port)) {
        s32 isBetter = (header->type == MSG_WELCOME) && IsRelayed(&net->peer) && !IsRelayed(from);

        if (!isBetter && ((sender != 0) || (header->token != hub->token) || (header->type == MSG_WELCOME) ||
            ((Now() - net->lastHeard) < 1000.0))) {
            return;
        }
        for (sender = 0; sender < MAX_PLAYERS; sender++) {
            hub->nets[sender].peer = *from; // His router gave him another port.
        }
        sender = 0;
    }
    if (header->version != PROTOCOL_VERSION) {
        hub->link = LINK_OTHER_VERSION;
        return;
    }
    if (sender != 0) {
        net = (sender < MAX_PLAYERS) ? &hub->nets[sender] : net;
        if ((net->id == sender) && (net->link == LINK_CONNECTED) && (target == hub->me) && (header->token == net->token)) {
            Receive(net, any, size);
        }
        return;
    }
    if (header->token != hub->token) {
        return;
    }
    if (net->link != LINK_CONNECTED) {
        if (header->type == MSG_FULL) {
            hub->link = LINK_FULL; // Goes on asking, for when there is room again
        }
        if ((header->type != MSG_WELCOME) || (target == 0) || (target >= MAX_PLAYERS)) {
            return;
        }
        ForgetPeer(net);
        net->token = hub->token;
        net->link = LINK_CONNECTED;
        hub->me = target;
        hub->roster = hub->rosterAt = 0;
    }
    if (target == hub->me) {
        FollowRoster(hub, header);
        Receive(net, any, size);
    }
}

#include "relay.h"

static u32 THREAD Net_Thread(void* arg) {
    Hub* hub = arg;
    u32 id;

    while (hub->running) {
        s32 ready = WaitForMessage(hub->socket);
        Net* host = &hub->nets[0];
        double now;

        LockHub(hub);
        if (ready > 0) {
            for (;;) {
                Address from;
                s32 fromSize = sizeof(from);
                s32 size = recvfrom(hub->socket, &hub->received, sizeof(hub->received), 0, &from, &fromSize);

                if (size <= 0) {
                    break;
                }
                if (!ReceivePlace(hub, &hub->received, size, &from)) {
                    Hub_Receive(hub, &hub->received, size, &from);
                }
            }
        }
        now = Now();
        UpdateRelay(hub, now);
        if (hub->role == ROLE_HOST) {
            for (id = 1; id < MAX_PLAYERS; id++) {
                if ((hub->nets[id].link == LINK_CONNECTED) && ((now - hub->nets[id].lastHeard) > SILENCE_MS)) {
                    Leave(&hub->nets[id]);
                    SetPlace(hub, id, 0);
                }
            }
        } else if ((host->link == LINK_CONNECTED) && ((now - host->lastHeard) > SILENCE_MS)) {
            for (id = 0; id < MAX_PLAYERS; id++) {
                Leave(&hub->nets[id]);
            }
            hub->link = LINK_WAITING;
            hub->token = Random(hub); // So that the host starts afresh too
        }
        if ((hub->role == ROLE_JOIN) && (host->link != LINK_CONNECTED) && ((now - hub->lastHello) > 250.0)) {
            hub->lastHello = now;
            Hub_SayHello(hub, now);
        }
        if (hub->role == ROLE_HOST) {
            KnockAtFriends(hub, now);
        }
        UpdatePlace(hub, now);
        for (id = 0; id < MAX_PLAYERS; id++) {
            if (hub->nets[id].link == LINK_CONNECTED) {
                SendEvents(&hub->nets[id], now);
            }
        }
        SendQueued(hub);
        UnlockHub(hub);
        if (ready < 0) {
            Sleep(2);
        }
    }
    StopRelay(hub->relay);
    closesocket(hub->socket);
    hub->running = -1;
    return 0;
}

// Only numbers, like 192.168.1.20
static s32 ParseAddress(const char* text, u32* ip) {
    u32 result = 0;
    s32 part;

    while (*text == ' ') { text++; }
    for (part = 0; part < 4; part++) {
        u32 value = 0;
        s32 digits = 0;

        while ((*text >= '0') && (*text <= '9') && (digits < 4)) {
            value = (value * 10) + (*text++ - '0');
            digits++;
        }
        if ((digits == 0) || (value > 255) || ((part < 3) && (*text++ != '.'))) {
            return 0;
        }
        result |= value << (part * 8);
    }
    while (*text == ' ') { text++; }
    *ip = result;
    return *text == 0;
}

// Joins at the target, which is an address or a code. A host only needs it to try things out on one computer.
static s32 Net_Start(Hub* net, s32 role, const char* address, const Place* target, const u32* room, const char* relay, s32 way,
                     const char* servers, s32 port, s32 lag, s32 jitter, s32 loss) {
    s32 i;
    static u8 sWsaData[1024];
    Address local = { 2, 0, 0, { 0 } };
    u32 ip = 0;
    u32 yes = 1;
    u32 off = 0;
    s64 seed;
    s32 tries;

    if (net->running == 1) {
        net->running = 0;
        while (net->running != -1) { Sleep(1); }
    }
    memset(net, 0, sizeof(Hub));
    for (i = 0; i < MAX_PLAYERS; i++) {
        net->nets[i].hub = net;
        net->nets[i].id = i;
        net->nets[i].link = LINK_WAITING;
    }
    if ((role != ROLE_HOST) && (role != ROLE_JOIN)) {
        return 1;
    }
    net->link = LINK_FAILED;
    if ((((role == ROLE_JOIN) && (target == 0) && (room == 0)) || (address[0] != 0)) && !ParseAddress(address, &ip)) {
        return 0;
    }
    if (WSAStartup(0x0202, sWsaData) != 0) {
        return 0;
    }
    net->socket = socket(2, 2, 17);
    if (net->socket == (SOCKET)-1) {
        return 0;
    }
    if (role == ROLE_HOST) {
        local.ip = ip;
        local.port = Swap16((u16)port);
    } else if ((target != 0) || (room != 0)) {
        if (target != 0) {
            net->target = *target;
            AddRoute(net, target->ip, target->port, 0);
        }
        local.port = Swap16((u16)((port % 65535) + 1)); // Always the same, because then the code often is, too
    } else {
        AddRoute(net, ip, (u16)port, 0);
        local.ip = ((ip & 0xFF) == 127) ? ip : 0;
    }
    for (tries = 0; bind(net->socket, &local, sizeof(local)) != 0; tries++) {
        if ((role == ROLE_HOST) || (tries == 4)) {
            closesocket(net->socket);
            return 0;
        }
        local.port = (tries == 3) ? 0 : Swap16((u16)((port + 2 + tries) % 65536));
    }
    setsockopt(net->socket, 0xFFFF, 0x20, &yes, sizeof(yes)); // Can ask everyone at home
    ioctlsocket(net->socket, (s32)0x8004667E, &yes); // Doesn't wait
    ioctlsocket(net->socket, (s32)0x9800000C, &off); // Doesn't give up if the other isn't there yet
    QueryPerformanceCounter(&seed);
    net->random = (u32)seed ^ (u32)(seed >> 20) ^ (role * 0x9E3779B9u);
    net->random |= 1;
    Random(net);
    Random(net);
    net->token = (role == ROLE_JOIN) ? Random(net) : 0;
    net->role = role;
    net->me = (role == ROLE_JOIN) ? 0xFF : 0;
    net->roster = (role == ROLE_HOST) ? 1 : 0;
    net->lagMs = lag * 0.5;
    net->jitterMs = jitter;
    net->lossPercent = loss;
    net->port = (u16)port;
    net->startedAt = Now();
    net->askToken = Random(net);
    net->wantsCode = (role == ROLE_HOST) ? (way != WAY_ADDRESS) : ((room != 0) || ((target != 0) && (target->kind == CODE_SWAP)));
    net->isAuto = (role == ROLE_HOST) ? (way == WAY_AUTO) : (room != 0);
    net->place.kind = ((role == ROLE_HOST) && (way == WAY_PORT)) ? CODE_PORT : CODE_SWAP;
    if (net->wantsCode || (target != 0)) {
        net->names = StartLookingUp(net->wantsCode ? servers : "");
    }
    if (net->isAuto) {
        net->relay = StartRelay(relay, (role == ROLE_HOST) ? 0 : room);
        net->roomId = (role == ROLE_HOST) ? 1 : GetRoomId(room);
    }
    net->link = LINK_WAITING;
    net->running = 1;
    StayLoaded();
    if (CreateThread(0, 0, Net_Thread, net, 0, 0) == 0) {
        net->running = 0;
        net->link = LINK_FAILED;
        StopRelay(net->relay);
        closesocket(net->socket);
        return 0;
    }
    return 1;
}

// ---- Playing back ----

// The best moment to show now, in the other's ticks
static double GetTarget(Net* net, double now) {
    s32 count = (net->arrivals < WINDOW) ? (s32)net->arrivals : WINDOW;
    double sorted[WINDOW];
    double wanted;
    s32 i;
    s32 j;

    for (i = 0; i < count; i++) {
        double value = net->arrival[i];

        for (j = i; (j > 0) && (sorted[j - 1] > value); j--) {
            sorted[j] = sorted[j - 1];
        }
        sorted[j] = value;
    }
    // Late enough for 19 of 20 messages, and one tick more because it takes two to blend
    wanted = sorted[(count * 19) / 20 - ((count % 20) == 0)] - sorted[0] + TICK_MS;
    if (count < 10) {
        wanted += TICK_MS;
    }
    net->delay = wanted;
    return (now - sorted[0] - wanted) / TICK_MS;
}

static u32 BlendAngles(u32 a, u32 b, float t) {
    s16 highA = (s16)(a >> 16);
    s16 lowA = (s16)a;
    s16 high = highA + (s16)((s16)((s16)(b >> 16) - highA) * t);
    s16 low = lowA + (s16)((s16)((s16)b - lowA) * t);

    return ((u32)(u16)high << 16) | (u16)low;
}

static void Blend(u32* out, const Snapshot* a, const Snapshot* b, float t) {
    s32 i;

    memcpy(out, (t < 0.5f) ? a->words : b->words, sizeof(a->words));
    if ((a->words[ST_SCENE] != b->words[ST_SCENE]) || ((a->words[ST_MODEL] >> 24) != (b->words[ST_MODEL] >> 24))) {
        return;
    }
    for (i = ST_X; i <= ST_Z; i++) {
        // Doesn't glide when put somewhere else
        if (Abs(AsFloat(b->words[i]) - AsFloat(a->words[i])) > (150.0f * (s32)(b->tick - a->tick))) {
            return;
        }
    }
    for (i = ST_X; i <= ST_Z; i++) {
        out[i] = AsWord(AsFloat(a->words[i]) + ((AsFloat(b->words[i]) - AsFloat(a->words[i])) * t));
    }
    for (i = ST_ROT_XY; i < ST_ANGLES_END; i++) {
        out[i] = BlendAngles(a->words[i], b->words[i], t);
    }
    for (i = ST_SCALE_X; i < ST_FLOATS_END; i++) {
        out[i] = AsWord(AsFloat(a->words[i]) + ((AsFloat(b->words[i]) - AsFloat(a->words[i])) * t));
    }
}

static Snapshot* Find(Net* net, u32 tick, s32 step, s32 tries) {
    while (tries-- > 0) {
        Snapshot* snapshot = &net->history[tick % HISTORY];

        if (net->has[tick % HISTORY] && (snapshot->tick == tick)) {
            return snapshot;
        }
        tick += step;
    }
    return 0;
}

// The game calls this once per tick. Gives what to show of the other player, if anything.
static s32 Net_Play(Net* net, u32* words) {
    double now = Now();
    double target;
    double ahead;
    double error;
    u32 whole;
    Snapshot* a;
    Snapshot* b;
    s32 isGuessing = 0;
    s32 i;

    Lock(net);
    if ((net->link != LINK_CONNECTED) || (net->arrivals < 3)) {
        Unlock(net);
        return 0;
    }
    target = GetTarget(net, now);
    error = target - (net->head + 1.0);
    if (!net->started || (error > 12.0) || (error < -12.0)) {
        net->head = target;
        net->started = 1;
        net->error[0] = net->error[1] = net->error[2] = 0.0f;
        net->wasGuessing = 0;
        error = 0.0;
    } else {
        // Exactly one tick each time, but a bit faster or slower to stay at the right distance
        double change = error * 0.05;

        change = (change > 0.08) ? 0.08 : ((change < -0.08) ? -0.08 : change);
        net->head += 1.0 + change;
    }
    if (net->head < net->firstTick) {
        net->head = net->firstTick;
    }
    ahead = net->head - net->newest;
    if (ahead > 0.0) {
        // Nothing newer has come: keeps going the same way for a moment
        a = Find(net, net->newest, -1, 1);
        b = Find(net, net->newest - 1, -1, 4);
        if (ahead > MAX_GUESS) {
            ahead = MAX_GUESS;
        }
        memcpy(net->out, a->words, sizeof(net->out));
        if ((b != 0) && (a->words[ST_SCENE] == b->words[ST_SCENE])) {
            for (i = ST_X; i <= ST_Z; i++) {
                float speed = (AsFloat(a->words[i]) - AsFloat(b->words[i])) / (s32)(a->tick - b->tick);

                if (Abs(speed) < 60.0f) {
                    net->out[i] = AsWord(AsFloat(a->words[i]) + (speed * (float)ahead));
                }
            }
        }
        isGuessing = 1;
        net->late++;
    } else {
        whole = (u32)net->head;
        a = Find(net, whole, -1, HISTORY / 2);
        b = Find(net, whole + 1, 1, HISTORY / 2);
        if (a == 0) {
            a = b;
        }
        if (b == 0) {
            b = a;
        }
        if (a == 0) {
            Unlock(net);
            return 0;
        }
        if (a == b) {
            memcpy(net->out, a->words, sizeof(net->out));
        } else {
            Blend(net->out, a, b, (float)((net->head - a->tick) / (s32)(b->tick - a->tick)));
        }
    }
    // Slides from the guessed place to the real one, instead of jumping
    for (i = 0; i < 3; i++) {
        float real = AsFloat(net->out[ST_X + i]);

        if (net->wasGuessing && !isGuessing) {
            float speed = 0.0f;

            net->error[i] = net->shown[i] - real;
            if ((a != 0) && (b != 0) && (a != b)) {
                speed = (AsFloat(b->words[ST_X + i]) - AsFloat(a->words[ST_X + i])) / (s32)(b->tick - a->tick);
            }
            net->error[i] += speed;
        }
        net->error[i] *= 0.75f;
        if (Abs(net->error[i]) > 100.0f) {
            net->error[i] = 0.0f;
        }
        net->shown[i] = real + net->error[i];
        net->out[ST_X + i] = AsWord(net->shown[i]);
    }
    net->wasGuessing = isGuessing;
    memcpy(words, net->out, sizeof(net->out));
    Unlock(net);
    return 1;
}

static u32 BlendSmallAngles(u32 a, u32 b, float t) {
    u32 result = 0;
    s32 i;

    for (i = 0; i < 30; i += 10) {
        s32 from = (a >> i) & 0x3FF;
        s32 change = (((s32)((b >> i) & 0x3FF) - from) << 22) >> 22;

        result |= ((u32)(from + (s32)((change * t) + ((change < 0) ? -0.5f : 0.5f))) & 0x3FF) << i;
    }
    return result;
}

// Everything that the other game looks after, at the same moment as where the other player is shown
static s32 Net_PlayWorld(Net* net, u32* words, s32 most, u32 scene) {
    s32 count = 0;
    s32 at = 0;
    s32 n;

    Lock(net);
    for (n = 0; (n < WD_ENTITIES) && (net->link == LINK_CONNECTED) && net->started; n++) {
        Entity* entity = &net->entities[n];
        const Sight* a = 0; // The last before this moment...
        const Sight* b = 0; // ...and the first after it
        const Sight* before = 0;
        u32* out = &words[at];
        s32 length;
        s32 isGuessing = 0;
        s32 i;

        if ((entity->newest == 0) || (entity->scene != scene) || ((net->head - entity->newest) > 20.0)) {
            continue;
        }
        for (i = 0; i < SEEN; i++) {
            const Sight* sight = &entity->seen[i];

            if (sight->tick == 0) {
                continue;
            }
            if (sight->tick <= net->head) {
                if ((a == 0) || (sight->tick > a->tick)) {
                    before = a;
                    a = sight;
                } else if ((before == 0) || (sight->tick > before->tick)) {
                    before = sight;
                }
            } else if ((b == 0) || (sight->tick < b->tick)) {
                b = sight;
            }
        }
        if (a == 0) {
            continue;
        }
        length = WD_LENGTH(a->words[WD_INFO]);
        if ((at + length) > most) {
            break;
        }
        memcpy(out, a->words, length * sizeof(u32));
        if ((b != 0) && ((b->tick - a->tick) <= 20) && ((a->words[WD_INFO] >> 24) == (b->words[WD_INFO] >> 24))) {
            float t = (float)((net->head - a->tick) / (b->tick - a->tick));
            s32 isNear = 1;

            for (i = WD_X; i <= WD_Z; i++) {
                isNear &= Abs(AsFloat(b->words[i]) - AsFloat(a->words[i])) < (100.0f * (b->tick - a->tick));
            }
            if (isNear) {
                for (i = WD_X; i <= WD_Z; i++) {
                    out[i] = AsWord(AsFloat(a->words[i]) + ((AsFloat(b->words[i]) - AsFloat(a->words[i])) * t));
                }
                out[WD_SCALE] = AsWord(AsFloat(a->words[WD_SCALE]) + ((AsFloat(b->words[WD_SCALE]) - AsFloat(a->words[WD_SCALE])) * t));
                out[WD_ROT_XY] = BlendAngles(a->words[WD_ROT_XY], b->words[WD_ROT_XY], t);
                out[WD_ROT_Z_YAW] = BlendAngles(a->words[WD_ROT_Z_YAW], b->words[WD_ROT_Z_YAW], t);
                if (length > WD_SIZE) {
                    out[WD_ROOT] = BlendAngles(a->words[WD_ROOT], b->words[WD_ROOT], t);
                    out[WD_ROOT + 1] = BlendAngles(a->words[WD_ROOT + 1], b->words[WD_ROOT + 1], t);
                }
                for (i = WD_JOINTS; i < length; i++) {
                    out[i] = BlendSmallAngles(a->words[i], b->words[i], t);
                }
            }
        } else if (b == 0) {
            // Nothing newer: goes on for a moment
            float ahead = (float)(net->head - a->tick);

            isGuessing = 1;
            ahead = (ahead > 3.0f) ? 3.0f : ahead;
            if ((before != 0) && ((a->tick - before->tick) <= 10)) {
                for (i = WD_X; i <= WD_Z; i++) {
                    float speed = (AsFloat(a->words[i]) - AsFloat(before->words[i])) / (a->tick - before->tick);

                    if (Abs(speed) < 30.0f) {
                        out[i] = AsWord(AsFloat(a->words[i]) + (speed * ahead));
                    }
                }
            }
        }
        for (i = 0; i < 3; i++) {
            float real = AsFloat(out[WD_X + i]);

            if (entity->wasGuessing && !isGuessing) {
                entity->error[i] = entity->shown[i] - real;
                if (b != 0) {
                    entity->error[i] += (AsFloat(b->words[WD_X + i]) - AsFloat(a->words[WD_X + i])) / (b->tick - a->tick);
                }
                if (Abs(entity->error[i]) > 100.0f) {
                    entity->error[i] = 0.0f;
                }
            }
            entity->error[i] *= 0.75f;
            entity->shown[i] = real + entity->error[i];
            out[WD_X + i] = AsWord(entity->shown[i]);
        }
        entity->wasGuessing = (u8)isGuessing;
        at += length;
        count++;
    }
    Unlock(net);
    return count;
}

static void Net_Info(Net* net, u32* info) {
    Lock(net);
    info[INFO_LINK] = net->link;
    info[INFO_PING] = (u32)(net->ping + 0.5);
    info[INFO_DELAY] = (u32)(net->delay + 0.5);
    info[INFO_LOST] = 0;
    info[INFO_LATE] = net->late;
    info[INFO_SESSION] = net->session;
    info[INFO_WAITING] = net->nextOut - net->acked;
    if (net->any) {
        s32 i;

        for (i = 1; i < HISTORY; i++) {
            u32 tick = net->newest - i;

            if (((s32)(tick - net->firstTick) >= 0) && !net->has[tick % HISTORY]) {
                info[INFO_LOST]++;
            }
        }
    }
    Unlock(net);
}

#ifndef TEST
// ---- What the mod calls ----
// The port passes its registers, 8 bytes each: arguments in 4 to 7 and then the stack, the result in 2. The game's
// memory has each word the right way round for this computer.
EXPORT u32 recomp_api_version = 1;

static Hub sNet;

// The one that is meant, or nobody
static Net* GetNet(s64 id) {
    static Net sNobody;
    static Hub sNowhere;

    if (((s32)id >= 0) && ((s32)id < MAX_PLAYERS) && (sNet.running == 1)) {
        return &sNet.nets[(s32)id];
    }
    sNobody.hub = &sNowhere;
    return &sNobody;
}

#define WORDS(address) ((u32*)(rdram + ((u32)(address) - 0x80000000u)))

static s32 PrintAddress(char* text, const u32* parts) {
    s32 size = 0;
    s32 i;

    for (i = 0; i < 4; i++) {
        u32 value = parts[i] & 0xFF;

        if (value >= 100) { text[size++] = (char)('0' + (value / 100)); }
        if (value >= 10) { text[size++] = (char)('0' + ((value / 10) % 10)); }
        text[size++] = (char)('0' + (value % 10));
        if (i < 3) { text[size++] = '.'; }
    }
    text[size] = 0;
    return size;
}

// Takes the first word, without a port behind it
static s32 ReadAddress(const char* from, s32 size, u32* parts) {
    char text[20];
    u32 ip;
    s32 i = 0;
    s32 n = 0;

    while ((i < size) && ((from[i] == ' ') || (from[i] == '\t') || (from[i] == '\r') || (from[i] == '\n'))) { i++; }
    while ((i < size) && (((from[i] >= '0') && (from[i] <= '9')) || (from[i] == '.'))) {
        if (n == 19) {
            return 0;
        }
        text[n++] = from[i++];
    }
    text[n] = 0;
    if (((i < size) && (from[i] != 0) && (from[i] != ':') && (from[i] != ' ') && (from[i] != '\t') && (from[i] != '\r') &&
         (from[i] != '\n')) || !ParseAddress(text, &ip) || ((ip & 0xFF) == 0)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        parts[i] = (ip >> (i * 8)) & 0xFF;
    }
    return 1;
}

// Finds an address or a code in a text, or both. Whichever comes first is the one to use.
static s32 ReadTarget(const char* text, s32 size, u32* target) {
    s32 isFound = 0;
    s32 i;

    for (i = 0; i < size; i++) {
        s32 isStart = (i == 0) || !(((text[i - 1] >= '0') && (text[i - 1] <= '9')) || (text[i - 1] == '.') || (text[i - 1] == '-'));

        if (text[i] == 0) {
            break;
        }
        if (isStart && (text[i] >= '0') && (text[i] <= '9') && ReadAddress(&text[i], size - i, &target[TG_PARTS])) {
            target[TG_KIND] = TG_ADDRESS;
            isFound = 1;
            break;
        }
    }
    size = i; // A code only counts first when it comes before that.
    {
        u32 letters[CODE_LETTERS];

        if (FindCode(text, size, letters)) {
            memcpy(&target[TG_LETTERS], letters, sizeof(letters));
            target[TG_KIND] = TG_CODE;
            isFound = 1;
        } else if (FindShortCode(text, size, letters)) {
            memset(&target[TG_LETTERS], 0, CODE_LETTERS * sizeof(u32));
            memcpy(&target[TG_LETTERS], letters, SHORT_LETTERS * sizeof(u32));
            target[TG_KIND] = TG_SHORT;
            isFound = 1;
        }
    }
    return isFound;
}

static s32 PrintCode(char* text, const u32* letters, s32 count) {
    s32 size = 0;
    s32 i;

    for (i = 0; i < count; i++) {
        if ((i != 0) && ((i % 4) == 0)) { text[size++] = '-'; }
        text[size++] = LETTERS[letters[i] & 31];
    }
    text[size] = 0;
    return size;
}

// The address or code is kept beside the save.
static void* OpenFile(u8* rdram, u32 savePath, const char* name, s32 isWriting) {
    static char sPath[1024];
    s32 end = 0;
    s32 i;

    for (i = 0; i < 950; i++) {
        sPath[i] = (char)rdram[((savePath - 0x80000000u) + i) ^ 3];
        if (sPath[i] == 0) {
            break;
        }
        if ((sPath[i] == '/') || (sPath[i] == '\\')) {
            end = i + 1;
        }
    }
    if ((sPath[i] != 0) || (end == 0)) {
        return (void*)-1;
    }
    while (*name != 0) {
        sPath[end++] = *name++;
    }
    sPath[end] = 0;
    return OpenPath(sPath, isWriting);
}

EXPORT void coop_load(u8* rdram, s64* registers) {
    void* file = OpenFile(rdram, (u32)registers[4], "two_player_address.txt", 0);
    char text[256];
    u32 size = 0;

    registers[2] = 0;
    WORDS(registers[5])[TG_WAY] = WAY_AUTO;
    WORDS(registers[5])[TG_KIND] = TG_SHORT;
    if (file != (void*)-1) {
        if (ReadFile(file, text, sizeof(text), &size, 0)) {
            u32* target = WORDS(registers[5]);

            registers[2] = ReadTarget(text, (s32)size, target);
            if ((size > 4) && (text[size - 2] == '=')) {
                target[TG_WAY] = (u32)(text[size - 1] - '0') % WAY_MAX;
            }
        }
        CloseHandle(file);
    }
}

EXPORT void coop_save(u8* rdram, s64* registers) {
    void* file = OpenFile(rdram, (u32)registers[4], "two_player_address.txt", 1);
    u32* target = WORDS(registers[5]);
    char text[40];
    u32 size = (target[TG_KIND] == TG_CODE) ? PrintCode(text, &target[TG_LETTERS], CODE_LETTERS) :
               (target[TG_KIND] == TG_SHORT) ? PrintCode(text, &target[TG_LETTERS], SHORT_LETTERS) : PrintAddress(text, &target[TG_PARTS]);

    memcpy(&text[size], "\nway=", 5);
    text[size + 5] = (char)('0' + target[TG_WAY]);
    size += 6;
    if (file != (void*)-1) {
        WriteFile(file, text, size, &size, 0);
        CloseHandle(file);
    }
}

// Name and color, as chosen in the menu: save path, words, how many, whether to write them
EXPORT void coop_keep(u8* rdram, s64* registers) {
    void* file = OpenFile(rdram, (u32)registers[4], "multiplayer_player.dat", (s32)registers[7]);
    u32 size = (u32)registers[6] * sizeof(u32);
    u32 done = 0;

    if (file != (void*)-1) {
        if ((s32)registers[7]) {
            WriteFile(file, WORDS(registers[5]), size, &done, 0);
        } else {
            ReadFile(file, WORDS(registers[5]), size, &done, 0);
        }
        CloseHandle(file);
    }
    registers[2] = done == size;
}

// Only looks at the clipboard when asked to, and only takes an address or a code from it
EXPORT void coop_paste(u8* rdram, s64* registers) {
    static char sText[1000];
    s32 size = ReadClipboard(sText, sizeof(sText));

    registers[2] = (size > 0) ? ReadTarget(sText, size, WORDS(registers[4])) : 0;
}

// Puts our own code on the clipboard, so that it can be sent to the others.
EXPORT void coop_copy(u8* rdram, s64* registers) {
    u32 info[CI_WORDS];
    char text[40];

    registers[2] = 0;
    Net_GetCode(&sNet, info);
    if ((info[CI_STATE] != CS_READY) && (info[CI_STATE] != CS_STRICT)) {
        return;
    }
    PrintCode(text, &info[CI_LETTERS], (info[CI_KIND] == CODE_SHORT) ? SHORT_LETTERS : CODE_LETTERS);
    registers[2] = WriteClipboard(text);
}

EXPORT void coop_code(u8* rdram, s64* registers) { Net_GetCode(&sNet, WORDS(registers[4])); }

// Whether these letters are a real code (of a short one or not), and then what kind plus 1
EXPORT void coop_check(u8* rdram, s64* registers) {
    Place place;

    if ((s32)registers[5]) {
        registers[2] = IsShortCode(WORDS(registers[4])) ? (CODE_SHORT + 1) : 0;
        return;
    }
    registers[2] = ReadCode(WORDS(registers[4]), &place) ? (s32)(place.kind + 1) : 0;
}

// The host lets the one with this code in.
EXPORT void coop_friend(u8* rdram, s64* registers) {
    Place place;

    registers[2] = ReadCode(WORDS(registers[4]), &place) && Net_AddFriend(&sNet, &place);
}

static void ReadText(u8* rdram, u32 from, char* to, s32 most) {
    s32 i;

    for (i = 0; (from != 0) && (i < (most - 1)); i++) {
        to[i] = (char)rdram[((from - 0x80000000u) + i) ^ 3];
        if (to[i] == 0) {
            break;
        }
    }
    to[i] = 0;
}

// role, target, port, and the options
EXPORT void coop_start(u8* rdram, s64* registers) {
    u32* target = WORDS(registers[5]);
    u32* options = WORDS(registers[7]);
    s32 role = (s32)registers[4];
    char servers[NAMES_MAX];
    char relay[SERVER_MAX];
    char text[20];
    Place place;
    s32 isCode = (role == ROLE_JOIN) && (target[TG_KIND] == TG_CODE);
    s32 isShort = (role == ROLE_JOIN) && (target[TG_KIND] == TG_SHORT);

    // Hosting listens to everyone, except when trying it out with two games on one computer.
    text[0] = 0;
    if ((role == ROLE_JOIN) ? (!isCode && !isShort) : ((options[OPT_WAY] == WAY_ADDRESS) && (target[TG_PARTS] == 127))) {
        PrintAddress(text, &target[TG_PARTS]);
    }
    ReadText(rdram, options[OPT_SERVERS], servers, NAMES_MAX);
    ReadText(rdram, options[OPT_RELAY], relay, SERVER_MAX);
    if ((isCode && !ReadCode(&target[TG_LETTERS], &place)) || (isShort && !IsShortCode(&target[TG_LETTERS]))) {
        role = ROLE_OFF;
    }
    registers[2] = Net_Start(&sNet, role, text, isCode ? &place : 0, isShort ? &target[TG_LETTERS] : 0, relay, options[OPT_WAY], servers, (s32)registers[6],
                             options[OPT_PING], options[OPT_JITTER], options[OPT_LOSS]);
}
// Each of the others is told the same.
EXPORT void coop_send(u8* rdram, s64* registers) {
    s32 id;

    for (id = 0; id < MAX_PLAYERS; id++) {
        Net_Send(GetNet(id), WORDS(registers[4]));
    }
}
EXPORT void coop_world_send(u8* rdram, s64* registers) {
    s32 id;

    for (id = 0; id < MAX_PLAYERS; id++) {
        Net_SendWorld(GetNet(id), WORDS(registers[4]), (s32)registers[5], (u32)registers[6]);
    }
}
EXPORT void coop_show_send(u8* rdram, s64* registers) {
    s32 id;

    for (id = 0; id < MAX_PLAYERS; id++) {
        Net_SendShow(GetNet(id), WORDS(registers[4]), (s32)registers[5]);
    }
}
// words, size, and a bit for each one it's for. Returns the bits of those for whom there was no room.
EXPORT void coop_event_send(u8* rdram, s64* registers) {
    s32 id;
    u32 left = 0;

    for (id = 0; id < MAX_PLAYERS; id++) {
        Net* net = GetNet(id);

        if ((((u32)registers[6] >> id) & 1) && (net->link == LINK_CONNECTED) &&
            !Net_SendEvent(net, WORDS(registers[4]), (s32)registers[5])) {
            left |= 1u << id;
        }
    }
    registers[2] = (s32)left;
}
// And these are about one of them.
EXPORT void coop_world_play(u8* rdram, s64* registers) {
    registers[2] = Net_PlayWorld(GetNet(registers[7]), WORDS(registers[4]), (s32)registers[5], (u32)registers[6]);
}
EXPORT void coop_show_take(u8* rdram, s64* registers) { registers[2] = Net_TakeShow(GetNet(registers[5]), WORDS(registers[4])); }
EXPORT void coop_event_take(u8* rdram, s64* registers) { registers[2] = Net_TakeEvent(GetNet(registers[5]), WORDS(registers[4])); }
EXPORT void coop_play(u8* rdram, s64* registers) { registers[2] = Net_Play(GetNet(registers[5]), WORDS(registers[4])); }

// About one of them, or with -1 about everything: then the connection is the slowest one.
EXPORT void coop_info(u8* rdram, s64* registers) {
    u32* info = WORDS(registers[4]);
    s32 id;

    memset(info, 0, INFO_WORDS * sizeof(u32));
    if ((s32)registers[5] >= 0) {
        Net_Info(GetNet(registers[5]), info);
        return;
    }
    info[INFO_LINK] = (sNet.role != ROLE_OFF) || (sNet.link == LINK_FAILED) ? sNet.link : LINK_OFF;
    info[INFO_ME] = (sNet.me < MAX_PLAYERS) ? sNet.me : 0;
    for (id = 0; id < MAX_PLAYERS; id++) {
        Net* net = GetNet(id);
        u32 one[INFO_WORDS];

        if ((net->link == LINK_CONNECTED) && (sNet.running == 1)) {
            Net_Info(net, one);
            info[INFO_LINK] = LINK_CONNECTED;
            info[INFO_MASK] |= 1u << id;
            if (one[INFO_PING] >= info[INFO_PING]) {
                info[INFO_PING] = one[INFO_PING];
                info[INFO_DELAY] = one[INFO_DELAY];
                info[INFO_LOST] = one[INFO_LOST];
                info[INFO_LATE] = one[INFO_LATE];
            }
        }
    }
}
#endif
