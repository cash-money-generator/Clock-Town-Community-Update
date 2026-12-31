#include "modding.h"
#include "world.h"
#include "menu.h"
#include "pause.h"
#include "share.h"
#include "recomputils.h"
#include "recompconfig.h"

// Shares townspeople, animals and enemies.
//
// They keep running by themselves in both games, so that everybody can talk to them and fight them without waiting. Each
// is looked after by the game of whoever is closest to it or busy with it. The other game puts it in the same place and
// pose, after it has done its own thing and before it's drawn.

RECOMP_IMPORT(".", void coop_world_send(u32* words, s32 size, u32 scene));
RECOMP_IMPORT(".", s32 coop_world_play(u32* words, s32 most, u32 scene, s32 peer));

RECOMP_IMPORT("*", void actor_set_interpolation_skipped(Actor* actor));

#define MAX_TRACKS 200
#define MAX_SKELETONS 256
#define MAX_GONE 64
#define PLAY_WORDS 4096
#define FAR_AWAY 2500.0f
#define FRESH_TICKS 6
#define FIGHT_TICKS 40
#define MAX_INSTANCE 0x3000

typedef struct {
    Actor* actor;
    SkelAnime* skelAnime;
    u32* news; // From the other game, this tick
    f32 distance;
    Vec3f error;
    s16 newsAge;
    s16 fight;
    s16 unsent;
    u32 key;
    u8 isMine;
    u8 isApplied;
    u8 health;
    u8 newsFrom; // whose
    u8 isFresh; // seen in this tick
} Track;

typedef struct {
    u32 key;
    s16 sends;
} Gone;

static Track sTracks[MAX_TRACKS];
static s32 sTrackCount;
static SkelAnime* sSkeletons[MAX_SKELETONS];
static s32 sSkeletonCount;
static Gone sGone[MAX_GONE];
static s32 sGoneCount;
static u32 sOut[WD_BUDGET];
static u32 sIn[MAX_PLAYERS][PLAY_WORDS];
static PlayState* sWorldPlay;
static u8 sIsTold; // The other game said so.

#define PACK(a, b) (((u32)(u16)(a) << 16) | (u16)(b))
#define HIGH(word) ((s16)((word) >> 16))
#define LOW(word) ((s16)(word))

static u32 FloatWord(f32 value) {
    union { f32 f; u32 w; } both;

    both.f = value;
    return both.w;
}

static f32 WordFloat(u32 word) {
    union { f32 f; u32 w; } both;

    both.w = word;
    return both.f;
}

// Told by its bits, because the compiler may assume that every float is a number
static s32 IsSane(u32 word, f32 most) {
    return ((word & 0x7F800000) != 0x7F800000) && (fabsf(WordFloat(word)) < most);
}

// ---- Which one is which ----

// The same in both games: what it is, and where it stood at first
static u32 GetKey(Actor* actor) {
    u32 key = (u16)actor->id;

    if ((actor->id == ACTOR_EN_CNE_01) && ((actor->params & ~0xFF) == 0x7E00)) {
        // The extra people of the mod for Clock Town: they start anywhere, but each has a number.
        return key ^ ((u32)(u16)actor->params << 16);
    }
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.x;
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.y;
    key = (key * 0x01000193) ^ (u16)(s16)actor->home.pos.z;
    key ^= key >> 15;
    return key;
}

static s32 IsShared(Actor* actor) {
    if ((actor->update == NULL) || (actor->init != NULL)) {
        return false;
    }
    return (actor->category == ACTORCAT_NPC) || (actor->category == ACTORCAT_ENEMY) || (actor->category == ACTORCAT_PROP);
}

static void AddSkeleton(SkelAnime* skelAnime) {
    s32 i;

    for (i = 0; i < sSkeletonCount; i++) {
        if (sSkeletons[i] == skelAnime) {
            return;
        }
    }
    if (sSkeletonCount < MAX_SKELETONS) {
        sSkeletons[sSkeletonCount++] = skelAnime;
    } else {
        static s32 sNext;

        sSkeletons[sNext++ % MAX_SKELETONS] = skelAnime;
    }
}

RECOMP_HOOK("SkelAnime_Init") void World_OnSkeleton(PlayState* play, SkelAnime* skelAnime) {
    AddSkeleton(skelAnime);
}

RECOMP_HOOK("SkelAnime_InitFlex") void World_OnFlexSkeleton(PlayState* play, SkelAnime* skelAnime) {
    AddSkeleton(skelAnime);
}

// The first one that lies inside the actor
static SkelAnime* FindSkeleton(Actor* actor) {
    uintptr_t start = (uintptr_t)actor + sizeof(Actor);
    uintptr_t best = (uintptr_t)actor + MAX_INSTANCE;
    s32 isFound = false;
    s32 i;

    for (i = 0; i < sSkeletonCount; i++) {
        uintptr_t place = (uintptr_t)sSkeletons[i];

        if ((place >= start) && (place < best)) {
            best = place;
            isFound = true;
        }
    }
    return isFound ? (SkelAnime*)best : NULL;
}

static SkelAnime* GetSkeleton(PlayState* play, Actor* actor) {
    SkelAnime* skelAnime = FindSkeleton(actor);
    Actor* other;
    s32 i;

    if (skelAnime == NULL) {
        return NULL;
    }
    // Not if another actor lies in between: then it's that one's.
    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (other = play->actorCtx.actorLists[i].first; other != NULL; other = other->next) {
            if (((uintptr_t)other > (uintptr_t)actor) && ((uintptr_t)other < (uintptr_t)skelAnime)) {
                return NULL;
            }
        }
    }
    return skelAnime;
}

static s32 HasPose(Track* track) {
    SkelAnime* skelAnime = track->skelAnime;

    return (skelAnime != NULL) && (skelAnime->jointTable != NULL) && (skelAnime->limbCount > 1) &&
           (skelAnime->limbCount <= WD_MAX_LIMBS) && (((uintptr_t)skelAnime->jointTable >> 24) == 0x80);
}

static void ForgetGone(u32 key);

static void UpdateTracks(PlayState* play) {
    s32 i;
    s32 kept;
    s32 category;
    Actor* actor;

    for (i = 0; i < sTrackCount; i++) {
        sTracks[i].isFresh = false;
        sTracks[i].news = NULL;
    }
    for (category = 0; category < ACTORCAT_MAX; category++) {
        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            Track* track = NULL;
            u32 key;

            if (!IsShared(actor)) {
                continue;
            }
            key = GetKey(actor);
            for (i = 0; i < sTrackCount; i++) {
                if (sTracks[i].key == key) {
                    track = &sTracks[i];
                    break;
                }
            }
            if ((track != NULL) && (track->actor != actor)) {
                if (track->isFresh) {
                    continue; // Two of the same: only the first is shared.
                }
                track->actor = NULL;
            }
            if (track == NULL) {
                if (sTrackCount == MAX_TRACKS) {
                    continue;
                }
                track = &sTracks[sTrackCount++];
                track->actor = NULL;
            }
            if (track->actor == NULL) {
                bzero(track, sizeof(Track));
                track->actor = actor;
                track->key = key;
                track->newsAge = 1000;
                track->health = actor->colChkInfo.health;
                track->skelAnime = GetSkeleton(play, actor);
                ForgetGone(key);
            }
            track->isFresh = true;
        }
    }
    for (i = kept = 0; i < sTrackCount; i++) {
        if (sTracks[i].isFresh) {
            if (kept != i) {
                sTracks[kept] = sTracks[i];
            }
            kept++;
        }
    }
    sTrackCount = kept;
}

static Track* FindTrack(u32 key) {
    s32 i;

    for (i = 0; i < sTrackCount; i++) {
        if (sTracks[i].key == key) {
            return &sTracks[i];
        }
    }
    return NULL;
}

// ---- Those that are gone ----

// It has come back by itself.
static void ForgetGone(u32 key) {
    s32 i;

    for (i = 0; i < sGoneCount; i++) {
        if (sGone[i].key == key) {
            sGone[i] = sGone[--sGoneCount];
            return;
        }
    }
}

static void AddGone(u32 key, s32 sends) {
    s32 i;

    for (i = 0; i < sGoneCount; i++) {
        if (sGone[i].key == key) {
            return;
        }
    }
    if (sGoneCount == MAX_GONE) {
        for (i = 1; i < MAX_GONE; i++) {
            sGone[i - 1] = sGone[i];
        }
        sGoneCount--;
    }
    sGone[sGoneCount].key = key;
    sGone[sGoneCount++].sends = sends;
}

RECOMP_HOOK("Actor_Kill") void World_OnKill(Actor* actor) {
    PlayState* play = sWorldPlay;

    // Only what was beaten or broken, not what goes because the day or the room changes
    if ((play == NULL) || !IsShared(actor) || (actor->category == ACTORCAT_NPC) || (actor->draw == NULL) ||
        ((actor->room >= 0) && (actor->room != play->roomCtx.curRoom.num)) ||
        !(actor->halfDaysBits & play->actorCtx.halfDaysBit) || 
        // Rocks and grass are also taken away when nobody is near them.
        (actor->xzDistToPlayer > ((actor->category == ACTORCAT_PROP) ? 400.0f : 1500.0f)) ||
        (FindTrack(GetKey(actor)) == NULL)) {
        return;
    }
    AddGone(GetKey(actor), sIsTold ? 0 : 20);
}

static void Remove(PlayState* play, Track* track) {
    static Vec3f sZero = { 0.0f, 0.0f, 0.0f };
    Actor* actor = track->actor;
    Player* player = GET_PLAYER(play);

    if ((actor->category == ACTORCAT_NPC) || (actor == player->heldActor) || (actor == player->talkActor) ||
        (actor->update == NULL)) {
        return;
    }
    if (actor->flags & ACTOR_FLAG_INSIDE_CULLING_VOLUME) {
        Vec3f pos = actor->world.pos;

        pos.y += 15.0f;
        func_800B3030(play, &pos, &sZero, &sZero, 100, 0, 0);
    }
    sIsTold = true;
    Actor_Kill(actor);
    sIsTold = false;
}

// ---- Putting it in place ----

static u32 PackAngles(Vec3s* angles) {
    return ((((u32)(u16)angles->x + 32) >> 6) & 0x3FF) << 20 | ((((u32)(u16)angles->y + 32) >> 6) & 0x3FF) << 10 |
           ((((u32)(u16)angles->z + 32) >> 6) & 0x3FF);
}

static s32 Describe(Track* track, u32* words, s32 room, s32 flags) {
    Actor* actor = track->actor;
    s32 limbs = HasPose(track) ? track->skelAnime->limbCount : 0;
    s32 i;

    if ((WD_SIZE + ((limbs != 0) ? (limbs + 1) : 0)) > room) {
        return 0;
    }
    words[WD_KEY] = track->key;
    words[WD_INFO] = ((u32)limbs << 24) | (flags << 16) | (actor->colChkInfo.health << 8);
    words[WD_X] = FloatWord(actor->world.pos.x);
    words[WD_Y] = FloatWord(actor->world.pos.y);
    words[WD_Z] = FloatWord(actor->world.pos.z);
    words[WD_ROT_XY] = PACK(actor->shape.rot.x, actor->shape.rot.y);
    words[WD_ROT_Z_YAW] = PACK(actor->shape.rot.z, actor->world.rot.y);
    words[WD_SCALE] = FloatWord(actor->scale.y);
    if (limbs == 0) {
        return WD_SIZE;
    }
    words[WD_ROOT] = PACK(track->skelAnime->jointTable[0].x, track->skelAnime->jointTable[0].y);
    words[WD_ROOT + 1] = PACK(track->skelAnime->jointTable[0].z, 0);
    for (i = 1; i < limbs; i++) {
        words[WD_JOINTS + i - 1] = PackAngles(&track->skelAnime->jointTable[i]);
    }
    return WD_JOINTS + limbs - 1;
}

static void Apply(Track* track) {
    Actor* actor = track->actor;
    u32* words = track->news;
    s32 limbs = words[WD_INFO] >> 24;
    u8 health = words[WD_INFO] >> 8;
    f32 scale = WordFloat(words[WD_SCALE]);
    Vec3f pos;
    Vec3f change;
    s32 i;

    pos.x = WordFloat(words[WD_X]);
    pos.y = WordFloat(words[WD_Y]);
    pos.z = WordFloat(words[WD_Z]);
    if (!track->isApplied) {
        // Slides over from where it was
        track->isApplied = true;
        track->error.x = actor->world.pos.x - pos.x;
        track->error.y = actor->world.pos.y - pos.y;
        track->error.z = actor->world.pos.z - pos.z;
        if ((SQ(track->error.x) + SQ(track->error.y) + SQ(track->error.z)) > SQ(120.0f)) {
            track->error.x = track->error.y = track->error.z = 0.0f;
            actor_set_interpolation_skipped(actor);
        }
    }
    track->error.x *= 0.85f;
    track->error.y *= 0.85f;
    track->error.z *= 0.85f;
    pos.x += track->error.x;
    pos.y += track->error.y;
    pos.z += track->error.z;
    change.x = pos.x - actor->world.pos.x;
    change.y = pos.y - actor->world.pos.y;
    change.z = pos.z - actor->world.pos.z;
    actor->world.pos = pos;
    actor->focus.pos.x += change.x;
    actor->focus.pos.y += change.y;
    actor->focus.pos.z += change.z;
    actor->shape.rot.x = HIGH(words[WD_ROT_XY]);
    actor->shape.rot.y = LOW(words[WD_ROT_XY]);
    actor->shape.rot.z = HIGH(words[WD_ROT_Z_YAW]);
    actor->world.rot.y = LOW(words[WD_ROT_Z_YAW]);
    if ((actor->scale.y > 0.00001f) && (fabsf(scale - actor->scale.y) > 0.00001f)) {
        f32 ratio = scale / actor->scale.y;

        actor->scale.x *= ratio;
        actor->scale.y = scale;
        actor->scale.z *= ratio;
    }
    if (health < actor->colChkInfo.health) {
        actor->colChkInfo.health = health;
    }
    if ((limbs != 0) && HasPose(track) && (track->skelAnime->limbCount == limbs)) {
        Vec3s* joints = track->skelAnime->jointTable;

        joints[0].x = HIGH(words[WD_ROOT]);
        joints[0].y = LOW(words[WD_ROOT]);
        joints[0].z = HIGH(words[WD_ROOT + 1]);
        for (i = 1; i < limbs; i++) {
            u32 angles = words[WD_JOINTS + i - 1];

            joints[i].x = (s16)(((angles >> 20) & 0x3FF) << 6);
            joints[i].y = (s16)(((angles >> 10) & 0x3FF) << 6);
            joints[i].z = (s16)((angles & 0x3FF) << 6);
        }
    }
}

// ---- Who looks after it ----

static void ReadNews(PlayState* play, s32 peer) {
    s32 count = coop_world_play(sIn[peer], PLAY_WORDS, play->sceneId, peer);
    u32* words = sIn[peer];
    s32 i;

    for (i = 0; i < count; i++, words += WD_LENGTH(words[WD_INFO])) {
        Track* track = FindTrack(words[WD_KEY]);

        if (track == NULL) {
            continue;
        }
        if (WD_FLAGS(words[WD_INFO]) & WD_DEAD) {
            Remove(play, track);
            continue;
        }
        if (IsSane(words[WD_X], 32000.0f) && IsSane(words[WD_Y], 32000.0f) && IsSane(words[WD_Z], 32000.0f) &&
            IsSane(words[WD_SCALE], 20.0f)) {
            // If two of them say something: whoever is busy with him, and otherwise the first
            if ((track->news != NULL) && (!(WD_FLAGS(words[WD_INFO]) & WD_BUSY) || (WD_FLAGS(track->news[WD_INFO]) & WD_BUSY))) {
                continue;
            }
            track->news = words;
            track->newsFrom = peer;
            track->newsAge = 0;
        }
    }
}

static s32 IsTalkedTo(Player* player, Actor* actor) {
    // Someone close enough to talk to is the talkActor already, so that alone says nothing.
    return (actor == player->heldActor) || (actor->parent == &player->actor) ||
           ((player->stateFlags1 & PLAYER_STATE1_TALKING) &&
            ((actor == player->talkActor) || (actor == player->focusActor)));
}

static s32 IsApart(Actor* actor, u32* news) {
    f32 x = actor->world.pos.x - WordFloat(news[WD_X]);
    f32 z = actor->world.pos.z - WordFloat(news[WD_Z]);

    return (SQ(x) + SQ(z)) > SQ(60.0f);
}

static s32 Decide(Track* track, Player* player) {
    Actor* actor = track->actor;
    s32 isAwake = (actor->flags & (ACTOR_FLAG_INSIDE_CULLING_VOLUME | ACTOR_FLAG_UPDATE_CULLING_DISABLED)) != 0;
    s32 isTalking = IsTalkedTo(player, actor);
    s32 isBusy = isTalking || (track->fight > 0) || (actor == player->focusActor);
    s32 hasNews = track->newsAge < FRESH_TICKS;
    s32 isTheirs = hasNews && (track->news != NULL) && (WD_FLAGS(track->news[WD_INFO]) & WD_BUSY);
    f32 mine;
    f32 theirs = track->distance;
    s32 owner = Share_GetOwner(actor);
    s32 isFirst = gInfo[INFO_ME] < track->newsFrom; // of us and whoever has the news: that decides when it's a draw

    if (owner >= 2) {
        return owner == 2;
    }
    if (isTalking) {
        return true;
    }
    if (isBusy != isTheirs) {
        return isBusy;
    }
    if (isBusy) {
        return !hasNews || isFirst;
    }
    if (!isAwake) {
        return false; // It stands still in our game, because nobody looks.
    }
    if (!hasNews) {
        return true;
    }
    if (track->isMine && (track->news != NULL) && !isFirst && IsApart(actor, track->news)) {
        return false; // Both think it's theirs, and it isn't even in the same place anymore.
    }
    mine = Math_Vec3f_DistXYZ(&actor->world.pos, &player->actor.world.pos);
    if (mine < ((theirs * 0.8f) - 30.0f)) {
        return true;
    }
    if (theirs < ((mine * 0.8f) - 30.0f)) {
        return false;
    }
    // About as far: it stays as it is, and if both think it's theirs, the host has it.
    return track->isMine && isFirst;
}

static s32 IsWorthSending(Track* track) {
    Actor* actor = track->actor;

    return (track->distance < FAR_AWAY) &&
           (HasPose(track) || (fabsf(actor->world.pos.x - actor->home.pos.x) > 1.0f) ||
            (fabsf(actor->world.pos.y - actor->home.pos.y) > 1.0f) ||
            (fabsf(actor->world.pos.z - actor->home.pos.z) > 1.0f));
}

static void SendOurs(PlayState* play, Player* player) {
    static s32 sNextGone;
    static u8 sIsChosen[MAX_TRACKS];
    s32 size = 0;
    s32 i;

    for (i = 0; (i < sGoneCount) && (size < (WD_BUDGET / 4)); i++) {
        if ((sGone[i].sends > 0) || (i == (sNextGone % sGoneCount))) {
            if (sGone[i].sends > 0) {
                sGone[i].sends--;
            }
            bzero(&sOut[size], WD_SIZE * sizeof(u32));
            sOut[size + WD_KEY] = sGone[i].key;
            sOut[size + WD_INFO] = WD_DEAD << 16;
            size += WD_SIZE;
        }
    }
    sNextGone++;
    for (i = 0; i < sTrackCount; i++) {
        sIsChosen[i] = !sTracks[i].isMine || !IsWorthSending(&sTracks[i]);
        if (!sIsChosen[i]) {
            sTracks[i].unsent++;
        }
    }
    // Closest to the other player first, and the longer ago, the sooner
    for (;;) {
        Track* best = NULL;
        f32 bestScore = 0.0f;
        s32 length;

        for (i = 0; i < sTrackCount; i++) {
            f32 score = sTracks[i].unsent / (sTracks[i].distance + 200.0f);

            if (!sIsChosen[i] && (score > bestScore)) {
                best = &sTracks[i];
                bestScore = score;
            }
        }
        if (best == NULL) {
            break;
        }
        length = Describe(best, &sOut[size], WD_BUDGET - WD_MAX_WORDS - size,
                          (IsTalkedTo(player, best->actor) || (best->fight > 0) || (best->actor == player->focusActor))
                              ? WD_BUSY
                              : 0);
        if (length == 0) {
            break;
        }
        best->unsent = 0;
        sIsChosen[best - sTracks] = true;
        size += length;
    }
    if (size > 0) {
        coop_world_send(sOut, size, play->sceneId);
    }
}

// A conversation counts as one for the game as well, but there everything goes on.
static s32 IsCutscene(PlayState* play, Player* player) {
    return (play->csCtx.state != CS_STATE_IDLE) ||
           (Play_InCsMode(play) && !(player->stateFlags1 & PLAYER_STATE1_TALKING));
}

void World_Reset(void) {
    sTrackCount = 0;
    sSkeletonCount = 0;
    sGoneCount = 0;
    sWorldPlay = NULL;
}

void World_Update(PlayState* play, Player* player, Other* others) {
    s32 i;
    s32 k;
    s32 isAnyoneHere = false;
    s32 isOn;

    for (k = 0; k < MAX_PLAYERS; k++) {
        isAnyoneHere |= others[k].isHere;
    }
    isOn = isAnyoneHere && !Pause_IsStopped(play) &&
               !IsCutscene(play, player) && (play->transitionTrigger == TRANS_TRIGGER_OFF);

    sWorldPlay = play;
    UpdateTracks(play);
    if (isOn) {
        for (k = 0; k < MAX_PLAYERS; k++) {
            if (others[k].isHere) {
                ReadNews(play, k);
            }
        }
    }
    for (i = 0; i < sTrackCount; i++) {
        Track* track = &sTracks[i];
        Actor* actor = track->actor;
        s32 isHeld = false;

        track->distance = 100000.0f;
        for (k = 0; k < MAX_PLAYERS; k++) {
            if (others[k].isHere) {
                f32 distance = Math_Vec3f_DistXYZ(&actor->world.pos, &others[k].pos);

                track->distance = MIN(track->distance, distance);
                isHeld |= actor == others[k].held;
            }
        }
        if (actor->update == NULL) {
            track->isMine = false;
            continue;
        }
        if (track->news == NULL) {
            track->newsAge = MIN(track->newsAge + 1, 1000);
        }
        if (actor->colChkInfo.health < track->health) {
            track->fight = FIGHT_TICKS;
        } else if (track->fight > 0) {
            track->fight--;
        }
        if (!isOn || isHeld || (Share_GetOwner(actor) == 1)) {
            track->isMine = false;
            track->isApplied = false;
        } else {
            track->isMine = Decide(track, player);
            if (!track->isMine && (track->news != NULL)) {
                Apply(track);
                Share_OnSeen(actor);
            } else if (track->isMine || (track->newsAge > FRESH_TICKS)) {
                track->isApplied = false;
            }
            if (track->isMine && (track->news != NULL) && ((u8)(track->news[WD_INFO] >> 8) < actor->colChkInfo.health)) {
                actor->colChkInfo.health = track->news[WD_INFO] >> 8;
            }
        }
        track->health = actor->colChkInfo.health;
    }
    if (isOn) {
        SendOurs(play, player);
    }
}

// ---- The clock ----

#define DAY 0x10000
#define FAR_IN_TIME 0x1555   // two hours
#define NEAR_CHANGE 0x30  // Around 6 the day or night changes, and the game has to see that happen by itself.
#define MOST_AT_ONCE 0x200
#define TOO_FAR 0x7000    // to run along to

// For each of the others
static u8 sHaveSpeed[MAX_PLAYERS];
static s32 sTheirSpeeds[MAX_PLAYERS];
static u8 sLeadsAll[MAX_PLAYERS]; // Went somewhere else in time: the other one comes along, and until then there is nothing to follow.
static u8 sAreTogether[MAX_PLAYERS]; // Once they have been at the same time, whoever is behind catches up.
static s32 sLastTime = -1;
#define sHasSpeed sHaveSpeed[gPeer]
#define sTheirSpeed sTheirSpeeds[gPeer]
#define sLeads sLeadsAll[gPeer]
#define sIsTogether sAreTogether[gPeer]

// Since the start of the day before the first one
static s32 GetTime(s32 day, u16 time) {
    return (day * DAY) + (u16)(time - CLOCK_TIME(6, 0));
}

static s32 GetOwnTime(void) {
    return GetTime(gSaveContext.save.day, gSaveContext.save.time);
}

void World_DescribeClock(u32* words) {
    words[ST_CLOCK] = PACK(gSaveContext.save.day, gSaveContext.save.time);
    words[ST_CLOCK_SPEED] = gSaveContext.save.timeSpeedOffset;
}

void World_LeadClock(s32 peer, s32 leads) {
    sLeadsAll[peer] = leads;
    sAreTogether[peer] = false;
    sHaveSpeed[peer] = false;
    sLastTime = -1;
}

// That one went back in time: we go along, and don't let the ones who are still ahead pull us back.
void World_FollowPeer(s32 peer) {
    s32 i;

    for (i = 0; i < MAX_PLAYERS; i++) {
        World_LeadClock(i, i != peer);
    }
}

// Once per tick: whether we went back in time ourselves
void World_WatchClock(void) {
    s32 now = GetOwnTime();
    s32 i;

    if ((sLastTime >= 0) && (now < (sLastTime - 0x200)) && ((sLastTime - now) != DAY)) {
        for (i = 0; i < MAX_PLAYERS; i++) {
            World_LeadClock(i, true);
        }
        Share_LeadClock();
    }
    sLastTime = now;
}

// The same area from the start, at the same place
static void Reload(PlayState* play, Player* player) {
    Play_SetRespawnData(play, RESPAWN_MODE_DOWN, gSaveContext.save.entrance, play->roomCtx.curRoom.num,
                        PLAYER_PARAMS(0xFF, PLAYER_START_MODE_B), &player->actor.world.pos, player->actor.shape.rot.y);
    func_80169EFC(play);
    gSaveContext.respawnFlag = -4; // Not hurt by a fall
}

s32 World_MakeAgain(PlayState* play, Player* player) {
    if ((player == NULL) || Play_InCsMode(play) || (play->pauseCtx.state != PAUSE_STATE_OFF) ||
        (play->csCtx.state != CS_STATE_IDLE) ||
        (play->transitionTrigger != TRANS_TRIGGER_OFF) || (play->transitionMode != TRANS_MODE_OFF) ||
        (gSaveContext.save.saveInfo.playerData.health <= 0) || (gSaveContext.minigameStatus == MINIGAME_STATUS_ACTIVE)) {
        return false;
    }
    Reload(play, player);
    return true;
}

// To another time, at the same place. The game makes the area again, because everyone is somewhere else then.
static void Travel(PlayState* play, Player* player, s32 day, u16 time) {
    gSaveContext.save.time = time;
    if (day != gSaveContext.save.day) {
        gSaveContext.save.day = day - 1;
        gSaveContext.save.eventDayCount = day - 1;
        Sram_IncrementDay();
    }
    gSaveContext.save.isNight = (time >= CLOCK_TIME(18, 0)) || (time < CLOCK_TIME(6, 0));
    gSaveContext.timerStates[TIMER_ID_MOON_CRASH] = TIMER_STATE_OFF;
    Reload(play, player);
    sLastTime = -1;
}

// Whoever is behind catches up, a little at a time. So nobody goes back, and pausing doesn't hold up the other. Only when
// one of them goes back himself, the other goes along, and whoever joins comes to the host's day.
void World_FollowClock(PlayState* play, Player* player, u32* words) {
    s32 now = GetOwnTime();
    s32 day = HIGH(words[ST_CLOCK]);
    s32 theirs = GetTime(day, (u16)words[ST_CLOCK]);
    s32 ahead = theirs - now;
    s32 speed = (s32)words[ST_CLOCK_SPEED];
    s32 left;

    if ((gSaveContext.save.day < 1) || (day < 1) || (day > 4) ||
        Play_InCsMode(play) || Pause_IsStopped(play) || (play->transitionTrigger != TRANS_TRIGGER_OFF) ||
        (play->transitionMode != TRANS_MODE_OFF)) {
        return;
    }
    if ((ahead < FAR_IN_TIME) && (ahead > -FAR_IN_TIME)) {
        sIsTogether = true;
    }
    // Songs that change how fast time goes: the last one to change it decides, and to begin with the host.
    if ((speed >= -3) && (speed <= 0x20)) {
        if ((sHasSpeed && (speed != sTheirSpeed)) || (!sHasSpeed && (gRole == ROLE_JOIN) && (gPeer == 0))) {
            gSaveContext.save.timeSpeedOffset = speed;
        }
        sHasSpeed = true;
        sTheirSpeed = speed;
    }
    if (!sIsTogether && sLeads) {
        return;
    }
    if ((!sIsTogether && (ahead < 0)) || (ahead > TOO_FAR)) {
        if ((day <= 3) && (play->csCtx.state == CS_STATE_IDLE) && (gSaveContext.save.saveInfo.playerData.health > 0)) {
            Travel(play, player, day, words[ST_CLOCK]);
        }
        return;
    }
    left = (DAY / 2) - (now % (DAY / 2)); // until the day or the night is over
    if ((R_TIME_SPEED == 0) || (ahead <= 8)) {
        return;
    }
    if ((left <= NEAR_CHANGE) || (left > ((DAY / 2) - NEAR_CHANGE))) {
        gSaveContext.save.time += (ahead > 0x100) ? 0x20 : 0; // Slowly, also if the clock has been stopped
        return;
    }
    gSaveContext.save.time += MIN(MIN(ahead, left - NEAR_CHANGE + 8), CLAMP(ahead / 16, 0x30, MOST_AT_ONCE));
    sLastTime = GetOwnTime();
}
