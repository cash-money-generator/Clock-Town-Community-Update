#include "base.h"
#include "blood_textures.h"
#include "carve.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"

// What bullets, explosions and helicopters do to water. Splashes are the game's own effects. The rings below a helicopter are
// drawn here, because those of the game are too small and gone too soon.

#define MAX_RINGS 24
#define RING_PARTS 18
#define RING_HALF (RING_PARTS / 2) // As many as fit in the hardware's vertex memory at once
#define MAX_BLASTS 8
#define BLAST_FRAMES 46
#define WASH_HEIGHT 260.0f

typedef struct {
    s16 life; // 0 if it's empty
    s16 maxLife;
    f32 radius;
    f32 speed;
    f32 alpha;
    f32 phase; // No two of them are uneven in the same way
    Vec3f pos;
    u8 isWater[RING_PARTS]; // It stops at the shore.
} Ring;

#define MAX_CLOUDS 14
#define CLOUD_PARTS 10
#define CLOUD_VERTS (1 + (CLOUD_PARTS * 2))

// Blood in the water
typedef struct {
    Vec3f pos;
    f32 amount; // 0 to 1
    f32 target; // 0 if it's empty
    f32 radius;
    s16 hold; // There is still someone in it.
    s16 age;
    u8 isWater[CLOUD_PARTS * 2];
} Cloud;

typedef struct {
    s16 time; // 0 if it's empty
    f32 power;
    Vec3f pos;
} Blast;

static Ring sRings[MAX_RINGS];
static s32 sNextRing;
static Blast sBlasts[MAX_BLASTS];
static Actor* sSeen[MAX_BLASTS];
static s16 sSoundWait;
static Cloud sClouds[MAX_CLOUDS];

static f32 RandRange(f32 min, f32 max) {
    return min + (Rand_ZeroOne() * (max - min));
}

// Many areas also have water where nobody was ever supposed to see it, below the ground. A crater doesn't count.
s32 Water_GetSurface(PlayState* play, f32 x, f32 z, f32* y) {
    WaterBox* waterBox;
    Vec3f pos;

    if (!WaterBox_GetSurface1(play, &play->colCtx, x, z, y, &waterBox)) {
        return false;
    }
    pos.x = x;
    pos.y = *y;
    pos.z = z;
    return !Carve_IsInGround(&pos) || Carve_IsFlooded(x, z);
}

static void PlayWater(PlayState* play, Vec3f* pos, u16 sfxId, f32 pitch, f32 volume) {
    static Vec3f sPos[6]; // The game keeps looking at these while the sound plays.
    static f32 sPitch[6];
    static f32 sVolume[6];
    static s32 sNext;
    f32 w;

    sNext = (sNext + 1) % ARRAY_COUNT(sPos);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, pos, &sPos[sNext], &w);
    sPitch[sNext] = pitch;
    sVolume[sNext] = MIN(volume, 1.0f);
    AudioSfx_PlaySfx(sfxId, &sPos[sNext], 4, &sPitch[sNext], &sVolume[sNext], &gSfxDefaultReverb);
}

static void AddRing(PlayState* play, Vec3f* pos, f32 radius, f32 speed, s16 life, f32 alpha) {
    Ring* ring = &sRings[sNextRing];

    sNextRing = (sNextRing + 1) % MAX_RINGS;
    ring->pos = *pos;
    ring->radius = radius;
    ring->speed = speed;
    ring->life = ring->maxLife = life;
    ring->alpha = alpha;
    ring->phase = Rand_ZeroOne() * 6.28f;
}

// White water that flies up and falls back
static void Foam(PlayState* play, Vec3f* pos, Vec3f* velocity, s16 scale, s16 life, u8 alpha) {
    Color_RGBA8 prim = { 235, 245, 255, 0 };
    Color_RGBA8 env = { 150, 185, 215, 0 };
    Vec3f accel = { 0.0f, -1.1f, 0.0f };

    prim.a = env.a = alpha;
    func_800B0EB0(play, pos, velocity, &accel, &prim, &env, scale, 4, life);
}

static void SplashSmall(PlayState* play, Vec3f* pos, f32 size) {
    s32 i;

    EffectSsGSplash_Spawn(play, pos, NULL, NULL, 1, (s16)(520.0f * size * RandRange(0.85f, 1.2f)));
    EffectSsGRipple_Spawn(play, pos, 40, (s16)(420.0f * size), 0);
    for (i = 0; i < 2; i++) {
        Vec3f velocity;

        velocity.x = Rand_CenteredFloat(3.5f);
        velocity.y = RandRange(6.0f, 11.0f) * size;
        velocity.z = Rand_CenteredFloat(3.5f);
        Foam(play, pos, &velocity, (s16)(38.0f * size), 14, 200);
    }
    if (sSoundWait == 0) {
        sSoundWait = 2; // The pellets of a shotgun hit all at once.
        PlayWater(play, pos, NA_SE_EV_BOMB_DROP_WATER, RandRange(1.25f, 1.5f), 0.8f);
    }
}

// Something small goes from one place to another in this frame, maybe into the water.
s32 Water_Shoot(PlayState* play, Vec3f* from, Vec3f* to, f32 size) {
    s32 i;

    if (to->y >= from->y) {
        return false;
    }
    // The surface can end somewhere on the way.
    for (i = 1; i <= 4; i++) {
        f32 part = i * 0.25f;
        f32 surface;
        f32 checked;
        Vec3f pos;

        pos.x = from->x + ((to->x - from->x) * part);
        pos.y = from->y + ((to->y - from->y) * part);
        pos.z = from->z + ((to->z - from->z) * part);
        if (!Water_GetSurface(play, pos.x, pos.z, &surface) || (pos.y >= surface)) {
            continue;
        }
        if (from->y < surface) {
            return false; // Was in there already
        }
        part = (from->y - surface) / (from->y - to->y);
        pos.x = from->x + ((to->x - from->x) * part);
        pos.y = surface;
        pos.z = from->z + ((to->z - from->z) * part);
        // It could have come in from the side, through a wall of the pool.
        if (!Water_GetSurface(play, pos.x, pos.z, &checked) || (fabsf(checked - surface) > 5.0f)) {
            return false;
        }
        SplashSmall(play, &pos, size);
        return true;
    }
    return false;
}

// Explosions

static void StartBlast(PlayState* play, Vec3f* pos, f32 power) {
    s32 i;

    for (i = 0; i < MAX_BLASTS; i++) {
        if (sBlasts[i].time == 0) {
            sBlasts[i].time = 1;
            sBlasts[i].power = power;
            sBlasts[i].pos = *pos;
            PlayWater(play, pos, NA_SE_EV_DIVE_INTO_WATER_L, 0.7f, power);
            PlayWater(play, pos, NA_SE_EV_BOMB_DROP_WATER, 0.5f, power);
            return;
        }
    }
}

static void OnExplosion(PlayState* play, Vec3f* pos, s32 isBig) {
    f32 reach = isBig ? 95.0f : 65.0f;
    f32 best = 0.0f;
    Vec3f bestPos;
    s32 i;

    // Right here, or somewhere around it
    for (i = 0; i <= 8; i++) {
        Vec3f at = *pos;
        CollisionPoly* poly;
        s32 bgId;
        f32 surface;
        f32 power;

        if (i > 0) {
            at.x += Math_SinS(i * 0x2000) * reach * 0.6f;
            at.z += Math_CosS(i * 0x2000) * reach * 0.6f;
        }
        if (!Water_GetSurface(play, at.x, at.z, &surface) || (pos->y > (surface + reach)) || (pos->y < (surface - 260.0f))) {
            continue;
        }
        // From above, because the water can also be below the ground
        at.y = MAX(pos->y, surface) + ((i > 0) ? 40.0f : 5.0f);
        if (BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &at) > (surface - 3.0f)) {
            continue; // Dry land
        }
        at.y = surface;
        power = (pos->y > surface) ? (1.0f - ((pos->y - surface) / reach * 0.6f)) : (1.0f - ((surface - pos->y) / 400.0f));
        power *= (i > 0) ? 0.7f : 1.0f;
        if (power > best) {
            best = power;
            bestPos = at;
        }
        if (i == 0) {
            break;
        }
    }
    if (best > 0.15f) {
        StartBlast(play, &bestPos, best * (isBig ? 1.0f : 0.8f));
    }
}

// All explosions are bombs of the game itself. See destruction.c
static void FindExplosions(PlayState* play) {
    Actor* first = play->actorCtx.actorLists[ACTORCAT_EXPLOSIVES].first;
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_BLASTS; i++) {
        for (actor = first; actor != NULL; actor = actor->next) {
            if ((actor == sSeen[i]) && (actor->params == BOMB_TYPE_EXPLOSION)) {
                break;
            }
        }
        sSeen[i] = actor;
    }
    for (actor = first; actor != NULL; actor = actor->next) {
        s32 empty = -1;

        if ((actor->id != ACTOR_EN_BOM) || (actor->update == NULL) || (actor->params != BOMB_TYPE_EXPLOSION)) {
            continue;
        }
        for (i = 0; i < MAX_BLASTS; i++) {
            if (sSeen[i] == actor) {
                break;
            }
            if (sSeen[i] == NULL) {
                empty = i;
            }
        }
        if ((i == MAX_BLASTS) && (empty >= 0)) {
            sSeen[empty] = actor;
            OnExplosion(play, &actor->world.pos, ((EnBom*)actor)->isPowderKeg);
        }
    }
}

// A column of water shoots up with a crown around it, and then it rains down.
static void UpdateBlast(PlayState* play, Blast* blast) {
    f32 power = blast->power;
    s32 time = blast->time - 1;
    s32 count;
    s32 i;

    if (time == 0) {
        EffectSsGSplash_Spawn(play, &blast->pos, NULL, NULL, 1, (s16)(4200.0f * power));
        for (i = 0; i < 6; i++) {
            Vec3f at = blast->pos;

            at.x += Math_SinS(i * 0x2AAA) * 48.0f * power;
            at.z += Math_CosS(i * 0x2AAA) * 48.0f * power;
            EffectSsGSplash_Spawn(play, &at, NULL, NULL, 1, (s16)(1900.0f * power));
        }
    } else if ((time < 20) && ((time % 3) == 0)) {
        // The splash of the game is over while the fireball still hides it, so it keeps coming.
        Vec3f at = blast->pos;

        at.x += Rand_CenteredFloat(30.0f) * power;
        at.z += Rand_CenteredFloat(30.0f) * power;
        EffectSsGSplash_Spawn(play, &at, NULL, NULL, 1, (s16)((6200.0f - (time * 190.0f)) * power));
    }
    if ((time == 0) || (time == 5) || (time == 11)) {
        AddRing(play, &blast->pos, 30.0f, (10.5f - (time * 0.25f)) * (0.5f + (power * 0.5f)), 26, 235.0f - (time * 8.0f));
    }

    count = (time < 11) ? (s32)(((time < 4) ? 5.0f : 3.0f) * power + 0.5f) : 0;
    for (i = 0; i < count; i++) {
        s32 isColumn = (i % 2) == 0;
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
        f32 out = isColumn ? RandRange(0.0f, 2.2f) : RandRange(4.0f, 8.5f);
        Vec3f at = blast->pos;
        Vec3f velocity;

        velocity.x = Math_SinS(angle) * out;
        velocity.y = (isColumn ? RandRange(17.0f, 29.0f) : RandRange(10.0f, 18.0f)) * (0.45f + (power * 0.55f));
        velocity.z = Math_CosS(angle) * out;
        at.x += velocity.x * 3.0f;
        at.z += velocity.z * 3.0f;
        Foam(play, &at, &velocity, (s16)((isColumn ? 850.0f : 420.0f) * power), isColumn ? 36 : 28, isColumn ? 210 : 230);
    }
    // The drops come back down.
    if ((time > 22) && (time < BLAST_FRAMES)) {
        Vec3f at = blast->pos;
        f32 surface;
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
        f32 out = RandRange(20.0f, 150.0f) * power;

        at.x += Math_SinS(angle) * out;
        at.z += Math_CosS(angle) * out;
        if (Water_GetSurface(play, at.x, at.z, &surface) && (fabsf(surface - at.y) < 5.0f)) {
            EffectSsGSplash_Spawn(play, &at, NULL, NULL, 0, 300);
            EffectSsGRipple_Spawn(play, &at, 30, 300, 0);
        }
    }
    blast->time = (time < BLAST_FRAMES) ? (blast->time + 1) : 0;
}

// The wind of a helicopter pushes the water away in rings, and blows spray off the top when it's really close.
void Water_Downwash(PlayState* play, Vec3f* pos, f32 power) {
    Vec3f at = *pos;
    CollisionPoly* poly;
    s32 bgId;
    f32 surface;
    f32 height;
    s32 count;
    s32 i;

    if (!Water_GetSurface(play, pos->x, pos->z, &surface)) {
        return;
    }
    height = pos->y - surface;
    if ((height < -20.0f) || (height > WASH_HEIGHT)) {
        return;
    }
    at.y = MAX(pos->y, surface) + 5.0f;
    if (BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &at) > (surface - 3.0f)) {
        return; // There is ground above it
    }
    height = MAX(height, 0.0f);
    power *= 1.0f - (height / WASH_HEIGHT);
    at.y = surface;
    if ((play->gameplayFrames % 3) == 0) {
        AddRing(play, &at, 34.0f + (height * 0.25f), 7.5f + (power * 4.5f), 24, 45.0f + (power * 170.0f));
    }
    count = (power > 0.75f) ? 4 : ((power > 0.45f) ? 2 : ((power > 0.3f) ? 1 : 0));
    for (i = 0; i < count; i++) {
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
        f32 out = RandRange(60.0f, 125.0f);
        f32 speed = RandRange(5.0f, 9.0f) * (0.5f + power);
        Vec3f from = at;
        Vec3f velocity;
        f32 checked;

        from.x += Math_SinS(angle) * out;
        from.z += Math_CosS(angle) * out;
        if (!Water_GetSurface(play, from.x, from.z, &checked) || (fabsf(checked - surface) > 5.0f)) {
            continue;
        }
        from.y += 3.0f;
        velocity.x = Math_SinS(angle) * speed;
        velocity.y = RandRange(2.0f, 5.0f) * power;
        velocity.z = Math_CosS(angle) * speed;
        Foam(play, &from, &velocity, (s16)RandRange(24.0f, 60.0f), 11, (u8)(50.0f + (power * 70.0f)));
    }
}

// A cloud of blood that spreads through the water. It stays for as long as there is a body in it, and slowly fades after that.
s32 Water_Bleed(PlayState* play, Vec3f* pos, f32 amount, s32 isBody) {
    Cloud* cloud = NULL;
    f32 surface;
    s32 i;

    if (!Blood_IsEnabled() || !Water_GetSurface(play, pos->x, pos->z, &surface) || (pos->y > (surface - 1.0f)) ||
        (pos->y < (surface - 400.0f))) {
        return false;
    }
    for (i = 0; i < MAX_CLOUDS; i++) {
        if ((sClouds[i].target > 0.0f) && (fabsf(sClouds[i].pos.y - surface) < 5.0f) &&
            (Math_Vec3f_DistXZ(&sClouds[i].pos, pos) < (20.0f + (sClouds[i].radius * 0.6f)))) {
            cloud = &sClouds[i];
            break;
        }
    }
    if (cloud == NULL) {
        // An empty one, or else the weakest
        cloud = &sClouds[0];
        for (i = 1; i < MAX_CLOUDS; i++) {
            if (sClouds[i].target < cloud->target) {
                cloud = &sClouds[i];
            }
        }
        bzero(cloud, sizeof(Cloud));
        cloud->pos = *pos;
        cloud->pos.y = surface;
        cloud->radius = 14.0f;
        cloud->age = (s16)(Rand_ZeroOne() * 1000.0f);
    }
    cloud->target = MIN(cloud->target + amount, 1.0f);
    if (isBody) {
        cloud->hold = 30;
        cloud->pos.x += (pos->x - cloud->pos.x) * 0.05f; // Bodies can drift.
        cloud->pos.z += (pos->z - cloud->pos.z) * 0.05f;
    }
    return true;
}

static void UpdateClouds(PlayState* play) {
    s32 i;
    s32 j;

    if ((play->gameplayFrames % 8) == 0) {
        Corpse_BleedInWater(play);
    }
    for (i = 0; i < MAX_CLOUDS; i++) {
        Cloud* cloud = &sClouds[i];

        if (cloud->target <= 0.0f) {
            continue;
        }
        cloud->age++;
        if (DECR(cloud->hold) == 0) {
            cloud->target -= 1.0f / (20 * 75);
        }
        Math_StepToF(&cloud->amount, cloud->target, 0.012f);
        Math_StepToF(&cloud->radius, 26.0f + (cloud->target * 95.0f), 0.55f);
        if (((cloud->age + i) % 6) != 0) {
            continue;
        }
        for (j = 0; j < (CLOUD_PARTS * 2); j++) {
            s16 angle = (j % CLOUD_PARTS) * (0x10000 / CLOUD_PARTS);
            f32 out = cloud->radius * ((j < CLOUD_PARTS) ? 0.55f : 1.0f);
            f32 surface;

            cloud->isWater[j] = Water_GetSurface(play, cloud->pos.x + (Math_SinS(angle) * out),
                                                 cloud->pos.z + (Math_CosS(angle) * out), &surface) &&
                                (fabsf(surface - cloud->pos.y) < 6.0f);
        }
    }
}

void Water_Update(PlayState* play) {
    s32 i;
    s32 j;

    DECR(sSoundWait);
    UpdateClouds(play);
    FindExplosions(play);
    for (i = 0; i < MAX_BLASTS; i++) {
        if (sBlasts[i].time > 0) {
            UpdateBlast(play, &sBlasts[i]);
        }
    }
    for (i = 0; i < MAX_RINGS; i++) {
        Ring* ring = &sRings[i];

        if (ring->life == 0) {
            continue;
        }
        ring->life--;
        ring->radius += ring->speed;
        for (j = 0; j < RING_PARTS; j++) {
            s16 angle = j * (0x10000 / RING_PARTS);
            f32 surface;

            ring->isWater[j] = Water_GetSurface(play, ring->pos.x + (Math_SinS(angle) * ring->radius),
                                                ring->pos.z + (Math_CosS(angle) * ring->radius), &surface) &&
                               (fabsf(surface - ring->pos.y) < 6.0f);
        }
    }
}

// Drawing

static void DrawRing(PlayState* play, Ring* ring, f32 light) {
    static const f32 sWidth[3] = { 0.72f, 0.90f, 1.0f }; // Steep on the outside, like a wave
    Vtx* vtx = GRAPH_ALLOC(play->state.gfxCtx, 2 * (RING_HALF + 1) * 3 * sizeof(Vtx));
    f32 fade = (f32)ring->life / ring->maxLife;
    f32 scale = ring->radius * 0.001f;
    s32 half;
    s32 i;
    s32 j;

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Translate(ring->pos.x, ring->pos.y + 1.0f, ring->pos.z, MTXMODE_NEW);
    Matrix_Scale(scale, 1.0f, scale, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    for (half = 0; half < 2; half++) {
        Vtx* v = &vtx[half * (RING_HALF + 1) * 3];

        for (i = 0; i <= RING_HALF; i++) {
            s32 part = ((half * RING_HALF) + i) % RING_PARTS;
            s16 angle = part * (0x10000 / RING_PARTS);
            f32 around = part * (6.2831853f / RING_PARTS);
            f32 uneven = 1.0f + (Math_SinF((around * 3.0f) + ring->phase) * 0.035f) +
                         (Math_SinF((around * 5.0f) + (ring->phase * 2.0f)) * 0.025f);
            f32 alpha = ring->isWater[part] ? ring->alpha * fade * (0.7f + (0.3f * Math_SinF((around * 4.0f) - ring->phase))) : 0.0f;

            for (j = 0; j < 3; j++) {
                Vtx* at = &v[(i * 3) + j];

                at->v.ob[0] = (s16)(Math_SinS(angle) * 1000.0f * uneven * sWidth[j]);
                at->v.ob[1] = 0;
                at->v.ob[2] = (s16)(Math_CosS(angle) * 1000.0f * uneven * sWidth[j]);
                at->v.flag = 0;
                at->v.tc[0] = at->v.tc[1] = 0;
                at->v.cn[0] = (u8)(225.0f * light);
                at->v.cn[1] = (u8)(242.0f * light);
                at->v.cn[2] = (u8)(255.0f * light);
                at->v.cn[3] = (j == 1) ? (u8)CLAMP(alpha, 0.0f, 255.0f) : 0;
            }
        }
        gSPVertex(POLY_XLU_DISP++, v, (RING_HALF + 1) * 3, 0);
        for (i = 0; i < RING_HALF; i++) {
            s32 a = i * 3;

            gSP2Triangles(POLY_XLU_DISP++, a, a + 1, a + 3, 0, a + 1, a + 4, a + 3, 0);
            gSP2Triangles(POLY_XLU_DISP++, a + 1, a + 2, a + 4, 0, a + 2, a + 5, a + 4, 0);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

// Two layers that turn in opposite directions, so it never stops moving.
static void DrawCloud(PlayState* play, Cloud* cloud, f32 light) {
    s32 layer;
    s32 i;

    for (layer = 0; layer < 2; layer++) {
        Vtx* vtx = GRAPH_ALLOC(play->state.gfxCtx, CLOUD_VERTS * sizeof(Vtx));
        s16 turn = cloud->age * ((layer == 0) ? 22 : -15);
        f32 repeat = (layer == 0) ? 1100.0f : 1700.0f;
        f32 radius = cloud->radius * ((layer == 0) ? 1.0f : 0.86f);

        for (i = 0; i < CLOUD_VERTS; i++) {
            s32 part = i - 1;
            s16 angle = part * (0x10000 / CLOUD_PARTS);
            f32 out = (i == 0) ? 0.0f : (i <= CLOUD_PARTS) ? 0.55f : 1.0f;
            f32 alpha = (i == 0) ? 215.0f : ((i <= CLOUD_PARTS) && cloud->isWater[part]) ? 165.0f : 0.0f;
            Vtx* v = &vtx[i];

            if ((i > 0) && (i <= CLOUD_PARTS) && !cloud->isWater[part + CLOUD_PARTS]) {
                alpha *= 0.6f;
            }
            v->v.ob[0] = (s16)(Math_SinS(angle) * out * 1000.0f);
            v->v.ob[1] = 0;
            v->v.ob[2] = (s16)(Math_CosS(angle) * out * 1000.0f);
            v->v.flag = 0;
            v->v.tc[0] = (s16)(Math_SinS(angle + turn) * out * repeat);
            v->v.tc[1] = (s16)(Math_CosS(angle + turn) * out * repeat);
            v->v.cn[0] = (u8)(150.0f * light);
            v->v.cn[1] = (u8)(6.0f * light);
            v->v.cn[2] = (u8)(8.0f * light);
            v->v.cn[3] = (u8)(alpha * cloud->amount);
        }
        OPEN_DISPS(play->state.gfxCtx);
        Matrix_Translate(cloud->pos.x, cloud->pos.y + 0.6f + (layer * 0.25f), cloud->pos.z, MTXMODE_NEW);
        Matrix_Scale(radius * 0.001f, 1.0f, radius * 0.001f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
        gSPVertex(POLY_XLU_DISP++, vtx, CLOUD_VERTS, 0);
        for (i = 0; i < CLOUD_PARTS; i++) {
            s32 next = (i + 1) % CLOUD_PARTS;

            gSP1Triangle(POLY_XLU_DISP++, 0, 1 + i, 1 + next, 0);
            gSP2Triangles(POLY_XLU_DISP++, 1 + i, 1 + CLOUD_PARTS + i, 1 + CLOUD_PARTS + next, 0, 1 + i, 1 + CLOUD_PARTS + next,
                          1 + next, 0);
        }
        CLOSE_DISPS(play->state.gfxCtx);
    }
}

void Water_Draw(PlayState* play) {
    CurrentEnvLightSettings* env = &play->envCtx.lightSettings;
    f32 light = (env->ambientColor[0] + env->ambientColor[1] + env->ambientColor[2] +
                 ((env->light1Color[0] + env->light1Color[1] + env->light1Color[2]) * 0.6f)) / 765.0f;
    s32 isAny = false;
    s32 hasClouds = false;
    s32 i;

    for (i = 0; i < MAX_RINGS; i++) {
        isAny |= sRings[i].life > 0;
    }
    for (i = 0; i < MAX_CLOUDS; i++) {
        hasClouds |= sClouds[i].amount > 0.0f;
    }
    isAny |= hasClouds;
    if (!isAny) {
        return;
    }
    light = CLAMP(light, 0.45f, 1.0f);
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    if (hasClouds) {
        BloodTextures_Make();
        gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
        gSPDisplayList(POLY_XLU_DISP++, BloodTextures_GetCloud());
        gDPSetCombineLERP(POLY_XLU_DISP++, TEXEL0, 0, SHADE, 0, TEXEL0, 0, SHADE, 0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
        CLOSE_DISPS(play->state.gfxCtx);
        for (i = 0; i < MAX_CLOUDS; i++) {
            if (sClouds[i].amount > 0.0f) {
                DrawCloud(play, &sClouds[i], light);
            }
        }
        OPEN_DISPS(play->state.gfxCtx);
        gDPPipeSync(POLY_XLU_DISP++);
    }
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    CLOSE_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_RINGS; i++) {
        if (sRings[i].life > 0) {
            DrawRing(play, &sRings[i], light);
        }
    }
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_XLU_DISP++);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    CLOSE_DISPS(play->state.gfxCtx);
}

void Water_Reset(void) {
    bzero(sRings, sizeof(sRings));
    bzero(sBlasts, sizeof(sBlasts));
    bzero(sSeen, sizeof(sSeen));
    bzero(sClouds, sizeof(sClouds));
}
