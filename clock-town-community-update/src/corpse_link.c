#include "link.h"

// Where the dead lie, for everyone who plays together. Whoever pushed a body last decides where it goes. The other games let
// it fall by themselves in the meantime and are pulled along, and once it lies still they get exactly how it lies there.

#define MAX_LIES 24
#define REST_TICKS 3    // Has to lie still this long
#define SETTLE_TICKS 8  // To get from here to there
#define MAX_LIE_JOINTS 32
#define PIECE_WORDS 5

#define PIECES_AGAIN 70 // Once more, for those where a limb had to come off first
#define MAX_ASKED 12
#define ASK_AFTER 40
#define ARRIVAL 100 // Whoever has just walked in asks how everyone lies here, and decides nothing for so long
#define MAX_UNKNOWN 16

typedef enum { LIE_MOVES, LIE_RESTS, LIE_CUT, LIE_PIECES, LIE_MORE_PIECES, LIE_WHERE, LIE_WHO } LieKind;
enum { LIE_PUSHED = 1, LIE_RAGDOLL = 2, LIE_LANDED = 4, LIE_GONE = 8, LIE_AT_REST = 16 };
enum {
    LIE_KEY,
    LIE_INFO, // How he fell, kind, flags, how often it was touched, how many joints or pieces
    LIE_X, LIE_Y, LIE_Z,
    LIE_YAWS, // The way it goes, and the way it faces
    LIE_SHORT,
    LIE_SPEED = LIE_SHORT, LIE_VX, LIE_VY, LIE_VZ,
    LIE_TWITCH,
    LIE_MOVE_WORDS,
    LIE_ANGLES = LIE_SHORT, // How far it has fallen over, and the head
    LIE_ROT,
    LIE_JOINTS
};

// Someone who still has to get to where he lies in the other game
typedef struct {
    Actor* actor; // NULL if it's free
    u32 key;
    s16 ticks;
    u8 isRagdoll;
    u8 jointCount;
    Vec3f pos;
    s16 yaw;
    s16 headRoll;
    s32 fallAngle;
    Vec3s rot;
    Vec3s joints[MAX_LIE_JOINTS];
} Lie;

typedef struct {
    Actor* actor;
    u32 key;
    s16 ticks;
    s8 piece; // -1 is the head of a Bomber
    u8 isHalf;
    Vec3f pos;
    s16 spin;
    s16 twist;
} LiePiece;

static Lie sLies[MAX_LIES];
static LiePiece sPieces[MAX_LIES * 2];

// Who lies somewhere according to another game, and not here
static struct {
    u32 key; // 0 if it's free
    s32 asked;
} sUnknown[MAX_UNKNOWN];

static s32 IsLying(Actor* actor, NpcData* data) {
    return (actor->update != NULL) && (actor->init == NULL) &&
           ((data->bomberDraw != NULL) || (data->state == NPC_STATE_DYING)) && (actor->draw != NULL);
}

// We did something to him, so from now on it's up to this game.
void CorpseLink_Touch(NpcData* data) {
    s32 i;

    data->lieOwner = (Link_IsReplaying() ? gLinkPeer : Link_GetUs()) + 1;
    data->lieTouch++;
    data->lieStill = 0;
    data->lieIsSent = data->lieArePiecesSent = false;
    for (i = 0; i < MAX_LIES; i++) {
        if ((sLies[i].actor != NULL) && (GetNpcData(sLies[i].actor) == data)) {
            sLies[i].actor = NULL;
        }
    }
}

static s32 IsNew(PlayState* play);

// Someone has died in the other game, and now here too. If both did it, the first player decides. Whoever has just come in
// hears about all of them from everyone, so that says nothing.
void CorpseLink_OnDeath(PlayState* play, NpcData* data, s32 wasDead) {
    if (IsNew(play)) {
        return;
    }
    if (!wasDead || ((data->lieTouch == 0) && ((gLinkPeer + 1) < data->lieOwner))) {
        data->lieOwner = gLinkPeer + 1;
        data->lieTouch = 0;
    }
}

// Someone has just walked in.
void CorpseLink_TellAgain(NpcData* data) {
    data->lieIsSent = data->lieArePiecesSent = false;
}

// When we came in here, to this area or to the others
static u32 sArrival;

static s32 IsNew(PlayState* play) {
    if (play->gameplayFrames < sArrival) {
        sArrival = 0; // That was in another area.
    }
    return (play->gameplayFrames - sArrival) < ARRIVAL;
}

// We have just joined someone. What we did before that was without a number, and they know better how it looks there.
void CorpseLink_Join(PlayState* play) {
    Actor* actor;
    s32 i;

    sArrival = play->gameplayFrames;
    bzero(sUnknown, sizeof(sUnknown));
    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if ((i != ACTORCAT_PLAYER) && (actor->update != NULL) && (actor->init == NULL)) {
                NpcData* data = GetNpcData(actor);

                data->lieOwner = data->lieTouch = data->lieAsked = data->lieWait = 0;
            }
        }
    }
}

static s32 IsAlone(void) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (Link_GetFriend(i) != NULL) {
            return false;
        }
    }
    return true;
}

static s32 IsOurs(PlayState* play, NpcData* data) {
    s32 i;

    if ((data->lieOwner == (Link_GetUs() + 1)) || ((data->lieOwner != 0) && (Link_GetFriend(data->lieOwner - 1) != NULL))) {
        return data->lieOwner == (Link_GetUs() + 1);
    }
    // Nobody's, or that one has left
    if (IsAlone()) {
        return true; // For now
    }
    if (IsNew(play)) {
        return false;
    }
    for (i = 0; i < Link_GetUs(); i++) {
        if (Link_GetFriend(i) != NULL) {
            return false;
        }
    }
    data->lieOwner = Link_GetUs() + 1;
    return true;
}

static u32 GetInfo(Actor* actor, NpcData* data, LieKind kind, s32 flags, s32 count) {
    flags |= (data->isPushed ? LIE_PUSHED : 0) | (data->isRagdoll ? LIE_RAGDOLL : 0) | (data->hasLanded ? LIE_LANDED : 0) |
             (data->isEaten ? LIE_GONE : 0);
    return ((u32)data->deathType << 28) | ((u32)kind << 24) | (flags << 16) | (data->lieTouch << 8) | count;
}

static void SendLie(Actor* actor, NpcData* data, s32 isAtRest) {
    u32 words[LINK_EVENT];
    s32 size;
    s32 i;

    words[LIE_KEY] = Link_GetKey(actor);
    if (data->isCut) {
        words[LIE_INFO] = GetInfo(actor, data, LIE_CUT, isAtRest ? LIE_AT_REST : 0, 0);
        for (i = 0; i < 2; i++) {
            words[2 + (i * 4)] = Link_Word(data->cutPos[i].x);
            words[3 + (i * 4)] = Link_Word(data->cutPos[i].y);
            words[4 + (i * 4)] = Link_Word(data->cutPos[i].z);
            words[5 + (i * 4)] = LINK_PACK(data->cutAngle[i], data->cutYaw);
        }
        Link_Send(LINK_LIE, words, 10);
        return;
    }
    words[LIE_X] = Link_Word(actor->world.pos.x);
    words[LIE_Y] = Link_Word(actor->world.pos.y);
    words[LIE_Z] = Link_Word(actor->world.pos.z);
    words[LIE_YAWS] = LINK_PACK(actor->world.rot.y, data->baseRot.y);
    if (!isAtRest) {
        words[LIE_INFO] = GetInfo(actor, data, LIE_MOVES, 0, 0);
        words[LIE_SPEED] = Link_Word(actor->speed);
        words[LIE_VX] = Link_Word(actor->world.pos.x - data->liePos.x);
        words[LIE_VY] = Link_Word(data->isRagdoll ? (actor->world.pos.y - data->liePos.y) : actor->velocity.y);
        words[LIE_VZ] = Link_Word(actor->world.pos.z - data->liePos.z);
        words[LIE_TWITCH] = Link_Word(data->twitch);
        Link_Send(LINK_LIE, words, LIE_MOVE_WORDS);
        return;
    }
    words[LIE_ANGLES] = LINK_PACK(CLAMP(data->fallAngle, 0, 0x7FFF), data->headRoll);
    words[LIE_ROT] = LINK_PACK(actor->shape.rot.x, actor->shape.rot.z);
    size = ((data->bomberDraw == NULL) && (data->skelAnime != NULL) && (data->skelAnime->limbCount <= MAX_LIE_JOINTS))
               ? data->skelAnime->limbCount
               : 0;
    words[LIE_INFO] = GetInfo(actor, data, LIE_RESTS, LIE_AT_REST, size);
    for (i = 0; i < size; i++) {
        s16* joint = &data->skelAnime->jointTable[i].x;
        s32 k;

        for (k = 0; k < 3; k++) {
            s32 at = (i * 3) + k;

            if (at & 1) {
                words[LIE_JOINTS + (at / 2)] |= (u16)joint[k];
            } else {
                words[LIE_JOINTS + (at / 2)] = (u32)(u16)joint[k] << 16;
            }
        }
    }
    Link_Send(LINK_LIE, words, LIE_JOINTS + (((size * 3) + 1) / 2));
}

static void SendPieces(Actor* actor, NpcData* data) {
    u32 words[LINK_EVENT];
    s32 size = 2;
    s32 count = 0;
    s32 i;

    words[LIE_KEY] = Link_GetKey(actor);
    for (i = 0; (i < data->pieceCount) && ((size + PIECE_WORDS) <= LINK_EVENT); i++) {
        SeveredPiece* piece = &data->pieces[i];

        words[size] = (piece->limb << 24) | (piece->isHead ? 4 : 0) | (piece->isHalf ? 2 : 0) | (piece->isGone ? 1 : 0);
        words[size + 1] = LINK_PACK(piece->spin, piece->twist);
        words[size + 2] = Link_Word(piece->pos.x);
        words[size + 3] = Link_Word(piece->pos.y);
        words[size + 4] = Link_Word(piece->pos.z);
        size += PIECE_WORDS;
        count++;
    }
    if (data->bomberDraw != NULL) {
        words[size] = 0xFF000000 | (data->isHeadGone ? 1 : 0);
        words[size + 1] = LINK_PACK(data->headSpin, 0);
        words[size + 2] = Link_Word(data->severedNeckPos.x + data->headOffset.x);
        words[size + 3] = Link_Word(data->severedNeckPos.y + data->headOffset.y);
        words[size + 4] = Link_Word(data->severedNeckPos.z + data->headOffset.z);
        size += PIECE_WORDS;
        count++;
    }
    words[LIE_INFO] = GetInfo(actor, data, LIE_PIECES, LIE_AT_REST, count);
    Link_Send(LINK_LIE, words, size);
}

static s32 ArePiecesStill(NpcData* data) {
    s32 i;

    for (i = 0; i < data->pieceCount; i++) {
        if (!data->pieces[i].isGone && ((data->pieces[i].spinSpeed != 0) || data->pieces[i].isHeld)) {
            return false;
        }
    }
    return (data->bomberDraw == NULL) || data->isHeadGone || (data->headReady && (data->headSpinSpeed == 0));
}

static s32 IsSame(const Vec3f* a, const Vec3f* b) {
    return (fabsf(a->x - b->x) + fabsf(a->y - b->y) + fabsf(a->z - b->z)) < 0.05f;
}

static void Watch(PlayState* play, Actor* actor, NpcData* data) {
    Vec3f pos = data->isCut ? data->cutPos[0] : actor->world.pos;
    s32 isFalling = Guard_IsFalling(actor);
    s32 isStill;

    if (data->isCut) {
        pos.x += data->cutPos[1].x + (data->cutAngle[0] * 0.01f); // Anything that changes along with it
        pos.y += data->cutPos[1].y + (data->cutAngle[1] * 0.01f);
        pos.z += data->cutPos[1].z;
    }
    if (!data->lieIsWatched) {
        data->lieIsWatched = true;
        data->liePos = pos;
        data->lieRot = actor->shape.rot;
    }
    isStill = !isFalling && IsSame(&pos, &data->liePos) && (actor->shape.rot.x == data->lieRot.x) &&
              (actor->shape.rot.y == data->lieRot.y) && (actor->shape.rot.z == data->lieRot.z) && (data->timer >= 20);
    if (data->isEaten || (data->gibTimer != 0)) {
        // Nothing that can lie anywhere
    } else if (!isStill) {
        data->lieStill = 0;
        data->lieIsSent = false;
        if (((play->gameplayFrames + (Link_GetKey(actor) >> 4)) & 1) != 0) {
            SendLie(actor, data, false);
        }
    } else if (!data->lieIsSent && (++data->lieStill >= REST_TICKS)) {
        SendLie(actor, data, true);
        data->lieIsSent = true;
    }
    data->liePos = pos;
    data->lieRot = actor->shape.rot;

    if ((data->pieceCount == 0) && (data->bomberDraw == NULL)) {
        return;
    }
    if (!ArePiecesStill(data)) {
        data->lieArePiecesSent = false;
    } else if ((data->lieArePiecesSent <= PIECES_AGAIN) && (data->severRequest == SEVER_NONE)) {
        if ((data->lieArePiecesSent == 0) || (data->lieArePiecesSent == PIECES_AGAIN)) {
            SendPieces(actor, data);
        }
        data->lieArePiecesSent++;
    }
}

// What is off here and not among the limbs that are known. Returns false if there is nothing like that.
static s32 GetMore(NpcData* data, const u32* known, u32* more) {
    s32 i;

    more[0] = more[1] = 0;
    for (i = 0; i < data->pieceCount; i++) {
        s32 limb = data->pieces[i].limb;

        if (!data->pieces[i].isHalf && (limb < 64) && !((known[limb / 32] >> (limb % 32)) & 1)) {
            more[limb / 32] |= 1U << (limb % 32);
        }
    }
    return (more[0] | more[1]) != 0;
}

static void Ask(Actor* actor, NpcData* data, u32* words) {
    if (data->lieAsked < MAX_ASKED) {
        data->lieAsked++;
        words[LIE_KEY] = Link_GetKey(actor);
        words[LIE_INFO] = GetInfo(actor, data, LIE_MORE_PIECES, 0, 0);
        Link_Send(LINK_LIE, words, 4);
    }
}

// Explosions and bullets may move loose limbs in one game and miss them in another. Then ours have to go back to theirs.
static void WatchTheirs(PlayState* play, Actor* actor, NpcData* data) {
    static const u32 sNone[2] = { 0, 0 };
    u32 words[4];

    if ((data->lieOwner == 0) && IsNew(play) && (((play->gameplayFrames - sArrival) % 30) == 29)) {
        words[LIE_KEY] = Link_GetKey(actor);
        words[LIE_INFO] = (u32)LIE_WHERE << 24;
        Link_Send(LINK_LIE, words, 2);
    }

    if ((data->pieceCount == 0) && (data->bomberDraw == NULL)) {
        return;
    }
    if (!ArePiecesStill(data)) {
        data->lieWait = 1;
    } else if ((data->lieWait != 0) && (++data->lieWait > ASK_AFTER)) {
        data->lieWait = 0;
        GetMore(data, sNone, &words[2]);
        Ask(actor, data, words);
    }
}

// The ground below a point, or BGCHECK_Y_MIN. It may be a bit different here, and nothing may ever hang above it.
static f32 GetGround(PlayState* play, const Vec3f* pos) {
    CollisionPoly* poly;
    Vec3f above = *pos;
    f32 floorY;

    above.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
    if (floorY < (pos->y - 25.0f)) {
        f32 higher;

        above.y += 50.0f; // A hole that isn't there in this game
        higher = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
        floorY = MAX(floorY, higher);
    }
    return floorY;
}

static s16 TurnTo(s16 from, s16 to, f32 part) {
    return from + (s16)((s16)(to - from) * part);
}

static void MoveTo(Vec3f* pos, const Vec3f* to, f32 part) {
    pos->x += (to->x - pos->x) * part;
    pos->y += (to->y - pos->y) * part;
    pos->z += (to->z - pos->z) * part;
}

static void Settle(Lie* lie) {
    Actor* actor = lie->actor;
    NpcData* data = GetNpcData(actor);
    f32 part = 1.0f / lie->ticks;
    s32 i;

    MoveTo(&actor->world.pos, &lie->pos, part);
    actor->prevPos = actor->world.pos;
    actor->speed = actor->velocity.x = actor->velocity.y = actor->velocity.z = 0.0f;
    actor->floorHeight = lie->pos.y;
    actor->bgCheckFlags |= BGCHECKFLAG_GROUND;
    data->isPushed = false;
    data->twitch = 0.0f;
    data->headRoll = TurnTo(data->headRoll, lie->headRoll, part);
    data->baseRot.y = TurnTo(data->baseRot.y, lie->yaw, part);
    if (data->bomberDraw != NULL) {
        actor->shape.rot.x = lie->rot.x;
        actor->shape.rot.z = lie->rot.z;
    } else if (lie->isRagdoll) {
        actor->shape.rot.y = data->baseRot.y;
    } else {
        data->fallAngle += (s32)((lie->fallAngle - data->fallAngle) * part);
        data->fallSpeed = 0;
    }
    if (data->skelAnime != NULL) {
        for (i = 0; i < lie->jointCount; i++) {
            Vec3s* joint = &data->skelAnime->jointTable[i];

            joint->x = TurnTo(joint->x, lie->joints[i].x, part);
            joint->y = TurnTo(joint->y, lie->joints[i].y, part);
            joint->z = TurnTo(joint->z, lie->joints[i].z, part);
        }
    }
    if (--lie->ticks <= 0) {
        lie->actor = NULL;
    }
}

static void SettlePiece(PlayState* play, LiePiece* lie) {
    NpcData* data = GetNpcData(lie->actor);
    f32 part = 1.0f / lie->ticks;
    Vec3f pos;

    if (lie->piece < 0) {
        pos.x = data->severedNeckPos.x + data->headOffset.x;
        pos.y = data->severedNeckPos.y + data->headOffset.y;
        pos.z = data->severedNeckPos.z + data->headOffset.z;
        MoveTo(&pos, &lie->pos, part);
        data->headOffset.x = pos.x - data->severedNeckPos.x;
        data->headOffset.y = pos.y - data->severedNeckPos.y;
        data->headOffset.z = pos.z - data->severedNeckPos.z;
        data->headSpin = TurnTo(data->headSpin, lie->spin, part);
        data->headSpinSpeed = 0;
    } else if ((lie->piece < data->pieceCount) && !data->pieces[lie->piece].isHeld) {
        SeveredPiece* piece = &data->pieces[lie->piece];

        MoveTo(&piece->pos, &lie->pos, part);
        piece->spin = TurnTo(piece->spin, lie->spin, part);
        piece->twist = TurnTo(piece->twist, lie->twist, part);
        piece->spinSpeed = piece->twistSpeed = 0;
        piece->velocity.x = piece->velocity.y = piece->velocity.z = 0.0f;
        piece->hasLanded = true;
    }
    if (--lie->ticks <= 0) {
        lie->actor = NULL;
    }
}

static s32 IsStillHere(PlayState* play, Actor* actor, u32 key) {
    Actor* other;

    for (other = play->actorCtx.actorLists[ACTORCAT_NPC].first; other != NULL; other = other->next) {
        if (other == actor) {
            return IsLying(actor, GetNpcData(actor)) && (Link_GetKey(actor) == key);
        }
    }
    return Link_FindActor(play, key) == actor;
}

void CorpseLink_Update(PlayState* play) {
    static PlayState* sLastPlay;
    static u32 sLastFrame;
    Actor* actor;
    s32 i;

    if ((sLastPlay != play) || (play->gameplayFrames < sLastFrame)) {
        sArrival = 0;
        bzero(sLies, sizeof(sLies));
        bzero(sPieces, sizeof(sPieces));
        bzero(sUnknown, sizeof(sUnknown));
        sLastPlay = play;
    }
    sLastFrame = play->gameplayFrames;
    for (i = 0; i < ARRAY_COUNT(sLies); i++) {
        if (sLies[i].actor != NULL) {
            if (IsStillHere(play, sLies[i].actor, sLies[i].key)) {
                Settle(&sLies[i]);
            } else {
                sLies[i].actor = NULL;
            }
        }
    }
    for (i = 0; i < ARRAY_COUNT(sPieces); i++) {
        if (sPieces[i].actor != NULL) {
            if (IsStillHere(play, sPieces[i].actor, sPieces[i].key)) {
                SettlePiece(play, &sPieces[i]);
            } else {
                sPieces[i].actor = NULL;
            }
        }
    }
    for (i = 0; i < ACTORCAT_MAX; i++) {
        if (i == ACTORCAT_PLAYER) {
            continue;
        }
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            NpcData* data = GetNpcData(actor);

            if (!IsLying(actor, data)) {
                continue;
            }
            if (data->isEaten && !data->lieIsGone) {
                // Shot to pieces or eaten, whoever he belongs to
                CorpseLink_Touch(data);
                SendLie(actor, data, true);
                data->lieIsGone = true;
            }
            if (IsOurs(play, data)) {
                Watch(play, actor, data);
            } else {
                WatchTheirs(play, actor, data);
            }
        }
    }
}

// How long it takes, so that nothing jumps
static s16 GetTicks(const Vec3f* from, const Vec3f* to) {
    return CLAMP((s32)(Math_Vec3f_DistXYZ(from, to) / 7.0f), SETTLE_TICKS, 24);
}

static Lie* NewLie(Actor* actor) {
    Lie* lie = NULL;
    s32 i;

    for (i = 0; i < MAX_LIES; i++) {
        if (sLies[i].actor == actor) {
            return &sLies[i];
        }
        if ((lie == NULL) || ((lie->actor != NULL) && ((sLies[i].actor == NULL) || (sLies[i].ticks < lie->ticks)))) {
            lie = &sLies[i];
        }
    }
    if (lie->actor != NULL) {
        lie->ticks = 1; // Too many at once. The one who is the closest gets there right away.
        Settle(lie);
    }
    return lie;
}

static void TakeOff(Actor* actor, NpcData* data, s32 limb) {
    data->lieSever[limb / 32] |= 1U << (limb % 32);
    actor->flags |= ACTOR_FLAG_DRAW_CULLING_DISABLED; // That happens while they are drawn.
}

// What a shot or an explosion takes off is up to chance, and every game decides that for itself. In the end everything that
// is off somewhere is off everywhere.
static void TellMore(Actor* actor, NpcData* data, const u32* known) {
    u32 words[4];

    if (GetMore(data, known, &words[2])) {
        Ask(actor, data, words);
    }
}

static void OnMorePieces(Actor* actor, NpcData* data, const u32* words) {
    s32 limb;
    s32 i;

    data->lieArePiecesSent = 0;
    for (limb = 0; limb < 64; limb++) {
        if (!((words[2 + (limb / 32)] >> (limb % 32)) & 1)) {
            continue;
        }
        for (i = 0; (i < data->pieceCount) && (data->pieces[i].limb != limb); i++) {}
        if (i == data->pieceCount) {
            TakeOff(actor, data, limb);
        }
    }
}

static void OnPieces(PlayState* play, Actor* actor, NpcData* data, u32* words, s32 size) {
    u32 known[2] = { 0, 0 };
    s32 at;
    s32 i;
    s32 k;

    data->lieWait = 0;

    for (at = 2; (at + PIECE_WORDS) <= size; at += PIECE_WORDS) {
        s32 limb = words[at] >> 24;
        s32 isHalf = (words[at] & 2) != 0;
        s32 which = -1;
        LiePiece* lie = NULL;
        Vec3f pos;
        Vec3f now;
        f32 height;
        f32 ground;

        pos.x = Link_Float(words[at + 2]);
        pos.y = Link_Float(words[at + 3]);
        pos.z = Link_Float(words[at + 4]);
        if (limb == 0xFF) {
            if ((data->bomberDraw == NULL) || !data->headReady) {
                continue;
            }
            data->isHeadGone |= words[at] & 1;
            now.x = data->severedNeckPos.x + data->headOffset.x;
            now.y = data->severedNeckPos.y + data->headOffset.y;
            now.z = data->severedNeckPos.z + data->headOffset.z;
            height = 6.0f;
        } else {
            for (i = 0; i < data->pieceCount; i++) {
                if ((data->pieces[i].limb == limb) && (data->pieces[i].isHalf == isHalf)) {
                    which = i;
                }
            }
            if ((limb < 64) && !isHalf) {
                known[limb / 32] |= 1U << (limb % 32);
            }
            if (which < 0) {
                if ((limb < 64) && !isHalf) {
                    TakeOff(actor, data, limb);
                }
                continue;
            }
            data->pieces[which].isGone |= words[at] & 1;
            data->pieces[which].isHead = (words[at] & 4) != 0;
            now = data->pieces[which].pos;
            height = isHalf ? CLAMP(data->dimRadius * 0.3f, 4.0f, 14.0f) : 4.0f;
        }
        ground = GetGround(play, &pos);
        if (ground <= BGCHECK_Y_MIN) {
            continue;
        }
        if (fabsf((ground + height) - pos.y) > 3.0f) {
            pos.y = ground + height;
        }
        for (k = 0; k < ARRAY_COUNT(sPieces); k++) {
            if ((sPieces[k].actor == actor) && (sPieces[k].piece == which)) {
                lie = &sPieces[k];
                break;
            }
            if ((lie == NULL) && (sPieces[k].actor == NULL)) {
                lie = &sPieces[k];
            }
        }
        if (lie == NULL) {
            lie = &sPieces[0];
            lie->ticks = 1;
            SettlePiece(play, lie);
        }
        lie->actor = actor;
        lie->key = words[LIE_KEY];
        lie->piece = which;
        lie->isHalf = isHalf;
        lie->pos = pos;
        lie->spin = LINK_HIGH(words[at + 1]);
        lie->twist = LINK_LOW(words[at + 1]);
        lie->ticks = GetTicks(&now, &pos);
    }
    TellMore(actor, data, known);
}

static void OnCut(NpcData* data, u32* words, s32 isAtRest) {
    s32 i;

    if (!data->isCut) {
        return;
    }
    for (i = 0; i < 2; i++) {
        f32 part = isAtRest ? 1.0f : 0.5f;

        data->cutPos[i].x += (Link_Float(words[2 + (i * 4)]) - data->cutPos[i].x) * part;
        data->cutPos[i].z += (Link_Float(words[4 + (i * 4)]) - data->cutPos[i].z) * part; // The height follows by itself.
    }
    data->cutYaw = LINK_LOW(words[5]);
}

static void OnMove(PlayState* play, Actor* actor, NpcData* data, u32* words, s32 flags) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f shift;
    Vec3f velocity;
    f32 twitch = CLAMP(Link_Float(words[LIE_TWITCH]), 0.0f, 1.0f);
    f32 dist;

    shift.x = Link_Float(words[LIE_X]) - actor->world.pos.x;
    shift.y = Link_Float(words[LIE_Y]) - actor->world.pos.y;
    shift.z = Link_Float(words[LIE_Z]) - actor->world.pos.z;
    dist = sqrtf(SQ(shift.x) + SQ(shift.z));
    velocity.x = CLAMP(Link_Float(words[LIE_VX]), -40.0f, 40.0f);
    velocity.y = CLAMP(Link_Float(words[LIE_VY]), -40.0f, 40.0f);
    velocity.z = CLAMP(Link_Float(words[LIE_VZ]), -40.0f, 40.0f);
    if (data->isRagdoll) {
        if (!(flags & LIE_RAGDOLL)) {
            return;
        }
        if (!Guard_IsFalling(actor) && (data->timer > 20)) {
            Guard_PushRagdoll(play, actor, data, &actor->world.pos, &zero);
        } else if ((dist < 4.0f) && (fabsf(shift.y) < 8.0f)) {
            return; // Close enough
        }
        Math_Vec3f_Scale(&shift, 0.5f);
        Guard_ThrowRagdoll(actor, &shift, &velocity);
        return;
    }
    if (flags & LIE_RAGDOLL) {
        return; // It can't fall like that here. Where it ends up comes later.
    }
    if (dist > 250.0f) {
        actor->world.pos.x += shift.x;
        actor->world.pos.y += shift.y;
        actor->world.pos.z += shift.z;
    } else {
        actor->world.pos.x += shift.x * 0.5f;
        actor->world.pos.z += shift.z * 0.5f;
        if ((shift.y > 2.0f) || (shift.y < -12.0f)) {
            actor->world.pos.y += shift.y * 0.5f;
        }
    }
    actor->prevPos = actor->world.pos;
    actor->world.rot.y = LINK_HIGH(words[LIE_YAWS]);
    data->baseRot.y = LINK_LOW(words[LIE_YAWS]);
    actor->speed = CLAMP(Link_Float(words[LIE_SPEED]), 0.0f, 40.0f);
    if ((velocity.y > 0.0f) || (fabsf(shift.y) > 2.0f)) {
        actor->velocity.y = velocity.y;
    }
    if (flags & LIE_PUSHED) {
        data->isPushed = true;
        actor->gravity = -1.5f;
        actor->terminalVelocity = -20.0f;
        if (twitch > (data->twitch + 0.2f)) {
            data->twitch = twitch;
            data->limp = MIN(data->limp, 0.62f);
        }
    }
}

static void OnRest(PlayState* play, Actor* actor, NpcData* data, u32* words, s32 size, s32 flags) {
    s32 count = words[LIE_INFO] & 0xFF;
    Lie* lie;
    Vec3f pos;
    f32 ground;
    s32 i;
    s32 k;

    if (size < (LIE_JOINTS + (((count * 3) + 1) / 2))) {
        return;
    }
    pos.x = Link_Float(words[LIE_X]);
    pos.y = Link_Float(words[LIE_Y]);
    pos.z = Link_Float(words[LIE_Z]);
    ground = GetGround(play, &pos);
    if (ground <= BGCHECK_Y_MIN) {
        return; // Nothing to lie on here
    }
    if (fabsf(ground - pos.y) > 1.0f) {
        pos.y = ground;
    }
    Guard_StopRagdoll(actor);
    if (data->bomberDraw == NULL) {
        if (flags & LIE_RAGDOLL) {
            data->isRagdoll = true;
            actor->shape.rot.x = actor->shape.rot.z = 0;
            actor->shape.yOffset = 0.0f;
        } else {
            data->isRagdoll = false;
            data->deathType = words[LIE_INFO] >> 28;
        }
        data->hasLanded = true;
        data->timer = MAX(data->timer, 20);
    }
    lie = NewLie(actor);
    lie->actor = actor;
    lie->key = words[LIE_KEY];
    lie->pos = pos;
    lie->isRagdoll = (flags & LIE_RAGDOLL) != 0;
    lie->yaw = LINK_LOW(words[LIE_YAWS]);
    lie->fallAngle = LINK_HIGH(words[LIE_ANGLES]);
    lie->headRoll = LINK_LOW(words[LIE_ANGLES]);
    lie->rot.x = LINK_HIGH(words[LIE_ROT]);
    lie->rot.y = lie->yaw;
    lie->rot.z = LINK_LOW(words[LIE_ROT]);
    lie->jointCount = ((data->skelAnime != NULL) && (data->bomberDraw == NULL) && (data->skelAnime->limbCount == count) &&
                       (count <= MAX_LIE_JOINTS))
                          ? count
                          : 0;
    for (i = 0; i < lie->jointCount; i++) {
        for (k = 0; k < 3; k++) {
            s32 at = (i * 3) + k;
            u32 word = words[LIE_JOINTS + (at / 2)];

            (&lie->joints[i].x)[k] = (at & 1) ? LINK_LOW(word) : LINK_HIGH(word);
        }
    }
    lie->ticks = GetTicks(&actor->world.pos, &pos);
}

static void AskWho(u32 key) {
    u32 words[2];
    s32 i;

    for (i = 0; (i < MAX_UNKNOWN) && (sUnknown[i].key != 0) && (sUnknown[i].key != key); i++) {}
    if ((i == MAX_UNKNOWN) || (sUnknown[i].asked >= 3)) {
        return;
    }
    sUnknown[i].key = key;
    sUnknown[i].asked++;
    words[LIE_KEY] = key;
    words[LIE_INFO] = (u32)LIE_WHO << 24;
    Link_SendTo(gLinkPeer, LINK_LIE, words, 2);
}

void CorpseLink_OnLink(PlayState* play, u32* words, s32 size) {
    Actor* actor;
    NpcData* data;
    LieKind kind;
    s32 flags;
    s32 touch;
    s8 more;

    if (size < 2) {
        return;
    }
    actor = Link_FindActor(play, words[LIE_KEY]);
    if ((actor != NULL) && (actor->category == ACTORCAT_PLAYER)) {
        return;
    }
    kind = (words[LIE_INFO] >> 24) & 0xF;
    flags = (words[LIE_INFO] >> 16) & 0xFF;
    if ((actor == NULL) || !IsLying(actor, GetNpcData(actor))) {
        if ((kind == LIE_RESTS) || ((kind == LIE_CUT) && (flags & LIE_AT_REST))) {
            AskWho(words[LIE_KEY]);
        }
        return;
    }
    data = GetNpcData(actor);
    if ((kind == LIE_WHERE) || (kind == LIE_WHO)) {
        if (((data->lieOwner == 0) || (data->lieOwner == (gLinkPeer + 1))) && !IsNew(play)) {
            data->lieOwner = Link_GetUs() + 1; // We were here first.
        }
        if ((kind == LIE_WHO) || ((data->lieOwner != 0) && IsOurs(play, data))) {
            if (kind == LIE_WHO) {
                Link_TellPerson(actor, gLinkPeer);
            }
            CorpseLink_TellAgain(data);
        }
        return;
    }
    touch = (words[LIE_INFO] >> 8) & 0xFF;
    if (kind == LIE_MORE_PIECES) {
        if ((size == 4) && IsOurs(play, data)) {
            OnMorePieces(actor, data, words);
        }
        return;
    }
    more = (s8)(touch - data->lieTouch);
    // Both may have hit him at the same time. Then the first player decides.
    if ((data->lieOwner != (gLinkPeer + 1)) && (data->lieOwner != 0) &&
        ((more < 0) || ((more == 0) && (data->lieOwner < (gLinkPeer + 1)) &&
                        ((data->lieOwner == (Link_GetUs() + 1)) || (Link_GetFriend(data->lieOwner - 1) != NULL))))) {
        return;
    }
    if (more < 0) {
        return; // From before we touched him
    }
    if (data->lieOwner != (gLinkPeer + 1)) {
        data->lieWait = 1; // Does he know what came off here?
    }
    data->lieOwner = gLinkPeer + 1;
    data->lieTouch = touch;
    data->lieArePiecesSent = 0; // For when it's up to us again
    if (flags & LIE_GONE) {
        data->lieIsGone = true;
        if (!data->isEaten && (data->gibTimer == 0)) {
            data->isEaten = true;
            actor->shape.shadowDraw = NULL;
        }
        if (kind != LIE_PIECES) {
            return;
        }
    }
    if ((kind == LIE_MOVES) && (size == LIE_MOVE_WORDS) && (data->bomberDraw == NULL) && !data->isCut) {
        OnMove(play, actor, data, words, flags);
    } else if ((kind == LIE_MOVES) && (size == LIE_MOVE_WORDS) && (data->bomberDraw != NULL)) {
        OnMove(play, actor, data, words, flags & ~LIE_RAGDOLL);
    } else if ((kind == LIE_RESTS) && (size >= LIE_JOINTS) && !data->isCut && !data->isEaten) {
        OnRest(play, actor, data, words, size, flags);
    } else if ((kind == LIE_CUT) && (size == 10)) {
        OnCut(data, words, (flags & LIE_AT_REST) != 0);
    } else if (kind == LIE_PIECES) {
        OnPieces(play, actor, data, words, size);
    }
}
