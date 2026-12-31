#include "gun_executions.h"
#include "base.h"
#include "link.h"
#include "guns.h"
#include "flames.h"
#include "vehicle_body.h"
#include "overlays/actors/ovl_Bg_Icefloe/z_bg_icefloe.h"

// The fire of the flamethrower. It isn't gas but burning fuel: it flies in an arc, spreads on whatever it hits, and keeps
// burning there for a while, also on water. Everyone it touches catches fire, and so does whoever walks through it, Link too.

void Player_AnimSfx_PlayVoice(Player* player, u16 sfxId);

#define MAX_DROPS 44
#define MAX_POOLS 26
#define DROP_LIFE 17
#define DROP_SPEED 41.0f
#define POOL_LIFE 190
#define SCORCHES 6
#define FIRE_DL ((Gfx*)0x0407D590) // gEffFire1DL in gameplay_keep

typedef struct {
    Vec3f pos;
    Vec3f prev; // Where it was when it was last checked
    Vec3f velocity;
    f32 traveled; // Since the nozzle
    f32 size;
    s16 age;
    s16 life; // 0 if there is none
    s16 angle;
    s16 spin;
    u8 isSpent; // It hit something and only burns up
    u8 isTheirs; // Out of the other player's flamethrower: who it burns is known there.
} Drop;

typedef struct {
    Vec3f pos;
    Vec3f normal;
    f32 size;
    s16 time; // Left. 0 if there is none
    s16 age;
    u8 isOnWater;
    u8 isTheirs;
    CollisionPoly* poly;
} Pool;

static Drop sDrops[MAX_DROPS];
static Pool sPools[MAX_POOLS];
static Vec3f sScorches[SCORCHES];
static s32 sNextScorch;
static s32 sNextDrop;
static Vec3f sPilot;
static s16 sPilotTimer;
static s16 sFlow; // Not 0 while it is shooting
static s16 sPlayerBurn; // Updates left, only as a Zora or Deku
static LightInfo sLightInfo[2]; // The stream, and what burns on the ground
static LightNode* sLights[2];

static f32 RandRange(f32 min, f32 max) {
    return min + (Rand_ZeroOne() * (max - min));
}

void Flames_Reset(void) {
    bzero(sDrops, sizeof(sDrops));
    bzero(sPools, sizeof(sPools));
    bzero(sScorches, sizeof(sScorches));
    sLights[0] = sLights[1] = NULL; // They go away with the area.
    sPilotTimer = sFlow = sPlayerBurn = 0;
}

static Drop* AddDrop(const Vec3f* pos, f32 size, s16 life) {
    Drop* drop = &sDrops[sNextDrop];

    sNextDrop = (sNextDrop + 1) % MAX_DROPS;
    drop->pos = drop->prev = *pos;
    drop->size = size;
    drop->age = 0;
    drop->life = life;
    drop->angle = (s16)(Rand_ZeroOne() * 65535.0f);
    drop->spin = (s16)Rand_CenteredFloat(0x1400);
    drop->isSpent = false;
    drop->isTheirs = Link_IsReplaying();
    drop->traveled = 0.0f;
    return drop;
}

void Flames_Shoot(const Vec3f* from, const Vec3f* dir, const Vec3f* speed) {
    s32 i;

    sFlow = 3;
    for (i = 0; i < 2; i++) {
        Drop* drop = AddDrop(from, 3.2f, DROP_LIFE + (s16)(Rand_ZeroOne() * 4.0f));
        f32 power = DROP_SPEED * RandRange(0.92f, 1.06f);

        // The spray wobbles, and never goes exactly where it's pointed.
        drop->velocity.x = (dir->x * power) + Rand_CenteredFloat(2.6f) + speed->x;
        drop->velocity.y = (dir->y * power) + Rand_CenteredFloat(2.2f) + 1.2f;
        drop->velocity.z = (dir->z * power) + Rand_CenteredFloat(2.6f) + speed->z;
        if (i == 1) {
            // Halfway to the next frame, or there would be gaps
            power = 0.5f;
        } else {
            power = 1.0f; // It moves in this frame already.
        }
        AddScaled(&drop->pos, &drop->velocity, -power);
        drop->traveled = -power * DROP_SPEED;
    }
}

void Flames_SetPilot(const Vec3f* pos) {
    sPilot = *pos;
    sPilotTimer = 2;
}

static u8 sIsPoolTheirs;

static void AddPool(PlayState* play, const Vec3f* pos, const Vec3f* normal, CollisionPoly* poly, s32 isOnWater) {
    Pool* pool;
    s32 oldest = 0;
    s32 i;

    for (i = 0; i < MAX_POOLS; i++) {
        pool = &sPools[i];
        if ((pool->time > 0) && (Math_Vec3f_DistXYZ(&pool->pos, (Vec3f*)pos) < (9.0f + (pool->size * 0.5f)))) {
            // More fuel for the same fire
            pool->size = MIN(pool->size + 0.9f, 21.0f);
            pool->time = MAX(pool->time, POOL_LIFE - 30 + (s16)(Rand_ZeroOne() * 60.0f));
            return;
        }
        if (pool->time < sPools[oldest].time) {
            oldest = i;
        }
    }
    pool = &sPools[oldest];
    pool->pos = *pos;
    pool->normal = *normal;
    pool->size = RandRange(8.0f, 12.0f);
    pool->time = POOL_LIFE - 40 + (s16)(Rand_ZeroOne() * 80.0f);
    pool->age = 0;
    pool->isOnWater = isOnWater;
    pool->isTheirs = sIsPoolTheirs;
    pool->poly = poly;
}

// Leaves a black mark, but not one for every flame, because there is only room for a few.
static void Scorch(PlayState* play, Pool* pool) {
    s32 i;

    if (pool->isOnWater || (pool->poly == NULL)) {
        return;
    }
    for (i = 0; i < SCORCHES; i++) {
        if (Math_Vec3f_DistXYZ(&sScorches[i], &pool->pos) < 55.0f) {
            return;
        }
    }
    sScorches[sNextScorch] = pool->pos;
    sNextScorch = (sNextScorch + 1) % SCORCHES;
    Destruction_Scorch(play, &pool->pos, pool->poly, RandRange(24.0f, 32.0f));
}

static void Smoke(PlayState* play, Vec3f* pos, f32 size) {
    static Color_RGBA8 sPrim = { 38, 34, 32, 150 };
    static Color_RGBA8 sEnv = { 10, 9, 9, 150 };
    Vec3f velocity = { 0.0f, 3.4f, 0.0f };
    Vec3f accel = { 0.0f, 0.1f, 0.0f };

    velocity.x = Rand_CenteredFloat(1.6f);
    velocity.z = Rand_CenteredFloat(1.6f);
    func_800B0EB0(play, pos, &velocity, &accel, &sPrim, &sEnv, (s16)size, 14, 24);
}

static void Splash(Drop* drop, const Vec3f* normal) {
    f32 into = (drop->velocity.x * normal->x) + (drop->velocity.y * normal->y) + (drop->velocity.z * normal->z);

    // Spreads along the surface
    drop->velocity.x = ((drop->velocity.x - (normal->x * into)) * 0.3f) + (normal->x * 2.0f) + Rand_CenteredFloat(5.0f);
    drop->velocity.y = ((drop->velocity.y - (normal->y * into)) * 0.3f) + (normal->y * 2.0f) + Rand_CenteredFloat(3.0f);
    drop->velocity.z = ((drop->velocity.z - (normal->z * into)) * 0.3f) + (normal->z * 2.0f) + Rand_CenteredFloat(5.0f);
    drop->isSpent = true;
    drop->life = MIN(drop->life, drop->age + 8);
}

// Webs burn and ice melts, also from the other player's flames: it's the same web in both games.
static s32 BurnSolid(PlayState* play, Player* player, Actor* actor, GunHit* hit) {
    switch (actor->id) {
        case ACTOR_BG_ICEFLOE:
            if (((BgIcefloe*)actor)->timer > 60) { // Lying there, neither growing nor melting already
                ((BgIcefloe*)actor)->timer = 2;
            }
            return true;
        case ACTOR_BG_SPDWEB:
        case ACTOR_OBJ_ICE_POLY:
        case ACTOR_OBJ_ICEBLOCK:
        case ACTOR_OBJ_BIGICICLE:
        case ACTOR_OBJ_SNOWBALL:
        case ACTOR_OBJ_SNOWBALL2:
            hit->actor = actor;
            Guns_BurnSolid(play, player, hit);
            return true;
        default:
            return false;
    }
}

static void CheckDrop(PlayState* play, Player* player, Drop* drop, s32 isLoud) {
    Vec3f dir;
    Vec3f from = drop->prev;
    f32 length = Math_Vec3f_DistXYZ(&drop->prev, &drop->pos);
    f32 surface;
    GunHit hit;
    CollisionPoly* poly;
    Vec3f normal = { 0.0f, 1.0f, 0.0f };
    s32 isWall;

    drop->prev = drop->pos;
    sIsPoolTheirs = drop->isTheirs;
    if (length < 0.5f) {
        return;
    }
    dir.x = (drop->pos.x - from.x) / length;
    dir.y = (drop->pos.y - from.y) / length;
    dir.z = (drop->pos.z - from.z) / length;
    if (Water_GetSurface(play, drop->pos.x, drop->pos.z, &surface) && (from.y >= surface) && (drop->pos.y < surface)) {
        drop->pos.y = surface + 1.0f;
        AddPool(play, &drop->pos, &normal, NULL, true);
        Splash(drop, &normal);
        return;
    }
    Guns_Trace(play, player, &from, &dir, length, 7.0f + (drop->size * 0.3f), &hit, &isWall, &poly);
    if (hit.col != NULL) {
        drop->pos = hit.pos;
        if (!BurnSolid(play, player, hit.actor, &hit) && !drop->isTheirs) {
            Guns_Burn(play, player, &hit, isLoud);
        }
        dir.x *= -1.0f;
        dir.y *= -1.0f;
        dir.z *= -1.0f;
        Splash(drop, &dir);
    } else if (isWall && (poly != NULL)) {
        CollisionPoly_GetNormalF(poly, &normal.x, &normal.y, &normal.z);
        drop->pos.x = hit.pos.x + (normal.x * 1.5f);
        drop->pos.y = hit.pos.y + (normal.y * 1.5f);
        drop->pos.z = hit.pos.z + (normal.z * 1.5f);
        AddPool(play, &drop->pos, &normal, poly, false);
        Splash(drop, &normal);
    } else if (isWall) {
        Actor* solid = Guns_GetTracedActor(play);

        if ((solid != NULL) && BurnSolid(play, player, solid, &hit)) {
            drop->pos = hit.pos;
            dir.x *= -1.0f;
            dir.y *= -1.0f;
            dir.z *= -1.0f;
            Splash(drop, &dir);
        }
    }
    drop->prev = drop->pos;
}

static void UpdateDrops(PlayState* play, Player* player) {
    s32 i;

    for (i = 0; i < MAX_DROPS; i++) {
        Drop* drop = &sDrops[i];

        if (drop->life == 0) {
            continue;
        }
        if (++drop->age >= drop->life) {
            drop->life = 0;
            if (!drop->isSpent && (Rand_ZeroOne() < 0.6f)) {
                // What didn't burn up in the air rains down.
                CollisionPoly* poly;
                Vec3f normal;
                Vec3f floor = drop->pos;

                floor.y = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &drop->pos) + 1.0f;
                sIsPoolTheirs = drop->isTheirs;
                if ((floor.y > BGCHECK_Y_MIN + 10.0f) && ((drop->pos.y - floor.y) < 130.0f)) {
                    CollisionPoly_GetNormalF(poly, &normal.x, &normal.y, &normal.z);
                    AddPool(play, &floor, &normal, poly, false);
                }
            }
            if ((i % 3) == 0) {
                Smoke(play, &drop->pos, RandRange(110.0f, 190.0f));
            }
            continue;
        }
        drop->angle += drop->spin;
        drop->velocity.x *= drop->isSpent ? 0.8f : 0.955f;
        drop->velocity.z *= drop->isSpent ? 0.8f : 0.955f;
        // Heavy at first, and then the heat carries it up.
        drop->velocity.y = (drop->velocity.y * (drop->isSpent ? 0.8f : 0.965f)) + ((drop->age > 12) ? 0.8f : drop->isSpent ? 0.7f : -0.75f);
        drop->size += drop->isSpent ? 1.1f : (drop->age < 5) ? 1.9f : 2.5f;
        Math_Vec3f_Sum(&drop->pos, &drop->velocity, &drop->pos);
        drop->traveled += sqrtf(SQ(drop->velocity.x) + SQ(drop->velocity.y) + SQ(drop->velocity.z));
        if (!drop->isSpent && ((drop->age + i) & 1)) {
            CheckDrop(play, player, drop, (i % 4) == 0);
        }
    }
}

// Everyone who stands in it, and also those who already lie there
static void BurnNearby(PlayState* play, Player* player) {
    s32 category;
    s32 i;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            if ((actor == &player->actor) || (actor->update == NULL) || (actor->draw == NULL) ||
                !(actor->flags & ACTOR_FLAG_INSIDE_CULLING_VOLUME)) {
                continue;
            }
            if (!IsAttackable(actor, player) && !GetNpcData(actor)->defeated) {
                continue;
            }
            for (i = 0; i < MAX_POOLS; i++) {
                Pool* pool = &sPools[i];

                if ((pool->time > 20) && !pool->isTheirs && (fabsf(pool->pos.y - actor->world.pos.y) < 45.0f) &&
                    (Math_Vec3f_DistXZ(&pool->pos, &actor->world.pos) < (pool->size + 12.0f))) {
                    BurnNpc(play, player, actor, NULL);
                    break;
                }
            }
        }
    }
}

// The fire doesn't care who made it: Link burns too when he walks through it.
static s32 IsInFire(Player* player) {
    Vec3f* pos = &player->actor.world.pos;
    s32 i;

    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];

        // Not when it has only just landed or is nearly out. What sticks to a wall has to be touched.
        if ((pool->time <= 12) || (pool->age <= 5)) {
            continue;
        }
        if (pool->normal.y > 0.5f) {
            if ((pos->y > (pool->pos.y - 16.0f)) && (pos->y < (pool->pos.y + 24.0f)) &&
                (Math_Vec3f_DistXZ(&pool->pos, pos) < ((pool->size * 1.4f) + 10.0f))) {
                return true;
            }
        } else if ((pool->pos.y > (pos->y - 5.0f)) && (pool->pos.y < (pos->y + 50.0f)) &&
                   (Math_Vec3f_DistXZ(&pool->pos, pos) < 22.0f)) {
            return true;
        }
    }
    return false;
}

void Player_Action_26(Player* player, PlayState* play); // Rolling

static void Ignite(Player* player) {
    Player_AnimSfx_PlayVoice(player, NA_SE_VO_LI_FALL_L);
    // The game's own fire is out within a second when he runs, and it would knock out a Zora or a Deku at once.
    sPlayerBurn = (player->transformation == PLAYER_FORM_DEKU) ? 110 : 90;
}

// Another player set him on fire.
void Flames_BurnPlayer(Player* player) {
    if (!player->bodyIsBurning && (sPlayerBurn < 60) && (player->actor.depthInWater <= 20.0f)) {
        Ignite(player);
    }
}

static void BurnPlayer(PlayState* play, Player* player) {
    s32 i;

    if ((gSaveContext.save.saveInfo.playerData.health <= 0) || Vest_IsActive() || Vehicle_IsDriving() || Feral_IsActive() ||
        Grab_IsActive() || Izuna_IsActive() || GunExec_IsActive() || Burrow_IsActive() || !IsSafeToAttack(play, player)) {
        sPlayerBurn = 0;
        return;
    }
    if (!player->bodyIsBurning && (sPlayerBurn == 0) && (player->invincibilityTimer == 0) && IsInFire(player)) {
        Ignite(player);
    }
    if (sPlayerBurn > 0) {
        sPlayerBurn--;
        if ((player->actionFunc == Player_Action_26) || (player->stateFlags3 & PLAYER_STATE3_1000)) {
            sPlayerBurn = MAX(sPlayerBurn - 7, 0); // Rolling puts it out.
        }
        if (player->actor.depthInWater > 20.0f) {
            sPlayerBurn = 0;
            return;
        }
        for (i = play->gameplayFrames & 1; i < PLAYER_BODYPART_MAX; i += 2) {
            EffectSsFireTail_SpawnFlameOnPlayer(play, (player->transformation == PLAYER_FORM_GORON) ? 0.45f : 0.34f, i,
                                                MIN(sPlayerBurn * 0.05f, 1.0f));
        }
        Actor_PlaySfx(&player->actor, NA_SE_EV_TORCH - SFX_FLAG);
        if ((play->gameplayFrames % 4) == 0) {
            play->damagePlayer(play, -1);
        }
    }
}

static void SetLight(PlayState* play, s32 which, const Vec3f* pos, f32 radius) {
    if (radius < 10.0f) {
        if (sLights[which] != NULL) {
            LightContext_RemoveLight(play, &play->lightCtx, sLights[which]);
            sLights[which] = NULL;
        }
        return;
    }
    if (sLights[which] == NULL) {
        sLights[which] = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo[which]);
    }
    radius *= RandRange(0.88f, 1.0f);
    Lights_PointNoGlowSetInfo(&sLightInfo[which], (s16)pos->x, (s16)pos->y, (s16)pos->z, 255, 150, 55, (s16)radius);
}

void Flames_Update(PlayState* play, Player* player) {
    Vec3f middle = { 0.0f, 0.0f, 0.0f };
    f32 total = 0.0f;
    Pool* near = NULL;
    f32 nearDist = 100000.0f;
    s32 i;

    DECR(sPilotTimer);
    DECR(sFlow);
    UpdateDrops(play, player);
    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];
        f32 dist;

        if (pool->time == 0) {
            continue;
        }
        pool->time--;
        pool->age++;
        if (pool->isOnWater) {
            pool->time = MAX(pool->time - 1, 0);
        }
        if (pool->age == 12) {
            Scorch(play, pool);
        }
        if (((pool->age + (i * 7)) % 34) == 0) {
            Vec3f pos = pool->pos;

            pos.y += pool->size * 1.6f;
            Smoke(play, &pos, pool->size * 13.0f);
        }
        dist = Math_Vec3f_DistXYZ(&pool->pos, &player->actor.world.pos);
        if (dist < nearDist) {
            nearDist = dist;
            near = pool;
        }
        AddScaled(&middle, &pool->pos, pool->size);
        total += pool->size;
    }
    BurnPlayer(play, player);
    if (near != NULL) {
        static Vec3f sSoundPos;

        Math_Vec3f_Scale(&middle, 1.0f / total);
        middle.y += 22.0f;
        // The sound of the nearest one is enough.
        SkinMatrix_Vec3fMtxFMultXYZ(&play->viewProjectionMtxF, &near->pos, &sSoundPos);
        Audio_PlaySfx_AtPos(&sSoundPos, NA_SE_EV_BURN_OUT - SFX_FLAG);
        if ((play->gameplayFrames % 5) == 0) {
            BurnNearby(play, player);
        }
        if ((play->gameplayFrames % 8) == 0) {
            TreeFire_IgniteAt(play, &sPools[(play->gameplayFrames / 8) % MAX_POOLS].pos,
                              sPools[(play->gameplayFrames / 8) % MAX_POOLS].time > 0);
        }
    }
    SetLight(play, 1, &middle, MIN(total * 5.0f, 300.0f));
    total = 0.0f;
    middle.x = middle.y = middle.z = 0.0f;
    if (sFlow > 0) {
        for (i = 0; i < MAX_DROPS; i++) {
            if ((sDrops[i].life > 0) && (sDrops[i].age < 9)) {
                AddScaled(&middle, &sDrops[i].pos, 1.0f);
                total += 1.0f;
            }
            if ((sDrops[i].life > 0) && ((i + play->gameplayFrames) % 12) == 0) {
                TreeFire_IgniteAt(play, &sDrops[i].pos, true);
            }
        }
        Math_Vec3f_Scale(&middle, 1.0f / MAX(total, 1.0f));
    }
    SetLight(play, 0, &middle, MIN(total * 40.0f, 340.0f));
}

// Drawing: all flying flames are flat squares with one ragged texture, in as few lists as possible

#define QUADS 8 // In one go

static Vtx* sVtx;
static s32 sQuads;
static Vec3f sOrigin;

static void Flush(PlayState* play) {
    s32 i;

    if (sQuads == 0) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gSPVertex(POLY_XLU_DISP++, sVtx, sQuads * 4, 0);
    for (i = 0; i < sQuads; i++) {
        s32 v = i * 4;

        gSP2Triangles(POLY_XLU_DISP++, v, v + 1, v + 2, 0, v + 1, v + 3, v + 2, 0);
    }
    CLOSE_DISPS(play->state.gfxCtx);
    sQuads = 0;
}

static void AddQuad(PlayState* play, const Vec3f* pos, const Vec3f* a, const Vec3f* b, u32 color, s32 alpha) {
    s32 i;

    if (sQuads == 0) {
        sVtx = GRAPH_ALLOC(play->state.gfxCtx, QUADS * 4 * sizeof(Vtx));
    }
    for (i = 0; i < 4; i++) {
        Vtx* vtx = &sVtx[(sQuads * 4) + i];
        f32 p = (i & 1) ? 1.0f : -1.0f;
        f32 q = (i & 2) ? 1.0f : -1.0f;

        vtx->v.ob[0] = (s16)CLAMP((pos->x - sOrigin.x + (a->x * p) + (b->x * q)) * 10.0f, -32000.0f, 32000.0f);
        vtx->v.ob[1] = (s16)CLAMP((pos->y - sOrigin.y + (a->y * p) + (b->y * q)) * 10.0f, -32000.0f, 32000.0f);
        vtx->v.ob[2] = (s16)CLAMP((pos->z - sOrigin.z + (a->z * p) + (b->z * q)) * 10.0f, -32000.0f, 32000.0f);
        vtx->v.flag = 0;
        vtx->v.tc[0] = (i & 1) ? 1008 : 16;
        vtx->v.tc[1] = (i & 2) ? 1008 : 16;
        vtx->v.cn[0] = (color >> 16) & 0xFF;
        vtx->v.cn[1] = (color >> 8) & 0xFF;
        vtx->v.cn[2] = color & 0xFF;
        vtx->v.cn[3] = CLAMP(alpha, 0, 255);
    }
    if (++sQuads == QUADS) {
        Flush(play);
    }
}

// Facing the camera. Fast ones are stretched along the way they fly.
static void AddPuff(PlayState* play, const Vec3f* pos, const Vec3f* velocity, f32 traveled, f32 size, s16 angle, u32 color,
                    s32 alpha) {
    MtxF* camera = &play->billboardMtxF;
    Vec3f right = { camera->xx, camera->yx, camera->zx };
    Vec3f up = { camera->xy, camera->yy, camera->zy };
    Vec3f a = { 0.0f, 0.0f, 0.0f };
    Vec3f b = { 0.0f, 0.0f, 0.0f };
    f32 speed = (velocity == NULL) ? 0.0f : sqrtf(SQ(velocity->x) + SQ(velocity->y) + SQ(velocity->z));
    f32 sin = Math_SinS(angle);
    f32 cos = Math_CosS(angle);

    if (speed > 9.0f) {
        Vec3f eye;
        Vec3f along = *velocity;
        Vec3f side;

        eye.x = play->view.eye.x - pos->x;
        eye.y = play->view.eye.y - pos->y;
        eye.z = play->view.eye.z - pos->z;
        side = Cross(&along, &eye);
        if (Normalize(&side) > 0.01f) {
            Normalize(&along);
            AddScaled(&a, &side, size * ((angle & 1) ? 1.0f : -1.0f));
            {
                // It never reaches further back than where it came from.
                f32 front = MAX(speed * 0.72f, size);
                f32 back = CLAMP(traveled, 0.0f, front);
                Vec3f middle = *pos;

                AddScaled(&middle, &along, (front - back) * 0.5f);
                AddScaled(&b, &along, (front + back) * 0.5f);
                AddQuad(play, &middle, &a, &b, color, alpha);
            }
            return;
        }
    }
    AddScaled(&a, &right, cos * size);
    AddScaled(&a, &up, sin * size);
    AddScaled(&b, &right, -sin * size);
    AddScaled(&b, &up, cos * size);
    AddQuad(play, pos, &a, &b, color, alpha);
}

static u32 Blend(u32 a, u32 b, f32 k) {
    u32 result = 0;
    s32 i;

    k = CLAMP(k, 0.0f, 1.0f);
    for (i = 0; i < 24; i += 8) {
        f32 from = (a >> i) & 0xFF;
        f32 to = (b >> i) & 0xFF;

        result |= (u32)(from + ((to - from) * k)) << i;
    }
    return result;
}

static void SetupPuffs(PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG | G_TEXTURE_GEN);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    gDPLoadTextureBlock(POLY_XLU_DISP++, gFlamePuff, G_IM_FMT_I, G_IM_SIZ_8b, 32, 32, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, TEXEL0, 0, SHADE, 0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    Matrix_Translate(sOrigin.x, sOrigin.y, sOrigin.z, MTXMODE_NEW);
    Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    CLOSE_DISPS(play->state.gfxCtx);
}

static f32 GetPower(Pool* pool) {
    return MIN(pool->age / 8.0f, 1.0f) * MIN(pool->time / 45.0f, 1.0f);
}

static void DrawPools(PlayState* play) {
    // Seen from above, the flames lean away from the camera, and what's empty below them becomes a gap.
    f32 tilt = sqrtf(MAX(1.0f - SQ(play->billboardMtxF.yy), 0.0f)) * -1100.0f;
    s32 i;
    u32 frame = play->gameplayFrames;

    // What glows on the ground
    SetupPuffs(play);
    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];
        Vec3f a;
        Vec3f b;
        Vec3f x = { 1.0f, 0.0f, 0.0f };
        f32 size;
        s32 k;

        if (pool->time == 0) {
            continue;
        }
        size = pool->size * 1.5f * GetPower(pool);
        if (fabsf(pool->normal.x) > 0.8f) {
            x.x = 0.0f;
            x.z = 1.0f;
        }
        a = Cross(&pool->normal, &x);
        Normalize(&a);
        b = Cross(&pool->normal, &a);
        // Two ragged spots that turn in opposite directions, or it would lie there like a painted one.
        for (k = 0; k < 2; k++) {
            s16 angle = (s16)((pool->age * (k ? -0x230 : 0x180)) + (i * 0x2500));
            f32 sin = Math_SinS(angle) * size * (k ? 0.7f : 1.0f);
            f32 cos = Math_CosS(angle) * size * (k ? 0.7f : 1.0f);
            Vec3f c = { 0.0f, 0.0f, 0.0f };
            Vec3f d = { 0.0f, 0.0f, 0.0f };

            AddScaled(&c, &a, cos);
            AddScaled(&c, &b, sin);
            AddScaled(&d, &a, -sin);
            AddScaled(&d, &b, cos);
            AddQuad(play, &pool->pos, &c, &d, k ? 0xFFC040 : 0xFF6A14,
                    (k ? 120 : 165) + (s32)(Math_SinS((frame * (k ? 0x2300 : 0x1700)) + (i * 0x2500)) * 45.0f));
        }
    }
    Flush(play);

    // The game's own flames
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gDPSetEnvColor(POLY_XLU_DISP++, 255, 10, 0, 0);
    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];
        f32 power;
        f32 scale;

        if (pool->time == 0) {
            continue;
        }
        power = GetPower(pool);
        scale = pool->size * (0.00052f + (0.00006f * Math_SinS((frame * 0x1300) + (i * 0x3100)))) * (0.35f + (0.65f * power));
        gDPPipeSync(POLY_XLU_DISP++);
        gDPSetPrimColor(POLY_XLU_DISP++, 0x80, 0x80, 255, 255, 0, (u8)(255.0f * MIN(power * 1.4f, 1.0f)));
        gSPSegment(POLY_XLU_DISP++, 0x08,
                   Gfx_TwoTexScroll(play->state.gfxCtx, 0, 0, 0, 32, 64, 1, 0, (((i * 10) + frame) * -20) & 0x1FF, 32, 128));
        Matrix_Translate(pool->pos.x + (pool->normal.x * 3.0f), pool->pos.y - 2.0f, pool->pos.z + (pool->normal.z * 3.0f),
                         MTXMODE_NEW);
        Matrix_ReplaceRotation(&play->billboardMtxF);
        Matrix_Scale((i & 1) ? (scale * -1.4f) : (scale * 1.4f), scale * (0.9f + (0.2f * (i % 3))), scale, MTXMODE_APPLY);
        Matrix_Translate(0.0f, tilt, 0.0f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_XLU_DISP++, FIRE_DL);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void Flames_Draw(PlayState* play) {
    s32 hasDrops = false;
    s32 hasPools = false;
    s32 pass;
    s32 i;

    for (i = 0; i < MAX_DROPS; i++) {
        hasDrops |= sDrops[i].life > 0;
    }
    for (i = 0; i < MAX_POOLS; i++) {
        hasPools |= sPools[i].time > 0;
    }
    if (!hasDrops && !hasPools && (sPilotTimer == 0)) {
        return;
    }
    sOrigin = GET_PLAYER(play)->actor.world.pos;
    Matrix_Push();
    if (hasPools) {
        DrawPools(play);
    }
    if (hasDrops || (sPilotTimer > 0)) {
        SetupPuffs(play);
        // From dark and wide to bright and narrow
        for (pass = 0; pass < 3; pass++) {
            for (i = 0; i < MAX_DROPS; i++) {
                Drop* drop = &sDrops[i];
                f32 t;
                f32 fade;
                u32 color;

                if (drop->life == 0) {
                    continue;
                }
                t = (f32)drop->age / drop->life;
                fade = MIN((1.0f - t) * 2.6f, 1.0f);
                if (pass == 0) {
                    color = (t < 0.5f) ? Blend(0xFF8A20, 0xF04A0C, t * 2.0f) : Blend(0xF04A0C, 0x5A1A08, (t - 0.5f) * 2.0f);
                    AddPuff(play, &drop->pos, &drop->velocity, drop->traveled, drop->size * 1.12f, drop->angle, color, (s32)(170.0f * fade));
                } else if (pass == 1) {
                    AddPuff(play, &drop->pos, &drop->velocity, drop->traveled, drop->size * 0.72f, -drop->angle,
                            Blend(0xFFD050, 0xFF8018, t * 1.3f), (s32)(215.0f * fade));
                } else if (t < 0.75f) {
                    AddPuff(play, &drop->pos, &drop->velocity, drop->traveled, drop->size * 0.4f, drop->angle * 2,
                            Blend(0xFFFFE8, 0xFFE070, t * 1.4f), (s32)(255.0f * (1.0f - (t / 0.75f))));
                }
            }
        }
        if (sPilotTimer > 0) {
            f32 size = RandRange(1.5f, 2.3f);

            AddPuff(play, &sPilot, NULL, 0.0f, size, (s16)(Rand_ZeroOne() * 65535.0f), 0xFF8420, 200);
            AddPuff(play, &sPilot, NULL, 0.0f, size * 0.55f, (s16)(Rand_ZeroOne() * 65535.0f), 0xFFF0B0, 255);
        }
        Flush(play);
    }
    Matrix_Pop();
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_XLU_DISP++);
    gSPTexture(POLY_XLU_DISP++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    CLOSE_DISPS(play->state.gfxCtx);
}
