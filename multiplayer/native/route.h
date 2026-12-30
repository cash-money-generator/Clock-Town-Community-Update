// Ways to find each other without opening a port. Part of net.c.
//
// A code is the address that a player has on the internet: 12 letters and digits. To get to know it, a public server is
// asked what address our messages come from (STUN). A router lets messages in from wherever it has just sent some to, so
// when two players know each other's code, both send, and then both get through.

#define LETTERS "0123456789ABCDEFGHJKMNPQRSTVWXYZ" // Without I, L, O and U
#define ASK_AGAIN_MS 5000.0 // Routers forget about us when nothing goes out for half a minute. This also shows when our address changes.
#define GIVE_UP_MS 8000.0
#define FRIEND_MS 600000.0

static u32 Mix(u32 value) {
    value ^= value >> 16;
    value *= 0x7FEB352Du;
    value ^= value >> 15;
    value *= 0x846CA68Bu;
    return value ^ (value >> 16);
}

// The same for everyone who has this code, to recognize who it's meant for
static u32 GetPlaceId(u32 ip, u16 port) { return Mix(ip ^ Mix(port + 0x10000u)) | 1; }

static u64 Scramble(u64 value, u32 check) {
    u64 mask = ((u64)Mix(check + 77) << 32) | Mix(check + 1234567);

    return value ^ (mask & 0x3FFFFFFFFFFFFull);
}

static u32 GetCheck(u64 value) { return Mix((u32)value ^ Mix((u32)(value >> 32) + 5)) & 0x3FF; }

static void WriteCode(const Place* place, u32* letters) {
    u64 value = ((u64)place->kind << 48) | ((u64)place->ip << 16) | place->port;
    u32 check = GetCheck(value);
    s32 i;

    value = (Scramble(value, check) << 10) | check;
    for (i = CODE_LETTERS - 1; i >= 0; i--) {
        letters[i] = (u32)value & 31;
        value >>= 5;
    }
}

static s32 ReadCode(const u32* letters, Place* place) {
    u64 value = 0;
    u32 check;
    s32 i;

    for (i = 0; i < CODE_LETTERS; i++) {
        value = (value << 5) | (letters[i] & 31);
    }
    check = (u32)value & 0x3FF;
    value = Scramble(value >> 10, check);
    place->kind = (u32)(value >> 48) & 3;
    place->ip = (u32)(value >> 16);
    place->port = (u16)value;
    return (GetCheck(value) == check) && (place->port != 0) && ((place->ip & 0xFF) != 0) && (place->kind <= CODE_SWAP);
}

static s32 GetLetter(char c) {
    static const char sLetters[] = LETTERS;
    s32 i;

    if ((c >= 'a') && (c <= 'z')) { c -= 'a' - 'A'; }
    if (c == 'O') { c = '0'; }
    if ((c == 'I') || (c == 'L')) { c = '1'; }
    for (i = 0; i < 32; i++) {
        if (sLetters[i] == c) {
            return i;
        }
    }
    return -1;
}

// Finds the code in a text, which can have more around it.
static s32 FindCode(const char* text, s32 size, u32* letters) {
    s32 from;

    for (from = 0; from < size; from++) {
        s32 count = 0;
        s32 i;
        Place place;

        if ((GetLetter(text[from]) < 0) || ((from > 0) && (GetLetter(text[from - 1]) >= 0))) {
            continue; // Only from the start of a word
        }
        for (i = from; (i < size) && (count < CODE_LETTERS); i++) {
            s32 letter = GetLetter(text[i]);

            if (letter >= 0) {
                letters[count++] = letter;
            } else if ((text[i] != '-') || (i == from) || (text[i - 1] == '-')) {
                break;
            }
        }
        if ((count == CODE_LETTERS) && ((i == size) || (GetLetter(text[i]) < 0)) && ReadCode(letters, &place)) {
            return 1;
        }
    }
    return 0;
}

// ---- Looking up names ----
// Can take a while, so it has its own thread. That one only touches its job, because the game may have moved on by then.

static NameJob sJobs[8];

static u32 THREAD Names_Thread(void* arg) {
    NameJob* job = arg;
    char name[256];
    const char* at = job->names;

    job->homeCount = FindHomes(job->homes, HOMES);
    // One behind the other, like name:port name:port
    while ((*at != 0) && (job->serverCount < SERVERS)) {
        s32 size = 0;
        u32 port = 0;
        u32 ip;

        while ((*at == ' ') || (*at == ',')) { at++; }
        while ((*at != 0) && (*at != ' ') && (*at != ',') && (*at != ':')) {
            if (size < 255) { name[size++] = *at; }
            at++;
        }
        name[size] = 0;
        if (*at == ':') {
            at++;
            while ((*at >= '0') && (*at <= '9')) { port = (port * 10) + (*at++ - '0'); }
        }
        while ((*at != 0) && (*at != ' ') && (*at != ',')) { at++; }
        ip = (size > 0) ? LookUp(name) : 0;
        if (ip != 0) {
            Address* server = &job->servers[job->serverCount];

            server->family = 2;
            server->ip = ip;
            server->port = Swap16((u16)((port != 0) ? port : 3478));
            __sync_synchronize();
            job->serverCount++;
        }
    }
    __sync_synchronize();
    job->state = 2;
    return 0;
}

static NameJob* StartLookingUp(const char* names) {
    s32 i;
    s32 size;

    for (i = 0; i < 8; i++) {
        NameJob* job = &sJobs[i];

        if (job->state == 1) {
            continue;
        }
        memset(job, 0, sizeof(NameJob));
        for (size = 0; (names[size] != 0) && (size < (NAMES_MAX - 1)); size++) {
            job->names[size] = names[size];
        }
        job->state = 1;
        if (CreateThread(0, 0, Names_Thread, job, 0, 0) == 0) {
            job->state = 2;
        }
        return job;
    }
    return 0;
}

// ---- Our own address ----

static void Ask(Hub* hub, s32 server) {
    u32 message[5] = { 0x00000100, 0x42A41221, 0, 0, 0 };

    message[2] = hub->askToken;
    message[3] = ~hub->askToken;
    message[4] = server;
    sendto(hub->socket, message, sizeof(message), 0, &hub->names->servers[server], sizeof(Address));
}

static void NoticePlace(Hub* hub, u32 server, u32 ip, u16 port) {
    u32 id;
    s32 i;

    hub->seenIp[server] = ip;
    hub->seenPort[server] = port;
    if (hub->place.ip == 0) {
        hub->askServer = server; // From now on, this one tells whether it changes.
    } else if (server != hub->askServer) {
        return;
    }
    hub->place.ip = ip;
    hub->place.port = (hub->place.kind == CODE_PORT) ? hub->port : port;
    id = GetPlaceId(hub->place.ip, hub->place.port);
    for (i = 0; i < IDS; i++) {
        if (hub->ids[i] == id) {
            return;
        }
    }
    hub->ids[hub->idAt++ % IDS] = id;
}

// Whether this was an answer to what we asked
static s32 ReceivePlace(Hub* hub, const void* data, s32 size, const Address* from) {
    const u8* bytes = data;
    const u32* words = data;
    s32 at = 20;

    if ((size < 20) || (words[1] != 0x42A41221)) {
        return 0;
    }
    if ((bytes[0] != 1) || (bytes[1] != 1) || (hub->names == 0) || (words[2] != hub->askToken) ||
        (words[3] != ~hub->askToken) || (words[4] >= (u32)hub->names->serverCount) ||
        (from->ip != hub->names->servers[words[4]].ip)) {
        return 1;
    }
    while ((at + 12) <= size) {
        s32 type = (bytes[at] << 8) | bytes[at + 1];
        s32 length = (bytes[at + 2] << 8) | bytes[at + 3];

        if ((type == 0x20) && (length >= 8) && (bytes[at + 5] == 1)) {
            u32 ip = 0;
            s32 i;

            for (i = 0; i < 4; i++) {
                ip |= (u32)(bytes[at + 8 + i] ^ bytes[4 + i]) << (i * 8);
            }
            NoticePlace(hub, words[4], ip, (u16)(((bytes[at + 6] << 8) | bytes[at + 7]) ^ 0x2112));
            return 1;
        }
        at += 4 + ((length + 3) & ~3);
    }
    return 1;
}

static void UpdatePlace(Hub* hub, double now) {
    s32 i;

    if (!hub->wantsCode || (hub->names == 0)) {
        return;
    }
    if (hub->place.ip != 0) {
        if ((now - hub->lastAsk) > ASK_AGAIN_MS) {
            hub->lastAsk = now;
            Ask(hub, hub->askServer);
        }
        // The second one shows whether the router gives us another port for everyone we talk to.
        if (((now - hub->startedAt) > GIVE_UP_MS) || (hub->names->serverCount < 2)) {
            return;
        }
    }
    if ((now - hub->lastAskAll) < 500.0) {
        return;
    }
    hub->lastAskAll = now;
    for (i = 0; i < hub->names->serverCount; i++) {
        if (hub->seenIp[i] == 0) {
            Ask(hub, i);
        }
    }
}

static s32 IsStrict(Hub* hub) {
    s32 i;

    for (i = 0; i < SERVERS; i++) {
        if ((hub->seenIp[i] != 0) && (hub->seenPort[i] != hub->seenPort[hub->askServer])) {
            return 1;
        }
    }
    return 0;
}

static s32 IsRelayed(const Address* address);
static s32 GetRelayState(Relay* relay);
static void GetRelayLetters(Relay* relay, u32* letters);

static void Net_GetCode(Hub* hub, u32* info) {
    s32 i;

    memset(info, 0, CI_WORDS * sizeof(u32));
    if (hub->running != 1) {
        return;
    }
    LockHub(hub);
    for (i = 0; i < MAX_PLAYERS; i++) {
        if ((hub->nets[i].link == LINK_CONNECTED) && (info[CI_VIA] != VIA_SERVER)) {
            info[CI_VIA] = IsRelayed(&hub->nets[i].peer) ? VIA_SERVER : VIA_DIRECT;
        }
    }
    if (hub->isAuto) {
        info[CI_KIND] = CODE_SHORT;
        info[CI_STATE] = (hub->relay != 0) ? GetRelayState(hub->relay) : CS_FAILED;
        if ((info[CI_STATE] == CS_READY) && (hub->role == ROLE_HOST)) {
            GetRelayLetters(hub->relay, &info[CI_LETTERS]);
        }
        UnlockHub(hub);
        return;
    }
    if (!hub->wantsCode) {
        UnlockHub(hub);
        return;
    }
    info[CI_KIND] = hub->place.kind;
    if (hub->place.ip != 0) {
        info[CI_STATE] = ((hub->place.kind == CODE_SWAP) && IsStrict(hub)) ? CS_STRICT : CS_READY;
        WriteCode(&hub->place, &info[CI_LETTERS]);
    } else {
        info[CI_STATE] = ((Now() - hub->startedAt) > GIVE_UP_MS) ? CS_FAILED : CS_LOOKING;
    }
    for (i = 0; i < FRIENDS; i++) {
        info[CI_FRIENDS] += hub->friends[i].until > Now();
    }
    UnlockHub(hub);
}

// ---- Getting through ----

static void AddRoute(Hub* hub, u32 ip, u16 port, s32 isHome) {
    s32 i;

    for (i = 0; i < hub->routeCount; i++) {
        if ((hub->routes[i].to.ip == ip) && (hub->routes[i].to.port == Swap16(port))) {
            return;
        }
    }
    if (hub->routeCount < ROUTES) {
        Route* route = &hub->routes[hub->routeCount++];

        route->to.family = 2;
        route->to.ip = ip;
        route->to.port = Swap16(port);
        route->isHome = isHome;
    }
}

// In the same house the address on the internet often doesn't work, so everyone there is asked. The host only answers
// when it's about its own code.
static void AddHomeRoutes(Hub* hub) {
    s32 i;
    s32 k;

    hub->hasHomes = 1;
    for (k = 0; k < 2; k++) {
        u16 port = (k == 0) ? hub->port : hub->target.port;

        if (port == 0) {
            break;
        }
        AddRoute(hub, 0x0100007F, port, 1);
        AddRoute(hub, 0xFFFFFFFF, port, 1);
        for (i = 0; i < hub->names->homeCount; i++) {
            AddRoute(hub, hub->names->homes[i] | 0xFF000000, port, 1);
        }
    }
}

static void Hub_SayHello(Hub* hub, double now) {
    s32 isHomeToo = (now - hub->lastHomeHello) > 1000.0;
    Header hello;
    s32 i;

    if (((hub->target.ip != 0) || hub->isAuto) && !hub->hasHomes && (hub->names != 0) && (hub->names->state == 2)) {
        AddHomeRoutes(hub);
    }
    FillHeader(&hub->nets[0], &hello, MSG_HELLO);
    hello.token = hub->token;
    hello.ack = hub->isAuto ? hub->roomId : (hub->target.ip != 0) ? GetPlaceId(hub->target.ip, hub->target.port) : 0;
    if (isHomeToo) {
        hub->lastHomeHello = now;
    }
    for (i = 0; i < hub->routeCount; i++) {
        if (!hub->routes[i].isHome || isHomeToo) {
            SendTo(hub, &hello, sizeof(Header), &hub->routes[i].to);
        }
    }
}

static s32 IsForUs(Hub* hub, u32 id) {
    s32 i;

    if (hub->isAuto && (hub->role == ROLE_HOST)) {
        return (id == 0) || (id == hub->roomId); // 0 is someone who has our address.
    }
    if ((id == 0) || (hub->ids[0] == 0)) {
        return 1;
    }
    for (i = 0; i < IDS; i++) {
        if (hub->ids[i] == id) {
            return 1;
        }
    }
    return 0;
}

static void AddFriend(Hub* hub, const Place* place) {
    Friend* friend = &hub->friends[0];
    s32 i;

    for (i = 0; i < FRIENDS; i++) {
        if ((hub->friends[i].to.ip == place->ip) && (hub->friends[i].to.port == Swap16(place->port))) {
            friend = &hub->friends[i];
            break;
        }
        if (hub->friends[i].until < friend->until) {
            friend = &hub->friends[i];
        }
    }
    friend->to.family = 2;
    friend->to.ip = place->ip;
    friend->to.port = Swap16(place->port);
    friend->id = GetPlaceId(place->ip, place->port);
    friend->until = Now() + FRIEND_MS;
}

static s32 Net_AddFriend(Hub* hub, const Place* place) {
    if ((hub->running != 1) || (hub->role != ROLE_HOST)) {
        return 0;
    }
    LockHub(hub);
    AddFriend(hub, place);
    UnlockHub(hub);
    return 1;
}

// Opens our router for the ones whose code we have.
static void KnockAtFriends(Hub* hub, double now) {
    s32 i;
    u32 id;

    for (i = 0; i < FRIENDS; i++) {
        Friend* friend = &hub->friends[i];
        Header knock;

        if ((friend->until < now) || ((now - friend->last) < 250.0)) {
            continue;
        }
        friend->last = now;
        for (id = 1; id < MAX_PLAYERS; id++) {
            Net* net = &hub->nets[id];

            if ((net->link == LINK_CONNECTED) && (net->peer.ip == friend->to.ip) && (net->peer.port == friend->to.port)) {
                friend->until = now + FRIEND_MS; // Can come back later in the same way
                break;
            }
        }
        if (id == MAX_PLAYERS) {
            FillHeader(&hub->nets[0], &knock, MSG_KNOCK);
            knock.ack = friend->id;
            SendTo(hub, &knock, sizeof(Header), &friend->to);
        }
    }
}
