#include "flesh.h"
#include "attack_all_npcs.h"
#include "corpses.h"

// Dead people keep reacting: bullets make them jerk and bleed until there is nothing left of them, and the bat knocks them
// around.

#define MAX_CORPSES 64
#define BODY_POINTS 5      // Balls along the body, which is what can be hit
#define BULLETS_TO_GIB 15.0f // Of the AK, half a magazine
#define PELLET_BULLETS 1.2f
#define BAT_REACH 62.0f

static Actor* sCorpses[MAX_CORPSES];
static s32 sCorpseCount;
static s32 sIsListed; // Only true during the update in which the list was made, so it never has anyone who is gone
static s32 sHasSwungAt;
static f32 sLastSwingFrame;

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

static void ListCorpses(PlayState* play) {
    s32 category;

    sIsListed = true;
    sCorpseCount = 0;
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            if (IsCorpse(actor, GetNpcData(actor))) {
                sCorpses[sCorpseCount++] = actor;
                if (sCorpseCount == MAX_CORPSES) {
                    return;
                }
            }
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

s32 Corpse_Trace(PlayState* play, const Vec3f* from, const Vec3f* dir, f32* length, GunHit* hit) {
    s32 isHit = false;
    s32 i;
    s32 k;

    if (!sIsListed) {
        ListCorpses(play);
    }
    for (i = 0; i < sCorpseCount; i++) {
        Actor* actor = sCorpses[i];
        NpcData* data = GetNpcData(actor);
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
        }
    }
    return isHit;
}

// Knocks a body away. The move is per update.
static void Push(PlayState* play, Actor* actor, NpcData* data, Vec3f* point, Vec3f* move) {
    f32 speed = sqrtf(SQ(move->x) + SQ(move->z));
    s32 i;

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

static void Gib(PlayState* play, Actor* actor, NpcData* data, Vec3f* points) {
    Vec3f middle = points[BODY_POINTS / 2];
    s32 i;

    middle.y += 6.0f;
    if (IsBomber(data)) {
        data->isEaten = true;
    } else {
        // The limbs fly off the next time it is drawn, and then the rest goes.
        if (Dismember_IsEnabled()) {
            data->severRequest = SEVER_ALL;
        }
        data->gibTimer = 3;
    }
    for (i = 0; i < data->pieceCount; i++) {
        if (data->pieces[i].isHalf) {
            data->pieces[i].isGone = true;
            if (data->canBleed) {
                Splatter_ChunksOf(actor, &data->pieces[i].pos, 6, 9.0f);
            }
        }
    }
    actor->shape.shadowDraw = NULL;
    if (IsBomber(data) || data->canBleed) {
        Blood_SpawnHit(play, &middle);
        Splatter_Spray(&middle, 32, 15.0f, 13.0f, 11.0f);
        Splatter_Spray(&middle, 18, 7.0f, 8.0f, 14.0f);
        Splatter_ChunksOf(actor, &middle, 16, 11.0f);
        Splatter_Pool(play, &middle, 45.0f);
    }
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
}

void Corpse_Shoot(PlayState* play, GunHit* hit) {
    Actor* actor = hit->actor;
    NpcData* data = GetNpcData(actor);
    Vec3f points[BODY_POINTS];
    Vec3f move;
    f32 force = hit->isHeavy ? 7.0f : hit->isShotgun ? (2.5f + (hit->count * 0.5f)) : 2.2f;
    s16 yaw = Math_Atan2S(hit->dir.x, hit->dir.z);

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

    data->corpseDamage += hit->isHeavy ? (BULLETS_TO_GIB * 0.5f) : hit->isShotgun ? (hit->count * PELLET_BULLETS) : 1.0f;
    if (data->corpseDamage >= BULLETS_TO_GIB) {
        GetBodyPoints(play, actor, data, points);
        Gib(play, actor, data, points);
        return;
    }
    move.x = hit->dir.x * force;
    move.y = 1.5f + (force * 0.5f);
    move.z = hit->dir.z * force;
    Push(play, actor, data, &hit->pos, &move);
}

// The part of a body that is closest to the player, if the bat can reach it
static s32 FindReachable(PlayState* play, Player* player, Actor* actor, s32 isAllAround, Vec3f* nearest) {
    Vec3f points[BODY_POINTS];
    f32 nearestDist = BAT_REACH;
    s32 isFound = false;
    s32 i;

    GetBodyPoints(play, actor, GetNpcData(actor), points);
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
        NpcData* data = GetNpcData(actor);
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
        actor->world.pos = actor->prevPos;
        actor->speed = actor->velocity.y = 0.0f;
        data->isPushed = false;
        return;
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
        NpcData* data = GetNpcData(sCorpses[i]);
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
