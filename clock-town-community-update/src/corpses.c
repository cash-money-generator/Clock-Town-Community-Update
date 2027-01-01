#include "flesh.h"
#include "base.h"
#include "brawl.h"
#include "corpses.h"
#include "link.h"

// Dead people keep reacting: bullets make them jerk and bleed until there is nothing left of them, and the bat knocks them
// around.

#define MAX_CORPSES 64
#define BODY_POINTS 5      // Balls along the body, which is what can be hit
#define BULLETS_TO_GIB 15.0f // Of the AK, half a magazine
#define PELLET_BULLETS 1.2f
#define BAT_REACH 62.0f
#define HEAD_RADIUS 14.0f // Of a loose one
#define LIMB_RADIUS 10.0f
#define BULLETS_TO_BURST 3.0f // For something loose
#define BULLETS_TO_SEVER 3.0f

static Actor* sCorpses[MAX_CORPSES];
static s32 sCorpseCount;
static s32 sIsListed; // Only true during the update in which the list was made, so it never has anyone who is gone
static s32 sHasSwungAt;
static f32 sLastSwingFrame;

static Actor* sLoose[MAX_CORPSES]; // Everyone who has lost something. That can be shot as well.
static s32 sLooseCount;

static NpcData* GetBodyData(Actor* actor) {
    NpcData* data = Vest_GetBody(actor); // Another player

    return (data != NULL) ? data : GetNpcData(actor);
}

static s32 IsBomber(NpcData* data) {
    return data->bomberDraw != NULL;
}

static s32 IsCorpse(Actor* actor, NpcData* data) {
    if ((data == NULL) || (actor->init != NULL) || (actor->update == NULL) || (actor->draw == NULL) || data->isEaten ||
        (data->gibTimer != 0)) {
        return false;
    }
    if (IsBomber(data)) {
        return data->headReady && (data->timer >= 30); // Once he lies down
    }
    return (data->state == NPC_STATE_DYING) && (data->timer >= 10);
}

static void List(Actor* actor) {
    NpcData* data = GetBodyData(actor);

    if ((data == NULL) || (actor->init != NULL) || (actor->update == NULL)) {
        return;
    }
    if ((sCorpseCount < MAX_CORPSES) && IsCorpse(actor, data)) {
        sCorpses[sCorpseCount++] = actor;
    }
    if ((sLooseCount < MAX_CORPSES) && ((data->pieceCount > 0) || (IsBomber(data) && data->headReady))) {
        sLoose[sLooseCount++] = actor;
    }
}

static void ListCorpses(PlayState* play) {
    s32 category;
    s32 i;

    sIsListed = true;
    sCorpseCount = sLooseCount = 0;
    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_GetFriend(i);

        if ((friend != NULL) && (Vest_GetBody(&friend->actor) != NULL)) {
            List(&friend->actor);
        }
    }
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            List(actor);
        }
    }
}

// From one end of the body to the other. When it was drawn, that is where its joints really are.
static void GetBodyPoints(PlayState* play, Actor* actor, NpcData* data, Vec3f* points) {
    Vec3f from;
    Vec3f to;
    s32 i;

    if ((data->bodyFrame != 0) && ((play->gameplayFrames - data->bodyFrame) <= 3)) {
        from = data->bodyEnds[0];
        to = data->bodyEnds[1];
    } else {
        Vec3f up = { 0.0f, 1.0f, 0.0f };
        f32 length = data->isRagdoll ? 0.0f : IsBomber(data) ? 34.0f : CLAMP(data->dimHeight * 0.8f, 10.0f, 80.0f);

        Matrix_Push();
        Matrix_RotateYS(actor->shape.rot.y, MTXMODE_NEW);
        Matrix_RotateXS(actor->shape.rot.x, MTXMODE_APPLY);
        Matrix_RotateZS(actor->shape.rot.z, MTXMODE_APPLY);
        Matrix_MultVec3f(&up, &to);
        Matrix_Pop();
        from = actor->world.pos;
        from.y += 6.0f;
        to.x = from.x + (to.x * length);
        to.y = from.y + (to.y * length);
        to.z = from.z + (to.z * length);
    }
    for (i = 0; i < BODY_POINTS; i++) {
        f32 k = (f32)i / (BODY_POINTS - 1);

        points[i].x = from.x + ((to.x - from.x) * k);
        points[i].y = from.y + ((to.y - from.y) * k);
        points[i].z = from.z + ((to.z - from.z) * k);
    }
}

static s32 HitsBall(const Vec3f* from, const Vec3f* dir, const Vec3f* center, f32 radius, f32* length) {
    Vec3f to;
    f32 along;
    f32 inside;

    to.x = center->x - from->x;
    to.y = center->y - from->y;
    to.z = center->z - from->z;
    along = (to.x * dir->x) + (to.y * dir->y) + (to.z * dir->z);
    inside = SQ(radius) - (SQ(to.x) + SQ(to.y) + SQ(to.z) - SQ(along));
    if ((along < 0.0f) || (inside < 0.0f)) {
        return false;
    }
    along = MAX(along - sqrtf(inside), 0.0f);
    if (along >= *length) {
        return false;
    }
    *length = along;
    return true;
}

static Vec3f GetBomberHead(NpcData* data) {
    Vec3f pos;

    pos.x = data->severedNeckPos.x + data->headOffset.x;
    pos.y = data->severedNeckPos.y + data->headOffset.y;
    pos.z = data->severedNeckPos.z + data->headOffset.z;
    return pos;
}

s32 Corpse_Trace(PlayState* play, const Vec3f* from, const Vec3f* dir, f32* length, GunHit* hit) {
    s32 isHit = false;
    s32 i;
    s32 k;

    if (!sIsListed) {
        ListCorpses(play);
    }
    for (i = 0; i < sCorpseCount; i++) {
        Actor* actor = sCorpses[i];
        NpcData* data = GetBodyData(actor);
        Vec3f points[BODY_POINTS];
        f32 radius = CLAMP(data->dimRadius * 0.55f, 10.0f, 22.0f);
        s32 isThis = false;

        if (!IsCorpse(actor, data)) {
            continue; // Blown up by the bullet before this one
        }
        GetBodyPoints(play, actor, data, points);
        for (k = 0; k < BODY_POINTS; k++) {
            isThis |= HitsBall(from, dir, &points[k], radius, length);
        }
        for (k = 0; k < data->pieceCount; k++) {
            if (data->pieces[k].isHalf && !data->pieces[k].isGone) {
                isThis |= HitsBall(from, dir, &data->pieces[k].pos, radius + 4.0f, length);
            }
        }
        if (isThis) {
            isHit = true;
            hit->actor = actor;
            hit->piece = PIECE_NONE;
        }
    }
    for (i = 0; i < sLooseCount; i++) {
        Actor* actor = sLoose[i];
        NpcData* data = GetBodyData(actor);

        for (k = 0; k < data->pieceCount; k++) {
            SeveredPiece* piece = &data->pieces[k];

            if (!piece->isHalf && !piece->isGone && !piece->isHeld &&
                HitsBall(from, dir, &piece->pos, piece->isHead ? HEAD_RADIUS : LIMB_RADIUS, length)) {
                isHit = true;
                hit->actor = actor;
                hit->piece = k;
            }
        }
        if (IsBomber(data) && data->headReady && !data->isHeadGone) {
            Vec3f head = GetBomberHead(data);

            if (HitsBall(from, dir, &head, HEAD_RADIUS, length)) {
                isHit = true;
                hit->actor = actor;
                hit->piece = PIECE_HEAD;
            }
        }
    }
    return isHit;
}

// Knocks a body away. The move is per update.
static void Push(PlayState* play, Actor* actor, NpcData* data, Vec3f* point, Vec3f* move) {
    f32 speed = sqrtf(SQ(move->x) + SQ(move->z));
    s32 i;

    CorpseLink_Touch(data);
    if (data->isCut) {
        for (i = 0; i < 2; i++) {
            data->cutPos[i].x += move->x * 0.7f;
            data->cutPos[i].z += move->z * 0.7f;
            if (data->cutHasLanded[i]) {
                data->cutSpeed[i] = -0x200 - (s16)(speed * 0x20); // Rocks a little
                data->cutAngle[i] = 0x3FFF;
            }
        }
        return;
    }

    if (!IsBomber(data) && Guard_PushRagdoll(play, actor, data, point, move)) {
        return;
    }
    if (!IsBomber(data) && !data->hasLanded) {
        return; // Still falling over
    }
    // The limbs jerk up a little and drop again.
    data->limp = MIN(data->limp, 0.62f);
    data->headRoll += (s16)Rand_CenteredFloat(0x1800);
    data->twitch = MIN(data->twitch + 0.45f + (speed * 0.06f), 1.0f);
    data->isPushed = true;
    actor->gravity = -1.5f;
    actor->terminalVelocity = -20.0f;
    actor->world.rot.y = Math_Atan2S_XY(move->z, move->x);
    actor->speed = CLAMP(actor->speed + speed, 0.0f, 9.0f);
    actor->velocity.y = move->y;
}

// How far it is lifted at the moment, from 0 to 1 and with some swinging
f32 Corpse_GetTwitch(NpcData* data) {
    return data->twitch * Math_SinF(data->twitch * 9.0f);
}

// The limbs fly off the next time it is drawn, and then the rest goes.
static void TearApart(Actor* actor, NpcData* data) {
    if (Dismember_IsEnabled()) {
        data->severRequest = SEVER_ALL;
    }
    data->gibTimer = 3;
    actor->shape.shadowDraw = NULL;
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
}

static void Gib(PlayState* play, Actor* actor, NpcData* data, Vec3f* points) {
    Vec3f middle = points[BODY_POINTS / 2];
    s32 i;

    middle.y += 6.0f;
    if (IsBomber(data)) {
        data->isEaten = true;
        actor->shape.shadowDraw = NULL;
        Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
    } else {
        TearApart(actor, data);
    }
    for (i = 0; i < data->pieceCount; i++) {
        if (data->pieces[i].isHalf) {
            data->pieces[i].isGone = true;
            if (data->canBleed) {
                Splatter_ChunksOf(actor, &data->pieces[i].pos, 6, 9.0f);
            }
        }
    }
    if (IsBomber(data) || data->canBleed) {
        Blood_SpawnHit(play, &middle);
        Splatter_Spray(&middle, 32, 15.0f, 13.0f, 11.0f);
        Splatter_Spray(&middle, 18, 7.0f, 8.0f, 14.0f);
        Splatter_ChunksOf(actor, &middle, 16, 11.0f);
        Splatter_Pool(play, &middle, 45.0f);
    }
}

// What a bullet did, for the other games. The blood is passed on by itself.
typedef enum { BODY_SEVER, BODY_PIECE, BODY_HEAD, BODY_THROW, BODY_SMASH } BodyPart;

static void Tell(PlayState* play, Actor* actor, BodyPart part, s32 which, s32 what, const Vec3f* velocity, u32 seed) {
    u32 words[6];
    s32 owner = 0xFF; // Not a player
    s32 i;

    if (!Link_CanSend()) {
        return;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if ((Link_GetFriend(i) != NULL) && (actor == &Link_GetFriend(i)->actor)) {
            owner = i;
        }
    }
    words[0] = ((u32)part << 24) | (owner << 16) | ((which & 0xFF) << 8) | (what & 0xFF);
    words[1] = (owner == 0xFF) ? Link_GetKey(actor) : 0;
    words[2] = Link_Word(velocity->x);
    words[3] = Link_Word(velocity->y);
    words[4] = Link_Word(velocity->z);
    words[5] = seed;
    Link_Send(LINK_BODY, words, 6);
}

// Where he flies from, and how
void Corpse_TellThrow(Actor* actor) {
    u32 words[6];

    CorpseLink_Touch(GetNpcData(actor));
    if (!Link_CanSend()) {
        return;
    }
    words[0] = ((u32)BODY_THROW << 24) | (0xFF << 16) | GetNpcData(actor)->bounces;
    words[1] = Link_GetKey(actor);
    words[2] = LINK_PACK((s16)actor->world.pos.x, (s16)actor->world.pos.y);
    words[3] = LINK_PACK((s16)actor->world.pos.z, actor->world.rot.y);
    words[4] = Link_Word(actor->speed);
    words[5] = Link_Word(actor->velocity.y);
    Link_Send(LINK_BODY, words, 6);
}

// Nothing is left of him. A bullet doesn't shake the ground like a kick does.
static void TellSmash(Actor* actor, s32 isShot) {
    u32 words[6];

    if (!Link_CanSend()) {
        return;
    }
    words[0] = ((u32)BODY_SMASH << 24) | (0xFF << 16) | isShot;
    words[1] = Link_GetKey(actor);
    words[2] = LINK_PACK((s16)actor->world.pos.x, (s16)actor->world.pos.y);
    words[3] = LINK_PACK((s16)actor->world.pos.z, 0);
    words[4] = words[5] = 0;
    Link_Send(LINK_BODY, words, 6);
}

s32 Corpse_Smash(PlayState* play, Actor* actor) {
    static const Vec3f sNone = { 0.0f, 0.0f, 0.0f };
    s32 isPlayer = Vest_GetBody(actor) != NULL;
    NpcData* data;
    Vec3f points[BODY_POINTS];

    if (!isPlayer && (actor->category != ACTORCAT_NPC)) {
        return false;
    }
    data = GetBodyData(actor);
    if ((data == NULL) || (data->state != NPC_STATE_DYING) || data->isEaten || (data->gibTimer != 0) ||
        (actor->draw == NULL) || IsBomber(data)) {
        return false;
    }
    GetBodyPoints(play, actor, data, points);
    Gib(play, actor, data, points);
    if (isPlayer) {
        data->linkSeed = Rand_Next() | 0x10000;
        Tell(play, actor, BODY_SEVER, 0, SEVER_ALL, &sNone, data->linkSeed);
    } else {
        TellSmash(actor, false);
    }
    return true;
}

static void MovePiece(SeveredPiece* piece, const Vec3f* velocity) {
    piece->velocity = *velocity;
    piece->spinSpeed = 0x1400;
    piece->isKicked = true;
}

static void MoveHead(NpcData* data, const Vec3f* velocity) {
    data->headVelocity = *velocity;
    data->headSpinSpeed = 0x1400;
    data->headIsKicked = true;
}

// A loose head, arm or leg jumps away, and bursts when it had enough.
static void ShootPiece(PlayState* play, GunHit* hit) {
    Actor* actor = hit->actor;
    NpcData* data = GetBodyData(actor);
    SeveredPiece* piece = NULL;
    f32 power = hit->isHeavy ? 1.0f : hit->isShotgun ? (hit->count * 0.34f) : (1.01f / BULLETS_TO_BURST);
    Vec3f velocity;
    Vec3f pos;
    s32 isWood = Flesh_GetType(actor) == FLESH_WOOD;
    s32 canBleed;
    s32 isGone;

    if (hit->piece == PIECE_HEAD) {
        if ((data == NULL) || data->isHeadGone) {
            return;
        }
        pos = GetBomberHead(data);
        isGone = (data->headDamage += power) >= 1.0f;
        canBleed = true;
    } else {
        if ((data == NULL) || (hit->piece >= data->pieceCount) || data->pieces[hit->piece].isGone) {
            return;
        }
        piece = &data->pieces[hit->piece];
        pos = piece->pos;
        isGone = (piece->damage += power) >= 1.0f;
        canBleed = data->canBleed && (data->charred < 0.5f);
    }
    if (canBleed) {
        Blood_SpawnHit(play, &hit->pos);
        Splatter_Exit(play, &hit->pos, &hit->dir, isGone ? 0.6f : 0.25f, isWood);
    }
    velocity.x = (hit->dir.x * 5.5f) + Rand_CenteredFloat(2.0f);
    velocity.y = 5.0f + (Rand_ZeroOne() * 2.5f);
    velocity.z = (hit->dir.z * 5.5f) + Rand_CenteredFloat(2.0f);
    if (isGone) {
        if (piece != NULL) {
            piece->isGone = true;
        } else {
            data->isHeadGone = true;
        }
        if (canBleed) {
            Splatter_Spray(&pos, 14, 8.0f, 8.0f, 9.0f);
        }
        Splatter_ChunksOf(actor, &pos, 7, 8.0f);
        Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
    } else {
        if (piece != NULL) {
            MovePiece(piece, &velocity);
        } else {
            MoveHead(data, &velocity);
        }
        Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);
    }
    Tell(play, actor, (piece != NULL) ? BODY_PIECE : BODY_HEAD, (piece != NULL) ? piece->limb : 0, isGone, &velocity, 0);
}

// Whether the part of a dead player that was hit comes off
static SeverRequest ChoosePart(NpcData* data, GunHit* hit, f32 before) {
    s32 isStrong = hit->isHeavy || (hit->isShotgun && (hit->count >= 4));

    if ((data->severRequest != SEVER_NONE) || !Dismember_IsEnabled() ||
        (!isStrong && ((s32)(before / BULLETS_TO_SEVER) == (s32)(data->corpseDamage / BULLETS_TO_SEVER)))) {
        return SEVER_NONE;
    }
    return isStrong ? SEVER_NEAR_BURST : SEVER_NEAR;
}

void Corpse_OnLink(PlayState* play, u32* words) {
    s32 owner = (words[0] >> 16) & 0xFF;
    s32 limb = (words[0] >> 8) & 0xFF;
    s32 what = words[0] & 0xFF;
    BodyPart part = words[0] >> 24;
    Actor* actor = (owner == 0xFF) ? Link_FindActor(play, words[1])
                                   : ((owner < LINK_PEERS) ? Vest_GetBodyOf(play, owner) : NULL);
    NpcData* data = (actor != NULL) ? GetBodyData(actor) : NULL;
    Vec3f velocity;
    s32 i;

    if (data == NULL) {
        return;
    }
    if (part == BODY_THROW) {
        if ((owner == 0xFF) && (actor->category == ACTORCAT_NPC) && (data->state == NPC_STATE_DYING)) {
            actor->world.pos.x = LINK_HIGH(words[2]);
            actor->world.pos.y = LINK_LOW(words[2]);
            actor->world.pos.z = LINK_HIGH(words[3]);
            CorpseLink_Touch(data);
            Reactions_ThrowBody(play, actor, LINK_LOW(words[3]), CLAMP(Link_Float(words[4]), 0.0f, 20.0f),
                                CLAMP(Link_Float(words[5]), -20.0f, 20.0f));
            if (what > 0) {
                Reactions_SetBounces(actor);
            }
        }
        return;
    }
    if (part == BODY_SMASH) {
        if ((owner == 0xFF) && (actor->category == ACTORCAT_NPC) &&
            ((data->state == NPC_STATE_DOWNED) || (data->state == NPC_STATE_EXECUTED))) {
            Reactions_DieAs(play, GET_PLAYER(play), actor, DEATH_BLOWN_AWAY);
        }
        // Which pieces come off and the blood are told in the usual way.
        if ((owner == 0xFF) && (actor->category == ACTORCAT_NPC) && (data->state == NPC_STATE_DYING) && !data->isEaten &&
            (data->gibTimer == 0) && !IsBomber(data)) {
            actor->world.pos.x = LINK_HIGH(words[2]);
            actor->world.pos.y = LINK_LOW(words[2]);
            actor->world.pos.z = LINK_HIGH(words[3]);
            for (i = 0; i < data->pieceCount; i++) {
                data->pieces[i].isGone |= data->pieces[i].isHalf;
            }
            TearApart(actor, data);
            data->linkSever = data->severRequest; // It isn't sent back.
            if (!what) {
                Brawl_ShowImpact(play, actor, &actor->world.pos, true);
            }
        }
        return;
    }
    velocity.x = CLAMP(Link_Float(words[2]), -20.0f, 20.0f);
    velocity.y = CLAMP(Link_Float(words[3]), -20.0f, 20.0f);
    velocity.z = CLAMP(Link_Float(words[4]), -20.0f, 20.0f);
    if (part == BODY_SEVER) {
        if ((owner != 0xFF) && (what <= SEVER_NEAR_BURST) && !data->isEaten) {
            data->severRequest = what;
            data->linkSeed = words[5];
            data->severPos.x = Link_Float(words[2]);
            data->severPos.y = Link_Float(words[3]);
            data->severPos.z = Link_Float(words[4]);
            data->gibTimer = (what == SEVER_ALL) ? 3 : data->gibTimer;
        }
    } else if (part == BODY_HEAD) {
        if (IsBomber(data) && data->headReady) {
            data->isHeadGone |= what != 0;
            MoveHead(data, &velocity);
        }
    } else if (part == BODY_PIECE) {
        for (i = 0; i < data->pieceCount; i++) {
            SeveredPiece* piece = &data->pieces[i];

            if ((piece->limb == limb) && !piece->isHalf && !piece->isHeld) {
                piece->isGone |= what != 0;
                MovePiece(piece, &velocity);
            }
        }
    }
}

void Corpse_Shoot(PlayState* play, GunHit* hit) {
    Actor* actor = hit->actor;
    NpcData* data = GetBodyData(actor);
    Vec3f points[BODY_POINTS];
    Vec3f move;
    f32 force = hit->isHeavy ? 7.0f : hit->isShotgun ? (2.5f + (hit->count * 0.5f)) : 2.2f;
    s16 yaw = Math_Atan2S(hit->dir.x, hit->dir.z);
    s32 isPlayer = Vest_GetBody(actor) != NULL;
    f32 before;

    if (hit->piece != PIECE_NONE) {
        ShootPiece(play, hit);
        return;
    }
    if (!IsCorpse(actor, data)) {
        return;
    }
    if ((IsBomber(data) || data->canBleed) && (data->charred < 0.5f)) {
        Blood_SpawnHit(play, &hit->pos);
        Blood_SpawnDroplets(play, &hit->pos, hit->isShotgun ? 8 : 4, 2.5f, 5.0f);
        Splatter_Jet(&hit->pos, yaw + (s16)Rand_CenteredFloat(0x4000), hit->isShotgun ? 12 : 5, 6.0f, 5.0f, 7.0f);
        Splatter_Exit(play, &hit->pos, &hit->dir, hit->isHeavy ? 0.9f : hit->isShotgun ? 0.6f : 0.25f, Flesh_GetType(actor) == FLESH_WOOD);
        Blood_SplashPlayer(play, &hit->pos, hit->isShotgun ? 130.0f : 100.0f, 1, 0.9f);
    }
    Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);

    move.x = hit->dir.x * force;
    move.y = 1.5f + (force * 0.5f);
    move.z = hit->dir.z * force;
    before = data->corpseDamage;
    data->corpseDamage += hit->isHeavy ? (BULLETS_TO_GIB * 0.5f) : hit->isShotgun ? (hit->count * PELLET_BULLETS) : 1.0f;
    if (data->corpseDamage >= BULLETS_TO_GIB) {
        GetBodyPoints(play, actor, data, points);
        Gib(play, actor, data, points);
        if (isPlayer) {
            data->linkSeed = Rand_Next() | 0x10000;
            Tell(play, actor, BODY_SEVER, 0, SEVER_ALL, &move, data->linkSeed);
        } else if (!IsBomber(data)) {
            TellSmash(actor, true);
        }
        return;
    }
    if (isPlayer) {
        SeverRequest part = ChoosePart(data, hit, before);

        if (part != SEVER_NONE) {
            data->severRequest = part;
            Math_Vec3f_Diff(&hit->pos, &actor->world.pos, &data->severPos);
            data->linkSeed = (Rand_Next() & 0xFFFF0000) | 0x10000 | (u16)yaw;
            Tell(play, actor, BODY_SEVER, 0, part, &data->severPos, data->linkSeed);
        }
        return; // Where he lies is up to his own game.
    }
    Push(play, actor, data, &hit->pos, &move);
}

// The part of a body that is closest to the player, if the bat can reach it
static s32 FindReachable(PlayState* play, Player* player, Actor* actor, s32 isAllAround, Vec3f* nearest) {
    Vec3f points[BODY_POINTS];
    f32 nearestDist = BAT_REACH;
    s32 isFound = false;
    s32 i;

    GetBodyPoints(play, actor, GetBodyData(actor), points);
    for (i = 0; i < BODY_POINTS; i++) {
        f32 dx = points[i].x - player->actor.world.pos.x;
        f32 dz = points[i].z - player->actor.world.pos.z;
        f32 dist = sqrtf(SQ(dx) + SQ(dz));
        s16 side = Math_Atan2S(dx, dz) - player->actor.shape.rot.y;

        if ((dist < nearestDist) && (fabsf(points[i].y - player->actor.world.pos.y) < 40.0f) &&
            (isAllAround || (dist < 15.0f) || (ABS_ALT(side) < 0x3000))) {
            isFound = true;
            nearestDist = dist;
            *nearest = points[i];
        }
    }
    return isFound;
}

s32 Corpse_IsInReach(PlayState* play, Player* player) {
    Vec3f point;
    s32 i;

    ListCorpses(play);
    sIsListed = false;
    for (i = 0; i < sCorpseCount; i++) {
        if (FindReachable(play, player, sCorpses[i], false, &point)) {
            return true;
        }
    }
    return false;
}

static void HitWithBat(PlayState* play, Player* player) {
    s32 isSpin = (player->meleeWeaponAnimation >= PLAYER_MWA_SPIN_ATTACK_1H) &&
                 (player->meleeWeaponAnimation <= PLAYER_MWA_BIG_SPIN_2H);
    s32 isJump = (player->meleeWeaponAnimation == PLAYER_MWA_JUMPSLASH_START) ||
                 (player->meleeWeaponAnimation == PLAYER_MWA_JUMPSLASH_FINISH);
    f32 force = (isSpin || isJump) ? 8.5f : 6.0f;
    s32 i;

    if ((player->meleeWeaponState <= 0) || !Props_HasBat(player)) {
        sHasSwungAt = false;
        return;
    }
    if (player->skelAnime.curFrame < sLastSwingFrame) {
        sHasSwungAt = false; // The next one of a combo
    }
    sLastSwingFrame = player->skelAnime.curFrame;
    if (sHasSwungAt || !IsSafeToAttack(play, player)) {
        return;
    }
    if (!sIsListed) {
        ListCorpses(play);
    }
    for (i = 0; i < sCorpseCount; i++) {
        Actor* actor = sCorpses[i];
        NpcData* data = GetBodyData(actor);
        Vec3f point;
        Vec3f move;
        s16 yaw;

        if (!FindReachable(play, player, actor, isSpin, &point)) {
            continue;
        }
        yaw = Math_Atan2S(point.x - player->actor.world.pos.x, point.z - player->actor.world.pos.z);
        yaw += (s16)Rand_CenteredFloat(0x1000);
        move.x = Math_SinS(yaw) * force;
        move.y = 3.5f + (Rand_ZeroOne() * 1.5f);
        move.z = Math_CosS(yaw) * force;
        // Only bruises and blood: a bat doesn't take anyone apart.
        if ((IsBomber(data) || data->canBleed) && (data->charred < 0.5f)) {
            Blood_SpawnHit(play, &point);
            Blood_SpawnDroplets(play, &point, 5, 3.0f, 5.0f);
            Splatter_Jet(&point, yaw, 6, 7.0f, 5.0f, 7.0f);
        }
        if (!sHasSwungAt) {
            Props_PlayThunk(&actor->projectedPos);
            Rumble_Request(0.0f, 180, 6, 60);
        }
        sHasSwungAt = true;
        Push(play, actor, data, &point, &move);
    }
}

// A Bomber without a head has his own update function.
void Corpse_UpdateBomber(PlayState* play, Actor* actor, NpcData* data) {
    if (!data->isPushed) {
        return;
    }
    Actor_MoveWithGravity(actor);
    Actor_UpdateBgCheckInfo(play, actor, 26.0f, 12.0f, 0.0f, UPDBGCHECKINFO_FLAG_1 | UPDBGCHECKINFO_FLAG_4);
    if (actor->floorHeight <= BGCHECK_Y_MIN) {
        Npc_StayInLevel(play, actor, &actor->prevPos);
        actor->speed = 0.0f;
        if (actor->floorHeight <= BGCHECK_Y_MIN) {
            data->isPushed = false;
            return;
        }
    }
    actor->shape.rot.x = -0x4000 + (s16)(fabsf(Corpse_GetTwitch(data)) * 0x700);
    Math_StepToF(&data->twitch, 0.0f, 0.08f);
    if (actor->bgCheckFlags & BGCHECKFLAG_GROUND) {
        Math_StepToF(&actor->speed, 0.0f, 0.5f);
        if ((actor->speed == 0.0f) && (data->twitch == 0.0f)) {
            data->isPushed = false;
        }
    }
}

void Corpse_BleedInWater(PlayState* play) {
    s32 i;

    ListCorpses(play);
    for (i = 0; i < sCorpseCount; i++) {
        NpcData* data = GetBodyData(sCorpses[i]);
        Vec3f points[BODY_POINTS];

        if (!data->canBleed && !IsBomber(data)) {
            continue;
        }
        GetBodyPoints(play, sCorpses[i], data, points);
        Water_Bleed(play, &points[BODY_POINTS / 2], 0.06f, true);
    }
    sIsListed = false;
}

void Corpse_Update(PlayState* play) {
    Player* player = GET_PLAYER(play);

    sIsListed = false;
    if (player != NULL) {
        HitWithBat(play, player);
    }
}
