#include "gun_executions.h"
#include "link.h"
#include "blood_textures.h"
#include "zora_show.h"
#include "guns.h"
#include "recompconfig.h"

#define MAX_QUEUE 6144 // words
#define MAX_LATER 64 // Everyone who lies in a big area
#define LATER_TICKS 60
#define MAX_SHOW 864
#define SPLATS_PER_EVENT 11
#define MAX_SPLATS 44
#define SPLAT_WORDS 5
#define UNSEEN_TICKS 60

enum { FLAG_CONNECTED = 1, FLAG_HERE = 2, FLAG_JOINED = 4, FLAG_US = 8, FLAG_SHARES = 16, FLAG_PVP = 32 };

// The further, the worse
typedef enum { PHASE_NORMAL, PHASE_PANIC, PHASE_FIGHT, PHASE_DOWNED, PHASE_DEAD, PHASE_GONE } Phase;
enum { PERSON_BURNS = 1, PERSON_BURN_KILLS = 2, PERSON_HEADLESS = 4, PERSON_HOLE = 8, PERSON_BLEW_UP = 16 };
enum {
    PERSON_KEY,
    PERSON_INFO,  // phase, kind of death, flags, what comes off
    PERSON_CUT,   // and the head's way
    PERSON_DAMAGE,
    PERSON_SHORT,
    PERSON_X = PERSON_SHORT, PERSON_Y, PERSON_Z,
    PERSON_ROT_XY,
    PERSON_ROT_Z_YAW,
    PERSON_BASE,  // and the hole's yaw
    PERSON_SPEED, PERSON_VX, PERSON_VY, PERSON_VZ,
    PERSON_KNEEL,
    PERSON_HEIGHT,
    PERSON_SEED,
    PERSON_WORDS
};

typedef struct {
    s16 ticks;
    u32 words[PERSON_WORDS];
    s32 size;
} Later;

static u32 sQueue[MAX_QUEUE];
static s32 sHead;
static s32 sTail;
static u32 sFlags[LINK_PEERS];
static u32 sSessions[LINK_PEERS];
static u8 sIsSame[LINK_PEERS]; // They have the same version of this mod.
static s32 sQuiet;
static u8 sIsReplaying;
static u8 sIsMuted;
static Player* sFriends[LINK_PEERS];
static s32 sTarget; // For whom, plus 1. 0 is everyone.
static u8 sHasJoined;
static u8 sIsSharing;
static s32 sUs; // Our own number
static s32 sAge[LINK_PEERS]; // Updates since they connected
s32 gLinkPeer;
static PlayState* sPlay;
static u32 sSplats[MAX_SPLATS][SPLAT_WORDS];
static s32 sSplatCount;
static Later sLater[MAX_LATER];
static u32 sShow[MAX_SHOW];
static s32 sShowSize;
static u32 sSavedSeed;
static s32 sHereTicks[LINK_PEERS];

// ---- Settings ----

typedef struct {
    const char* name;
    u8 isNumber;
} Shared;

// Only what changes the world. The keys and the look of the menus stay everybody's own.
static const Shared sShared[] = {
    { "npc_health", true },       { "on_defeat", false },     { "freeze_frames", false }, { "freeze_length", true },
    { "respawn", false },         { "blood", false },         { "blood_amount", false },  { "destruction", false },
    { "terrain", false },         { "bodies", false },        { "dismemberment", false }, { "executions", false },
    { "vest", false },            { "vehicles", false },      { "run_away", false },      { "guards_fight", false },
    { "townsfolk", false },       { "townsfolk_count", false }, { "wanted_level", false },
    { "wanted_set", false },
};
#define SHARED_COUNT ((s32)ARRAY_COUNT(sShared))
static u32 sTheirSettings[ARRAY_COUNT(sShared)];
static u8 sHasSettings;
static u8 sIsPvp;    // The setting of our own two player mod
static u8 sIsHostPvp; // And of the host, for whoever has joined

// Switched on or off in the debug menu, by anyone. It lasts until the setting changes or everybody has left.
static s8 sPvpSwitch = -1;
static u8 sSwitchedPvp;

s32 Link_IsPvp(void) {
    s32 setting = sHasJoined ? sIsHostPvp : sIsPvp;

    if (setting != sSwitchedPvp) {
        sSwitchedPvp = setting;
        sPvpSwitch = -1;
    }
    return (sPvpSwitch >= 0) ? sPvpSwitch : setting;
}

static void SetPvpSwitch(s32 isOn) {
    Link_IsPvp();
    sPvpSwitch = isOn != 0;
}

void Link_SwitchPvp(s32 isOn) {
    u32 word = isOn;

    SetPvpSwitch(isOn);
    Link_Send(LINK_SWITCH_PVP, &word, 1);
}

// Whether anyone else is connected, wherever they are
s32 Link_IsTogether(void) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (sIsSame[i] && (sFlags[i] & FLAG_CONNECTED)) {
            return true;
        }
    }
    return false;
}

static void SendRules(s32 peer) {
    static u8 sSent;
    u32 rules = sIsPvp;

    if (peer >= 0) {
        Link_SendTo(peer, LINK_RULES, &rules, 1);
    } else if (sSent != sIsPvp) {
        sSent = sIsPvp;
        Link_Send(LINK_RULES, &rules, 1);
    }
}

static s32 IsSameText(const char* a, const char* b) {
    while ((*a != 0) && (*a == *b)) {
        a++;
        b++;
    }
    return *a == *b;
}

static s32 FindShared(const char* name) {
    s32 i;

    if (!sHasSettings) {
        return -1;
    }
    for (i = 0; i < SHARED_COUNT; i++) {
        if (IsSameText(sShared[i].name, name)) {
            return i;
        }
    }
    return -1;
}

u32 Setting_Get_u32(const char* name) {
    s32 i = FindShared(name);

    return (i >= 0) ? sTheirSettings[i] : recomp_get_config_u32(name);
}

double Setting_Get_double(const char* name) {
    s32 i = FindShared(name);

    return (i >= 0) ? Link_Float(sTheirSettings[i]) : recomp_get_config_double(name);
}

static void SendSettings(s32 peer) {
    static u32 sSent[ARRAY_COUNT(sShared)];
    static u32 words[ARRAY_COUNT(sShared)];
    s32 hasChanged = false;
    s32 i;

    for (i = 0; i < SHARED_COUNT; i++) {
        words[i] = sShared[i].isNumber ? Link_Word((f32)recomp_get_config_double(sShared[i].name))
                                       : recomp_get_config_u32(sShared[i].name);
        hasChanged |= words[i] != sSent[i];
        sSent[i] = words[i];
    }
    if (peer >= 0) {
        Link_SendTo(peer, LINK_SETTINGS, words, SHARED_COUNT);
    } else if (hasChanged) {
        Link_Send(LINK_SETTINGS, words, SHARED_COUNT);
    }
}

// ---- Words ----

u32 Link_Word(f32 value) {
    union { f32 f; u32 w; } both;

    both.f = value;
    return both.w;
}

f32 Link_Float(u32 word) {
    union { f32 f; u32 w; } both;

    both.w = ((word & 0x7F800000) == 0x7F800000) ? 0 : word; // Never something that isn't a number
    return both.f;
}

// ---- Sending ----

static s32 IsHere(s32 peer) {
    return ((sFlags[peer] & (FLAG_CONNECTED | FLAG_HERE)) == (FLAG_CONNECTED | FLAG_HERE)) && sIsSame[peer] &&
           (sFriends[peer] != NULL);
}

s32 Link_IsOn(void) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i)) {
            return true;
        }
    }
    return false;
}

s32 Link_IsReplaying(void) {
    return sIsReplaying;
}

s32 Link_CanSend(void) {
    return Link_IsOn() && !sIsReplaying && (sQuiet <= 0);
}

void Link_SetQuiet(s32 change) {
    sQuiet += change;
}

// Our own number
s32 Link_GetUs(void) {
    return sUs;
}

Player* Link_GetFriend(s32 peer) {
    return IsHere(peer) ? sFriends[peer] : NULL;
}

s32 Link_IsFriend(Actor* actor) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i) && (actor == &sFriends[i]->actor)) {
            return true;
        }
    }
    return false;
}

Actor* Link_GetNearest(PlayState* play, Vec3f* pos) {
    Actor* nearest = &GET_PLAYER(play)->actor;
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i) &&
            (Math_Vec3f_DistXYZ(pos, &sFriends[i]->actor.world.pos) < Math_Vec3f_DistXYZ(pos, &nearest->world.pos))) {
            nearest = &sFriends[i]->actor;
        }
    }
    return nearest;
}

void Link_Send(LinkEvent event, u32* words, s32 size) {
    s32 used = (sHead - sTail + MAX_QUEUE) % MAX_QUEUE;
    s32 i;

    if ((size > LINK_EVENT) || ((used + size + 2) >= MAX_QUEUE)) {
        return;
    }
    sQueue[sHead] = ((u32)event << 24) | (((sPlay != NULL) ? (u32)(sPlay->sceneId & 0xFF) : 0xFF) << 16) |
                    ((u32)sTarget << 8) | size;
    sHead = (sHead + 1) % MAX_QUEUE;
    for (i = 0; i < size; i++) {
        sQueue[sHead] = words[i];
        sHead = (sHead + 1) % MAX_QUEUE;
    }
}

void Link_SendTo(s32 peer, LinkEvent event, u32* words, s32 size) {
    s32 saved = sTarget;

    sTarget = peer + 1;
    Link_Send(event, words, size);
    sTarget = saved;
}

// The two player mod takes them away, one at a time. It looks at whom they're for.
RECOMP_EXPORT s32 AttackNpcs_LinkTake(u32* words) {
    s32 size;
    s32 i;

    if (sHead == sTail) {
        return 0;
    }
    size = (sQueue[sTail] & 0xFF) + 1;
    for (i = 0; i < size; i++) {
        words[i] = sQueue[sTail];
        sTail = (sTail + 1) % MAX_QUEUE;
    }
    return size;
}

void Link_HurtFriend(Actor* friend, s32 damage, s32 push, s16 yaw) {
    u32 words[2];
    s32 i;

    words[0] = damage;
    words[1] = LINK_PACK(push, yaw);
    for (i = 0; i < LINK_PEERS; i++) {
        if ((sFriends[i] != NULL) && (friend == &sFriends[i]->actor)) {
            Link_SendTo(i, LINK_HURT, words, 2);
        }
    }
}

// ---- What stays in an area ----

#define TELL_WORDS 150  // per tick and player, so that what happens right now still gets through at once
#define TELL_QUEUE 1500 // Not while there is more than this waiting
#define PART_WORDS 56
#define PART_FIRST 0x80
#define PART_LAST 0x40

u8 gLinkTell;
static s32 sTellRoom;
static u32 sParts[LINK_PEERS][MEM_WORDS + (MEM_WORDS / 32) + 4];
static s32 sPartsSize[LINK_PEERS];

u8 Link_GetKnown(void) {
    u8 known = 0;
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i)) {
            if (i < sUs) {
                return 0xFF; // Of those who are here, the first one tells the rest.
            }
            known |= 1 << i;
        } else if (!(sFlags[i] & FLAG_CONNECTED)) {
            known |= 1 << i; // The host starts over for whoever joins.
        }
    }
    return known;
}

s32 Link_CanTell(u8 known) {
    return !(known & gLinkTell) && (sTellRoom > 0);
}

s32 Link_IsAlong(s32 scene) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if ((gLinkTell == (1 << i)) && IsHere(i) && (sPlay != NULL) && (sPlay->sceneId == scene)) {
            return true;
        }
    }
    return false;
}

// Most of it is empty, so only what isn't is sent: a word with a bit for each of the next 32, and then those.
void Link_Tell(MemoryKind kind, u32 time, void* data, s32 bytes) {
    static u32 sPacked[MEM_WORDS + (MEM_WORDS / 32) + 4];
    u32 words[2 + PART_WORDS];
    u32* from = data;
    s32 count = (bytes + 3) / 4;
    s32 size = 1;
    s32 at;
    s32 i;

    if (count > MEM_WORDS) {
        return;
    }
    sPacked[0] = count;
    for (at = 0; at < count; at += 32) {
        u32* mask = &sPacked[size++];

        *mask = 0;
        for (i = 0; (i < 32) && ((at + i) < count); i++) {
            if (from[at + i] != 0) {
                *mask |= 1u << i;
                sPacked[size++] = from[at + i];
            }
        }
    }
    for (at = 0; at < size; at += PART_WORDS) {
        s32 part = MIN(size - at, PART_WORDS);

        words[0] = ((u32)kind << 8) | ((at == 0) ? PART_FIRST : 0) | (((at + part) == size) ? PART_LAST : 0);
        words[1] = time;
        for (i = 0; i < part; i++) {
            words[2 + i] = sPacked[at + i];
        }
        Link_Send(LINK_MEMORY, words, 2 + part);
        sTellRoom -= part + 2;
    }
}

static void TellAll(void) {
    static s32 sFirst;
    s32 i;
    s32 k;

    if ((gSaveContext.gameMode != GAMEMODE_NORMAL) || (((sHead - sTail + MAX_QUEUE) % MAX_QUEUE) > TELL_QUEUE)) {
        return;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (!(sFlags[i] & FLAG_CONNECTED) || !(sFlags[i] & FLAG_SHARES) || !sIsSame[i]) {
            continue;
        }
        sTarget = i + 1;
        gLinkTell = 1 << i;
        sTellRoom = TELL_WORDS;
        // Each of them gets to be the first one.
        for (k = 0; k < 6; k++) {
            switch ((sFirst + k) % 6) {
                case 0:
                    Respawn_Tell();
                    break;
                case 1:
                    Splatter_Tell();
                    break;
                case 2:
                    Gore_Tell();
                    break;
                case 3:
                    Destruction_Tell();
                    break;
                case 4:
                    Carve_Tell();
                    break;
                default:
                    TreeFire_Tell();
                    break;
            }
        }
    }
    sFirst = (sFirst + 1) % 6;
    sTarget = 0;
    gLinkTell = 0;
}

static void MarkAll(u8 set, u8 clear) {
    Respawn_MarkKnown(set, clear);
    Splatter_MarkKnown(set, clear);
    Gore_MarkKnown(set, clear);
    Destruction_MarkKnown(set, clear);
    Carve_MarkKnown(set, clear);
    TreeFire_MarkKnown(set, clear);
}

// Someone has connected. They get to hear about everything in the game of the host, and leave what they did on their own.
static void StartTelling(PlayState* play, s32 peer) {
    sPartsSize[peer] = 0;
    if (!sHasJoined) {
        MarkAll(0, 1 << peer);
    } else if (peer == 0) {
        if (sIsSharing) {
            Respawn_ForgetElsewhere(play->sceneId);
            Splatter_ForgetAll();
            Destruction_StartOver();
            TreeFire_ForgetAll();
        }
        CorpseLink_Join(play);
        MarkAll(0xFF, 0);
    }
}

static void Learn(PlayState* play, u32* words, s32 size, s32 peer) {
    static u32 sMemory[MEM_WORDS];
    MemoryKind kind = words[0] >> 8;
    u32* packed = sParts[peer];
    s32 count;
    s32 read = 1;
    s32 at;
    s32 i;

    if ((size < 3) || !sIsSharing) {
        return;
    }
    if (words[0] & PART_FIRST) {
        sPartsSize[peer] = 0;
    }
    if ((sPartsSize[peer] + size - 2) > (s32)ARRAY_COUNT(sParts[0])) {
        return;
    }
    for (i = 2; i < size; i++) {
        packed[sPartsSize[peer]++] = words[i];
    }
    if (!(words[0] & PART_LAST)) {
        return;
    }
    size = sPartsSize[peer];
    sPartsSize[peer] = 0;
    // Still on its way when the three days started over. Someone who has just joined may not have the right time yet.
    if ((words[1] > (Respawn_GetTime() + 0x2000)) && (!sHasJoined || (sAge[peer] > 200))) {
        return;
    }
    count = packed[0];
    if ((count <= 0) || (count > MEM_WORDS)) {
        return;
    }
    for (at = 0; at < count; at += 32) {
        u32 mask = (read < size) ? packed[read++] : 0;

        for (i = 0; (i < 32) && ((at + i) < count); i++) {
            sMemory[at + i] = ((mask & (1u << i)) && (read < size)) ? packed[read++] : 0;
        }
    }
    count *= 4;
    switch (kind) {
        case MEM_DEAD:
        case MEM_BODY:
            Respawn_Learn(play, kind, sMemory, count);
            break;
        case MEM_SPLATS:
        case MEM_POOL:
            Splatter_Learn(kind, sMemory, count);
            break;
        case MEM_GORE:
            Gore_Learn(sMemory, count);
            break;
        case MEM_BLAST:
            Carve_Learn(play, sMemory, count);
            break;
        case MEM_BURNT:
            TreeFire_Learn(sMemory, count);
            break;
        default:
            Destruction_Learn(play, kind, sMemory, count);
            break;
    }
}

// ---- Blood and flesh ----

static s16 ToFixed(f32 value, f32 scale) {
    return (s16)CLAMP(value * scale, -32000.0f, 32000.0f);
}

static u32 sSplatSeed;
static s32 sIsShowingSplat; // One of the others made it.

u32 Link_GetSplatSeed(void) {
    return sSplatSeed;
}

s32 Link_Splat(SplatKind kind, Vec3f* pos, Vec3f* dir, s16 yaw, s32 count, f32 speed, f32 up, f32 size) {
    u32* words;
    u32 seed;

    if (sIsMuted) {
        return true;
    }
    seed = ((Rand_Next() >> 8) & 0xFFFF) | 1; // Always, so that everyone uses up as many
    if (!sIsShowingSplat) {
        sSplatSeed = seed;
    }
    if (!Link_CanSend() || (sSplatCount >= MAX_SPLATS)) {
        return false;
    }
    words = sSplats[sSplatCount++];
    words[0] = ((u32)kind << 24) | ((u32)CLAMP(count, 0, 255) << 16) | (u16)(s16)pos->x;
    words[1] = LINK_PACK((s16)pos->y, (s16)pos->z);
    if (dir != NULL) {
        words[2] = LINK_PACK(ToFixed(dir->x, 16000.0f), ToFixed(dir->y, 16000.0f));
        words[3] = LINK_PACK(ToFixed(dir->z, 16000.0f), ToFixed(size, 64.0f));
    } else {
        words[2] = LINK_PACK(yaw, sSplatSeed);
        words[3] = LINK_PACK(0, ToFixed(size, 64.0f));
    }
    words[4] = LINK_PACK(ToFixed(speed, 256.0f), (dir != NULL) ? (s32)sSplatSeed : ToFixed(up, 256.0f));
    return false;
}

static void SendSplats(void) {
    s32 i;

    for (i = 0; i < sSplatCount; i += SPLATS_PER_EVENT) {
        Link_Send(LINK_SPLATS, sSplats[i], MIN(sSplatCount - i, SPLATS_PER_EVENT) * SPLAT_WORDS);
    }
    sSplatCount = 0;
}

static void ShowSplats(PlayState* play, u32* words, s32 size) {
    for (; size >= SPLAT_WORDS; size -= SPLAT_WORDS, words += SPLAT_WORDS) {
        s32 count = (words[0] >> 16) & 0xFF;
        f32 much = LINK_LOW(words[3]) / 64.0f;
        f32 speed = LINK_HIGH(words[4]) / 256.0f;
        f32 up = LINK_LOW(words[4]) / 256.0f;
        s16 yaw = LINK_HIGH(words[2]);
        Vec3f pos;
        Vec3f dir;

        pos.x = LINK_LOW(words[0]);
        pos.y = LINK_HIGH(words[1]);
        pos.z = LINK_LOW(words[1]);
        sSplatSeed = (((words[0] >> 24) == SPLAT_EXIT) ? words[4] : words[2]) & 0xFFFF;
        sIsShowingSplat = sSplatSeed != 0; // Older versions don't send it.
        switch (words[0] >> 24) {
            case SPLAT_SPRAY:
                Splatter_Spray(&pos, count, speed, up, much);
                break;
            case SPLAT_JET:
                Splatter_Jet(&pos, yaw, count, speed, up, much);
                break;
            case SPLAT_CHUNKS:
                Splatter_Chunks(&pos, count, speed);
                break;
            case SPLAT_WOOD:
                Splatter_WoodChunks(&pos, count, speed);
                break;
            case SPLAT_EXIT:
                dir.x = LINK_HIGH(words[2]) / 16000.0f;
                dir.y = LINK_LOW(words[2]) / 16000.0f;
                dir.z = LINK_HIGH(words[3]) / 16000.0f;
                Splatter_Exit(play, &pos, &dir, much, count);
                break;
            case SPLAT_POOL:
                Splatter_Pool(play, &pos, much);
                break;
            case SPLAT_FINE:
                Splatter_Fine(&pos, count, speed, up);
                break;
            case SPLAT_DROPLETS:
                Blood_SpawnDroplets(play, &pos, count, speed, up);
                break;
            default:
                break;
        }
        sIsShowingSplat = false;
    }
}

// ---- People ----

// The same in both games: what it is, and where it stood at first. The two player mod does it in the same way.
u32 Link_GetKey(Actor* actor) {
    u32 key = (u16)actor->id;

    if ((actor->id == ACTOR_EN_CNE_01) && ((actor->params & ~0xFF) == 0x7E00)) {
        return key ^ ((u32)(u16)actor->params << 16);
    }
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.x;
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.y;
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.z;
    key ^= key >> 15;
    return key;
}

Actor* Link_FindActor(PlayState* play, u32 key) {
    Actor* actor;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if ((actor->update != NULL) && (actor->init == NULL) && (Link_GetKey(actor) == key)) {
                return actor;
            }
        }
    }
    return NULL;
}

static Phase GetPhase(Actor* actor, NpcData* data) {
    if (data->bomberDraw != NULL) {
        return PHASE_DEAD;
    }
    if (data->defeated && (actor->draw == NULL)) {
        return PHASE_GONE;
    }
    switch (data->state) {
        case NPC_STATE_PANIC:
            return PHASE_PANIC;
        case NPC_STATE_FIGHT:
            return PHASE_FIGHT;
        case NPC_STATE_DOWNED:
            return PHASE_DOWNED;
        case NPC_STATE_EXECUTED:
            // Whoever only eats something isn't hurt. The other game would let them bleed to death.
            return Sprout_IsChewing(actor) ? PHASE_NORMAL : PHASE_DOWNED;
        case NPC_STATE_DYING:
            return PHASE_DEAD;
        default:
            return PHASE_NORMAL;
    }
}

static void SendPerson(Actor* actor, NpcData* data, Phase phase) {
    u32 words[PERSON_WORDS];
    u32 flags = 0;

    if (data->burnTimer > 0) {
        flags |= PERSON_BURNS | (data->burnIsFatal ? PERSON_BURN_KILLS : 0);
    }
    if (data->bomberDraw != NULL) {
        flags |= PERSON_HEADLESS;
    }
    if (data->holeState != 0) {
        flags |= PERSON_HOLE;
    }
    words[PERSON_KEY] = Link_GetKey(actor);
    words[PERSON_INFO] = ((u32)phase << 24) | ((u32)data->deathType << 16) | (flags << 8) | data->severRequest;
    words[PERSON_CUT] = LINK_PACK(data->cutYaw, data->headYaw);
    words[PERSON_DAMAGE] = data->damageTaken;
    if ((phase < PHASE_DOWNED) && (data->severRequest == SEVER_NONE)) {
        Link_Send(LINK_PERSON, words, PERSON_SHORT);
        return;
    }
    if (data->linkSeed == 0) {
        data->linkSeed = Rand_Next() | 1;
    }
    words[PERSON_X] = Link_Word(actor->world.pos.x);
    words[PERSON_Y] = Link_Word(actor->world.pos.y);
    words[PERSON_Z] = Link_Word(actor->world.pos.z);
    words[PERSON_ROT_XY] = LINK_PACK(actor->shape.rot.x, actor->shape.rot.y);
    words[PERSON_ROT_Z_YAW] = LINK_PACK(actor->shape.rot.z, actor->world.rot.y);
    words[PERSON_BASE] = LINK_PACK(data->baseRot.y, data->holeYaw);
    words[PERSON_SPEED] = Link_Word(actor->speed);
    words[PERSON_VX] = Link_Word(actor->velocity.x);
    words[PERSON_VY] = Link_Word(actor->velocity.y);
    words[PERSON_VZ] = Link_Word(actor->velocity.z);
    words[PERSON_KNEEL] = Link_Word(data->kneel);
    words[PERSON_HEIGHT] = Link_Word(actor->shape.yOffset);
    words[PERSON_SEED] = data->linkSeed;
    Link_Send(LINK_PERSON, words, PERSON_WORDS);
}

// Looks for everyone whose state has changed, whatever caused it.
static void SendPeople(PlayState* play, Player* player) {
    Actor* actor;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        if (i == ACTORCAT_PLAYER) {
            continue;
        }
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            NpcData* data;
            Phase phase;
            s32 isNews;

            if ((actor->update == NULL) || (actor->init != NULL)) {
                continue;
            }
            data = GetNpcData(actor);
            phase = GetPhase(actor, data);
            if ((phase == PHASE_NORMAL) && (data->linkPhase == PHASE_NORMAL) && (data->damageTaken <= data->linkDamage)) {
                data->linkSever = SEVER_NONE;
                continue;
            }
            isNews = (phase > data->linkPhase) || (data->damageTaken > data->linkDamage) ||
                     ((data->burnTimer > 0) && !data->linkBurns) ||
                     ((data->severRequest != SEVER_NONE) && (data->linkSever == SEVER_NONE)) ||
                     // Back to his post
                     ((data->linkPhase == PHASE_FIGHT) && (phase == PHASE_NORMAL) && !data->isTheirs);
            if ((phase == PHASE_DEAD) && (data->linkPhase != PHASE_DEAD) && (data->lieOwner == 0)) {
                data->lieOwner = sUs + 1;
            }
            if (phase != data->linkPhase) {
                // Whoever starts a fight or knocks someone down is the one who decides what happens next.
                data->isTheirs = false;
            }
            if (isNews) {
                if ((data->severRequest != SEVER_NONE) && (data->linkSever == SEVER_NONE)) {
                    data->linkSeed = 0;
                }
                SendPerson(actor, data, phase);
            }
            data->linkPhase = phase;
            data->linkDamage = data->damageTaken;
            data->linkBurns = data->burnTimer > 0;
            data->linkSever = data->severRequest;
        }
    }
}

// Remembers it as it is now, so that it isn't sent back.
static void MarkPerson(Actor* actor, NpcData* data) {
    data->linkPhase = GetPhase(actor, data);
    data->linkDamage = data->damageTaken;
    data->linkBurns = data->burnTimer > 0;
    data->linkSever = data->severRequest;
}

static void SetMotion(Actor* actor, NpcData* data, u32* words) {
    actor->world.pos.x = Link_Float(words[PERSON_X]);
    actor->world.pos.y = Link_Float(words[PERSON_Y]);
    actor->world.pos.z = Link_Float(words[PERSON_Z]);
    actor->shape.rot.x = LINK_HIGH(words[PERSON_ROT_XY]);
    actor->shape.rot.y = LINK_LOW(words[PERSON_ROT_XY]);
    actor->shape.rot.z = LINK_HIGH(words[PERSON_ROT_Z_YAW]);
    actor->world.rot.y = LINK_LOW(words[PERSON_ROT_Z_YAW]);
    actor->speed = Link_Float(words[PERSON_SPEED]);
    actor->velocity.x = Link_Float(words[PERSON_VX]);
    actor->velocity.y = Link_Float(words[PERSON_VY]);
    actor->velocity.z = Link_Float(words[PERSON_VZ]);
    data->baseRot.y = LINK_HIGH(words[PERSON_BASE]);
    data->baseRot.x = data->baseRot.z = 0;
}

// Returns false if there is nobody like that here.
static s32 ApplyPerson(PlayState* play, Player* player, u32* words, s32 size) {
    Actor* actor = Link_FindActor(play, words[PERSON_KEY]);
    Phase theirs = words[PERSON_INFO] >> 24;
    s32 flags = (words[PERSON_INFO] >> 8) & 0xFF;
    s32 sever = words[PERSON_INFO] & 0xFF;
    s32 isLong = size == PERSON_WORDS;
    NpcData* data;
    Phase ours;

    if (actor == NULL) {
        return false;
    }
    if ((actor == &player->actor) || (theirs > PHASE_GONE) || (sever > SEVER_ALL)) {
        return true;
    }
    data = GetNpcData(actor);
    ours = GetPhase(actor, data);
    if (theirs == PHASE_DEAD) {
        CorpseLink_OnDeath(play, data, ours >= PHASE_DEAD);
    }
    data->damageTaken = MAX(data->damageTaken, (s32)words[PERSON_DAMAGE]);
    if (theirs >= PHASE_DOWNED) {
        data->wasHit = true;
    }
    if ((theirs == PHASE_GONE) && (ours < PHASE_DEAD)) {
        data->defeated = true;
        DefeatNpc(play, player, actor);
    } else if ((theirs == PHASE_NORMAL) && (ours == PHASE_FIGHT)) {
        Reactions_Return(actor);
    } else if ((theirs == PHASE_PANIC) && (ours < PHASE_DOWNED)) {
        if (Reactions_TakeOver(play, actor, NULL)) {
            if ((flags & PERSON_BURNS) && (data->burnTimer == 0)) {
                Reactions_Ignite(play, actor, (flags & PERSON_BURN_KILLS) != 0);
            } else if (ours != PHASE_PANIC) {
                Reactions_Panic(play, actor);
            }
        }
    } else if ((theirs == PHASE_FIGHT) && (ours < PHASE_FIGHT)) {
        if (Reactions_TakeOver(play, actor, NULL) && !Guard_Fight(play, actor, false)) {
            Reactions_Panic(play, actor);
        }
    } else if ((theirs == PHASE_DOWNED) && (ours < PHASE_DOWNED)) {
        if (Reactions_TakeOver(play, actor, NULL)) {
            Reactions_Down(play, actor);
            if (isLong) {
                SetMotion(actor, data, words);
                actor->speed = 0.0f;
            }
        }
    } else if ((theirs == PHASE_DEAD) && (ours < PHASE_DEAD)) {
        if (flags & PERSON_HEADLESS) {
            data->defeated = true;
            Decapitate_Start(play, player, actor);
            data->headYaw = LINK_LOW(words[PERSON_CUT]);
            data->headVelocity.x = Math_SinS(data->headYaw) * 3.5f;
            data->headVelocity.z = Math_CosS(data->headYaw) * 3.5f;
        } else if (Reactions_TakeOver(play, actor, NULL)) {
            s32 deathType = (words[PERSON_INFO] >> 16) & 0xFF;

            Reactions_DieAs(play, player, actor, (deathType <= DEATH_BLOWN_AWAY) ? deathType : DEATH_FALL_BACK);
            if (isLong) {
                SetMotion(actor, data, words);
                if (data->kneel > 0.0f) {
                    data->kneel = CLAMP(Link_Float(words[PERSON_KNEEL]), 0.0f, 1.0f);
                }
            }
            if (flags & PERSON_HOLE) {
                data->holeState = HOLE_REQUESTED;
                data->holeYaw = LINK_LOW(words[PERSON_BASE]);
            }
        } else {
            data->defeated = true;
            DefeatNpc(play, player, actor);
        }
    }
    if ((flags & PERSON_BURNS) && (data->state == NPC_STATE_DYING) && (data->burnTimer == 0)) {
        data->burnTimer = 1;
        data->fire = 1.0f;
    }
    if ((sever != SEVER_NONE) && isLong && (data->bomberDraw == NULL) && (data->state != NPC_STATE_NORMAL)) {
        data->severRequest = sever;
        data->cutYaw = LINK_HIGH(words[PERSON_CUT]);
        data->linkSeed = words[PERSON_SEED];
    }
    data->isTheirs = true;
    data->linkAge = 0;
    MarkPerson(actor, data);
    return true;
}

static void AddLater(u32* words, s32 size) {
    s32 i;
    s32 k;

    for (i = 0; i < MAX_LATER; i++) {
        if (sLater[i].ticks == 0) {
            sLater[i].ticks = LATER_TICKS;
            sLater[i].size = size;
            for (k = 0; k < size; k++) {
                sLater[i].words[k] = words[k];
            }
            return;
        }
    }
}

// The same pieces come off in both games.
void Link_SeedSever(NpcData* data) {
    sSavedSeed = Rand_Next();
    if (Link_IsOn() && (data->linkSeed != 0)) {
        Rand_Seed(data->linkSeed);
    }
    sQuiet++;
}

void Link_EndSever(void) {
    sQuiet--;
    Rand_Seed(sSavedSeed);
}

// How the two player mod should treat someone: 0 as usual, 1 not at all, 2 it's ours, 3 it's theirs
RECOMP_EXPORT s32 AttackNpcs_LinkGetOwner(Actor* actor) {
    NpcData* data = GetNpcData(actor);

    if (!Link_IsOn()) {
        return 0;
    }
    if (data->defeated || (data->bomberDraw != NULL) || (data->state == NPC_STATE_DYING)) {
        return 1;
    }
    if (data->state == NPC_STATE_EXECUTED) {
        return 2;
    }
    if ((data->state == NPC_STATE_DOWNED) || (data->state == NPC_STATE_FIGHT)) {
        return data->isTheirs ? 3 : 2;
    }
    return 0;
}

// The two player mod has put this one where the other game says.
RECOMP_EXPORT void AttackNpcs_LinkSeen(Actor* actor) {
    GetNpcData(actor)->linkAge = 0;
}

// The other game is the one that moves him.
s32 Link_IsPuppet(NpcData* data) {
    return data->isTheirs && (data->state == NPC_STATE_FIGHT) && Link_IsOn();
}

static void UpdatePuppets(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_LATER; i++) {
        if (sLater[i].ticks > 0) {
            sLater[i].ticks--;
            sIsReplaying = sIsMuted = true;
            Wanted_SetPaused(true);
            if (ApplyPerson(play, GET_PLAYER(play), sLater[i].words, sLater[i].size)) {
                sLater[i].ticks = 0;
            }
            Wanted_SetPaused(false);
            sIsReplaying = sIsMuted = false;
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        NpcData* data;

        if ((actor->update == NULL) || (actor->init != NULL)) {
            continue;
        }
        data = GetNpcData(actor);
        if (!data->isTheirs || (data->state != NPC_STATE_FIGHT)) {
            continue;
        }
        if (++data->linkAge > UNSEEN_TICKS) {
            // He has left the other game, or is too far away to hear about.
            if (data->isSent) {
                Actor_Kill(actor);
            } else {
                Reactions_Return(actor);
                data->isTheirs = false;
                MarkPerson(actor, data);
            }
        }
    }
}

static void TellAbout(Actor* actor, NpcData* data, Phase phase) {
    if (data->isSent) {
        Wanted_TellGuard(actor); // Nobody would be there otherwise
    }
    if (phase < PHASE_DOWNED) {
        return;
    }
    if (data->isHalved && (data->severRequest == SEVER_NONE)) {
        data->severRequest = SEVER_HALF; // Only for the message
        SendPerson(actor, data, phase);
        data->severRequest = SEVER_NONE;
    } else {
        SendPerson(actor, data, phase);
    }
}

// For someone who didn't get that he is dead
void Link_TellPerson(Actor* actor, s32 peer) {
    NpcData* data = GetNpcData(actor);
    Phase phase = GetPhase(actor, data);
    s32 saved = sTarget;

    if (phase >= PHASE_DOWNED) {
        sTarget = peer + 1;
        TellAbout(actor, data, phase);
        sTarget = saved;
    }
}

// Tells about everyone who is already lying here when the other one walks in.
static void SendEveryone(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if ((i != ACTORCAT_PLAYER) && (actor->update != NULL) && (actor->init == NULL)) {
                NpcData* data = GetNpcData(actor);
                Phase phase = GetPhase(actor, data);

                CorpseLink_TellAgain(data);
                if ((phase >= PHASE_DOWNED) || (data->isSent && (phase == PHASE_FIGHT) && !data->isTheirs)) {
                    TellAbout(actor, data, phase);
                }
                MarkPerson(actor, data);
            }
        }
    }
}

// ---- What the other one's things look like ----

void Link_Copy(void* to, void* from, s32 words) {
    volatile u32* a = to;
    u32* b = from;

    while (words-- > 0) {
        *a++ = *b++;
    }
}

void Link_AddShow(LinkShow kind, s32 index, void* data, s32 bytes) {
    s32 size = (bytes + 3) / 4;

    if ((sShowSize + size + 1) > MAX_SHOW) {
        return;
    }
    sShow[sShowSize++] = ((u32)kind << 24) | ((u32)index << 16) | size;
    Link_Copy(&sShow[sShowSize], data, size);
    sShowSize += size;
}

// Returns how many words there are.
RECOMP_EXPORT s32 AttackNpcs_LinkShow(PlayState* play, u32* words) {
    s32 i;

    sShowSize = 0;
    if (!Link_IsOn()) {
        return 0;
    }
    Guns_Describe();
    Vehicle_Describe(play);
    HatMan_Describe();
    Sprout_Describe(play);
    Army_Describe(play);
    for (i = 0; i < sShowSize; i++) {
        words[i] = sShow[i];
    }
    return sShowSize;
}

// All of these are about the one in gLinkPeer.
static void Unsee(void) {
    Guns_Unsee();
    Vehicle_Unsee();
    Sprout_Unsee();
    Army_Unsee();
    HatMan_Unsee();
}

static void Settle(void) {
    Sprout_Settle();
    Army_Settle();
}

static void UnseeAll(s32 peer) {
    gLinkPeer = peer;
    Unsee();
    Settle();
    gLinkPeer = 0;
}

RECOMP_EXPORT void AttackNpcs_LinkSee(PlayState* play, u32* words, s32 size, s32 peer) {
    s32 at = 0;

    if ((peer < 0) || (peer >= LINK_PEERS)) {
        return;
    }
    gLinkPeer = peer;
    Unsee();
    while (IsHere(peer) && (at < size)) {
        LinkShow kind = words[at] >> 24;
        s32 index = (words[at] >> 16) & 0xFF;
        s32 count = words[at] & 0xFFFF;

        at++;
        if ((at + count) > size) {
            break;
        }
        switch (kind) {
            case SHOW_GUN:
                Guns_See(&words[at], count);
                break;
            case SHOW_VEHICLE:
                Vehicle_See(&words[at], count);
                break;
            case SHOW_SPROUT:
            case SHOW_HOST:
                Sprout_See(play, kind, index, &words[at], count);
                break;
            case SHOW_UNIT:
            case SHOW_SHELL:
                Army_See(play, kind, index, &words[at], count);
                break;
            case SHOW_HATMAN:
                HatMan_See(&words[at], count);
                break;
            default:
                break;
        }
        at += count;
    }
    Settle();
    gLinkPeer = 0;
}

// ---- What the two player mod calls ----

RECOMP_EXPORT u32 AttackNpcs_LinkVersion(void) {
    return LINK_BUILD;
}

// For each of the others, before the update itself
RECOMP_EXPORT void AttackNpcs_LinkPeer(s32 peer, Player* friend, u32 flags, u32 session) {
    u32 hello = LINK_BUILD;
    s32 wasHere;

    if ((peer < 0) || (peer >= LINK_PEERS)) {
        return;
    }
    wasHere = IsHere(peer);
    sHasJoined = (flags & FLAG_JOINED) != 0;
    sIsSharing = (flags & FLAG_SHARES) != 0;
    sIsPvp = (flags & FLAG_PVP) != 0;
    if (flags & FLAG_US) {
        sUs = peer;
    }
    if (!(flags & FLAG_CONNECTED) || (session != sSessions[peer])) {
        if ((sFlags[peer] == 0) && !(flags & FLAG_CONNECTED)) {
            return; // Nobody, as before
        }
        sIsSame[peer] = false;
        if (peer == 0) {
            sHasSettings = false;
            sIsHostPvp = false;
        }
        sFlags[peer] = 0;
        sSessions[peer] = session;
        sHereTicks[peer] = 0;
        sAge[peer] = 0;
        Vest_ForgetFriend(peer);
        UnseeAll(peer);
        if (!(flags & FLAG_CONNECTED)) {
            return;
        }
        Link_SendTo(peer, LINK_HELLO, &hello, 1);
        if (!sHasJoined) {
            u32 isStopped = DebugMenu_IsClockStopped();

            Link_SendTo(peer, LINK_CLOCK, &isStopped, 1);
            u32 seed = BloodTextures_GetSeed();

            SendSettings(peer);
            SendRules(peer);
            Link_SendTo(peer, LINK_BLOOD_SEED, &seed, 1);
            if (Wanted_GetSwitch() >= 0) {
                u32 isOn = Wanted_GetSwitch();

                Link_SendTo(peer, LINK_POLICE, &isOn, 1);
            }
            if ((Link_IsPvp() != sIsPvp) || (sPvpSwitch >= 0)) {
                u32 isOn = Link_IsPvp();

                Link_SendTo(peer, LINK_SWITCH_PVP, &isOn, 1);
            }
        }
    }
    sAge[peer]++;
    sFlags[peer] = flags;
    sFriends[peer] = friend;
    if (!IsHere(peer)) {
        sHereTicks[peer] = 0;
        Vest_ForgetFriend(peer);
        if (wasHere) {
            UnseeAll(peer);
        }
    }
}

// Once per update, after everything has moved and before it's drawn
RECOMP_EXPORT void AttackNpcs_LinkUpdate(PlayState* play) {
    static u32 sCount;
    Player* player = GET_PLAYER(play);
    s32 isAnyoneThere = false;
    s32 isAnyoneOld = false;
    s32 i;

    if (sPlay != play) {
        sSplatCount = 0;
        bzero(sHereTicks, sizeof(sHereTicks));
        bzero(sLater, sizeof(sLater));
    }
    sPlay = play;
    for (i = 0; i < LINK_PEERS; i++) {
        isAnyoneThere |= sFlags[i] != 0;
    }
    if (!isAnyoneThere) {
        sPvpSwitch = -1;
        sHead = sTail = 0;
        sSplatCount = 0;
        return;
    }
    if (!sHasJoined && ((sCount++ % 40) == 0)) {
        SendSettings(-1);
    }
    if (!sHasJoined) {
        SendRules(-1);
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (sIsSame[i] && (sFlags[i] & FLAG_CONNECTED)) {
            Bloody_TellFriend(i);
        }
    }
    if (player != NULL) {
        TellAll();
    }
    if ((player == NULL) || !Link_IsOn()) {
        bzero(sHereTicks, sizeof(sHereTicks));
        sSplatCount = 0;
        return;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i)) {
            isAnyoneOld |= sHereTicks[i]++ > 0;
        }
    }
    UpdatePuppets(play);
    SendSplats();
    if (isAnyoneOld) {
        SendPeople(play, player);
        CorpseLink_Update(play);
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (IsHere(i) && (sHereTicks[i] == 1)) {
            sTarget = i + 1;
            SendEveryone(play);
            sTarget = 0;
        }
    }
}

RECOMP_EXPORT void AttackNpcs_LinkGive(PlayState* play, u32* words, s32 size, s32 peer) {
    Player* player = GET_PLAYER(play);
    LinkEvent event = words[0] >> 24;
    s32 i;

    size--;
    if ((size != (s32)(words[0] & 0xFF)) || (peer < 0) || (peer >= LINK_PEERS)) {
        return;
    }
    if (event == LINK_HELLO) {
        sIsSame[peer] = words[1] == LINK_BUILD;
        if (sIsSame[peer]) {
            StartTelling(play, peer);
            Bloody_Meet(peer);
        }
        return;
    }
    if (event == LINK_MEMORY) {
        if (sIsSame[peer]) {
            Learn(play, &words[1], size, peer);
        }
        return;
    }
    if (event == LINK_BLOOD) {
        if (sIsSame[peer]) {
            Bloody_OnFriend(peer, &words[1], size);
        }
        return;
    }
    if (event == LINK_SETTINGS) {
        if (sHasJoined && (peer == 0) && (size == SHARED_COUNT)) {
            for (i = 0; i < SHARED_COUNT; i++) {
                sTheirSettings[i] = words[1 + i];
            }
            sHasSettings = true;
        }
        return;
    }
    if (event == LINK_BLOOD_SEED) {
        if (sHasJoined && (peer == 0) && (size == 1)) {
            BloodTextures_SetSeed(words[1]);
        }
        return;
    }
    if (event == LINK_RULES) {
        if (sHasJoined && (peer == 0) && (size == 1)) {
            sIsHostPvp = words[1] != 0;
        }
        return;
    }
    if (event == LINK_SWITCH_PVP) {
        SetPvpSwitch(words[1] != 0);
        return;
    }
    if (event == LINK_POLICE) {
        Wanted_Switch(words[1] != 0);
        return;
    }
    if (event == LINK_CLOCK) {
        DebugMenu_SetClock(words[1] != 0);
        return;
    }
    if ((player == NULL) || !IsHere(peer) || (((words[0] >> 16) & 0xFF) != ((u32)play->sceneId & 0xFF))) {
        return;
    }
    words++;
    gLinkPeer = peer;
    sIsReplaying = true;
    Wanted_SetPaused(true);
    switch (event) {
        case LINK_PERSON:
            if ((size == PERSON_WORDS) || (size == PERSON_SHORT)) {
                sIsMuted = true;
                if (!ApplyPerson(play, player, words, size)) {
                    AddLater(words, size);
                }
                sIsMuted = false;
            }
            break;
        case LINK_SPLATS:
            ShowSplats(play, words, size);
            break;
        case LINK_GUARD: {
            Vec3f pos;
            Actor* actor;

            pos.x = Link_Float(words[0]);
            pos.y = Link_Float(words[1]);
            pos.z = Link_Float(words[2]);
            if (Wanted_HasGuard(play, &pos)) {
                break;
            }
            actor = Wanted_SpawnGuard(play, &pos, (s16)words[3]);
            if (actor != NULL) {
                NpcData* data = GetNpcData(actor);

                sIsMuted = true;
                if (!Guard_Fight(play, actor, false)) {
                    Reactions_Panic(play, actor);
                }
                sIsMuted = false;
                data->isTheirs = true;
                data->linkAge = 0;
                MarkPerson(actor, data);
            }
            break;
        }
        case LINK_SHOT:
        case LINK_GRENADE:
        case LINK_FIRE:
        case LINK_BLAST:
            if ((event == LINK_BLAST) && (size == 4)) {
                Vec3f pos;

                pos.x = Link_Float(words[0]);
                pos.y = Link_Float(words[1]);
                pos.z = Link_Float(words[2]);
                Army_OnBlast(play, &pos, words[3]);
                break;
            }
            Guns_OnLink(play, event, words, size);
            break;
        case LINK_BREAK:
            Destruction_OnBreak(play, words);
            break;
        case LINK_HOLE:
            if (size == 9) {
                Destruction_OnHole(play, words);
            }
            break;
        case LINK_LIE:
            CorpseLink_OnLink(play, words, size);
            break;
        case LINK_SPROUT_HIT:
            sIsReplaying = false; // It's ours, so whatever comes of it is passed on.
            Sprout_OnHit(play, words);
            break;
        case LINK_UNIT_HIT:
            sIsReplaying = false;
            Army_OnHit(play, words);
            break;
        case LINK_SOUND:
            Sprout_OnSound(words);
            break;
        case LINK_TRACER:
            Army_OnTracer(play, words);
            break;
        case LINK_VEST:
            Vest_OnLink(peer);
            break;
        case LINK_BODY:
            if (size == 6) {
                Corpse_OnLink(play, words);
            }
            break;
        case LINK_ZORA:
            ZoraShow_OnLink(play, peer, words, size);
            break;
        case LINK_GUN_MOVE:
            GunExec_OnLink(play, peer, words, size);
            break;
        case LINK_PVP:
            if (size == 2) {
                Pvp_OnHit(play, player, words);
            }
            break;
        case LINK_HURT:
            if (IsSafeToAttack(play, player) && (player->invincibilityTimer == 0)) {
                func_800B8D50(play, NULL, CLAMP(LINK_HIGH(words[1]), 0, 12), LINK_LOW(words[1]), 5.0f,
                              CLAMP((s32)words[0], 0, 32));
            }
            break;
        default:
            break;
    }
    Wanted_SetPaused(false);
    sIsReplaying = false;
    gLinkPeer = 0;
}

// ---- Drawing the other player ----

RECOMP_EXPORT void AttackNpcs_LinkDrawFriend(Actor* friend, PlayState* play, s32 peer) {
    gLinkPeer = CLAMP(peer, 0, LINK_PEERS - 1);
    Props_SetFriend((Player*)friend);
    Guns_SwapFriend();
    Vehicle_DrawFriendPlayer(friend, play);
    Guns_SwapFriend();
    if (Vest_IsFriendBlownUp(gLinkPeer) || Vest_IsFriendInPieces(gLinkPeer)) {
        friend->draw = NULL; // Nothing left that could have a name over it. It's filled in again before the next time.
    }
    Props_SetFriend(NULL);
    gLinkPeer = 0;
}

// Someone who rolls over the ground after a crash moves in a way that only this mod knows.
RECOMP_EXPORT s32 AttackNpcs_LinkGetPose(Player* player) {
    return Vehicle_GetPose(player);
}
