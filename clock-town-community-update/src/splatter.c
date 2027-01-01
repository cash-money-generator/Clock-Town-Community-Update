#include "blood_textures.h"
#include "link.h"
#include "flesh.h"
#include "gore.h"
#include "tracks.h"
#include "recompconfig.h"
#include "rt64_extended_gbi.h"

// Blood that stays. Flying drops are traced through the level, and leave a stain on the first floor, wall or ceiling
// they touch. Stains stay until the area is left, or until so many have been added that the oldest are reused.

#define MAX_SPLATS 600
#define MAX_DROPS 340
// Shapes of stains: the first blots, then the tracks, and after those the newer pictures of blood. It has to fit in 8 bits.
#define SHAPE_COUNT (PICTURE_COUNT + TRACK_PICTURES)
#define IS_TRACK(shape) (((shape) >= BLOT_COUNT) && ((shape) < (BLOT_COUNT + TRACK_PICTURES)))
#define MAX_PRINTS 500
#define MAX_PALE 260
#define MAX_WALL_SPOTS 48
#define DROP_ID 0x00F1EC00U
#define BATCH_ID 0x4C7E0000
#define SPLAT_ID 0x4C7E1000
#define SHINE_ID 0x4C7E2000
#define DRY_START 2700.0f // Time of the clock before it gets darker, about an hour
#define DRY_TIME 9000.0f
#define WASH_FRAMES 1500.0f
#define SHAPE_VERTS 4
#define SHAPE_SIZE (100.0f * BLOT_EXTENT)
#define FULL_SHADE 140
#define INSIDE_SHADE 122 // The same for all, see blood_textures.c
#define MAX_POOLS 160
#define MAX_RAIN_RINGS 48
#define RAIN_RING_FRAMES 9
#define DROP_LIFE 60

// What the Blood Amount option changes
typedef struct {
    s32 splats;
    s32 drops;
    f32 count;
    s32 pieces; // Per NPC that is blown up
    s32 flesh;
    f32 distance;
} GoreLevel;

typedef enum {
    KIND_BLOOD,
    KIND_PRINT, // Footprints and tracks, which have a limit of their own
    KIND_PALE,  // Thinned by the rain
} StainKind;

static GoreLevel sLevels[] = {
    { 80, 60, 0.3f, 3, 35, 900.0f },
    { 220, 130, 0.55f, 5, 80, 1300.0f },
    { MAX_SPLATS, MAX_DROPS, 1.0f, MAX_PIECES, 160, 2500.0f },
};
static GoreLevel* sLevel = &sLevels[1];

typedef struct {
    MtxF mtx; // Rotation and position on the surface, without scale
    f32 size;
    f32 targetSize;
    f32 stretch;
    f32 targetStretch;
    f32 flow; // How fast a drop runs down, 0 for everything else
    f32 puddle; // At the end of that
    u8 shape;
    u8 shade;
    u8 kind;
    u8 known; // See link.h
} Splat;

typedef struct {
    Vec3f pos;
    Vec3f checkedPos; // Everything up to here is known to be free of walls
    Vec3f velocity;
    f32 size;
    u32 seed; // For what happens when it lands
    s16 spin;
    s16 link; // The one that it hangs together with, or -1
    u8 life;
    u8 isFine; // Too small to leave anything behind
    u8 generation;
} Drop;

// Large enough for the rain to be seen on it
typedef struct {
    MtxF mtx;
    f32 size; // 0 if it isn't used
    f32 shown; // While it is still spreading
    f32 stretch;
    u32 time;
    s16 scene;
    s8 isCovered; // -1 if that isn't known yet
    u8 hasHalo;
    u8 streams;
    u8 known;
} Pool;

// Where the rain can wash some of it down
typedef struct {
    Vec3f pos;
    Vec3f n;
    f32 size; // 0 if it isn't used
    s16 scene;
    s8 isCovered;
    u8 streams;
} WallSpot;

typedef struct {
    MtxF* mtx;
    Vec3f pos;
    f32 size;
    u8 life;
} RainRing;

static Splat sSplats[MAX_SPLATS];
static s32 sSplatCount;
static s32 sNextSplat;
static Drop sDrops[MAX_DROPS];
static s32 sNextDrop;

static Pool sPools[MAX_POOLS];
static s32 sNextPool;
static WallSpot sWallSpots[MAX_WALL_SPOTS];
static s32 sNextWallSpot;
static RainRing sRainRings[MAX_RAIN_RINGS];
static s32 sNextRainRing;
static f32 sWetness; // 1 after some time in the rain

static Vtx sShapeVtx[SHAPE_VERTS] = {
    VTX(-170, 0, -170, 0, 0, 255, 255, 255, 255),
    VTX(-170, 0, 170, 0, 2048, 255, 255, 255, 255),
    VTX(170, 0, 170, 2048, 2048, 255, 255, 255, 255),
    VTX(170, 0, -170, 2048, 0, 255, 255, 255, 255),
};

static Vtx sRingShapeVtx[SHAPE_VERTS] = {
    VTX(-170, 0, -170, 0, 0, 255, 255, 255, 255),
    VTX(-170, 0, 170, 0, 1024, 255, 255, 255, 255),
    VTX(170, 0, 170, 1024, 1024, 255, 255, 255, 255),
    VTX(170, 0, -170, 1024, 0, 255, 255, 255, 255),
};

static Gfx sRingShapeDL[] = {
    gsSPVertex(sRingShapeVtx, SHAPE_VERTS, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSPEndDisplayList(),
};

static Gfx sShapeDL[] = {
    gsSPVertex(sShapeVtx, SHAPE_VERTS, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSPEndDisplayList(),
};

static Vtx sDropVtx[] = {
    VTX(-100, 0, -100, 0, 0, 255, 255, 255, 255),
    VTX(-100, 0, 100, 0, 1024, 255, 255, 255, 255),
    VTX(100, 0, 100, 1024, 1024, 255, 255, 255, 255),
    VTX(100, 0, -100, 1024, 0, 255, 255, 255, 255),
};

static Gfx sDropDL[] = {
    gsSPVertex(sDropVtx, 4, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSPEndDisplayList(),
};

// Dried blood: stains that have stopped spreading become part of a group that doesn't change anymore and is drawn as a
// whole. With the setting for keeping bodies they are never removed. Otherwise they are temporary: the oldest ones go when
// there are too many, and all of them go when the area is left.

#define MAX_BATCHES 512
#define BATCH_SPLATS 32
#define OPEN_BATCHES 6
#define BATCH_RADIUS 600.0f
#define BATCH_SCALE 16.0f
#define SPLAT_COMMANDS 3

typedef struct {
    s16 scene;
    s16 count; // 0 if it isn't used
    u8 isClosed;
    u8 isTemporary;
    u8 kind;
    u8 hidden; // How many of the first ones are gone again
    s8 isCovered; // From the rain, -1 if that isn't known yet
    f32 wash;     // How much of it the rain has taken out
    u32 time;     // Of the last one
    f32 radius;
    Vec3f origin;
    Vtx vtx[BATCH_SPLATS][SHAPE_VERTS];
    Gfx splatDL[BATCH_SPLATS][SPLAT_COMMANDS];
    Gfx allDL[2][(BATCH_SPLATS * 2) + 1]; // Only once it is closed. The second one is for the insides.
    u8 shapes[BATCH_SPLATS];
    u8 known[BATCH_SPLATS];
    u8 allKnown; // The players who know all of them
    u32 unchecked; // Which ones may have nothing below them, see CheckHoles
} SplatBatch;

static SplatBatch sBatches[MAX_BATCHES];
static s32 sNextBatch;
static s32 sHasPrinted;
static s16 sScene = -1;

// dry begin
static Gfx* GetPicture(s32 shape, s32 isInside) {
    if (IS_TRACK(shape)) {
        return Tracks_GetPicture(shape - BLOT_COUNT);
    }
    if (shape >= BLOT_COUNT) {
        shape -= TRACK_PICTURES;
    }
    return isInside ? BloodTextures_GetInside(shape) : BloodTextures_GetBlot(shape);
}

static void CloseBatch(SplatBatch* batch) {
    s32 isInside;
    s32 first;
    s32 i;

    for (isInside = 0; isInside < 2; isInside++) {
        Gfx* gfx = batch->allDL[isInside];
        u32 done = 0; // One bit for each stain

        // One picture after the other
        for (first = 0; first < batch->count; first++) {
            s32 shape = batch->shapes[first];

            if ((done & (1U << first)) || (isInside && IS_TRACK(shape))) {
                continue;
            }
            gSPDisplayList(gfx++, GetPicture(shape, isInside));
            for (i = first; i < batch->count; i++) {
                if (batch->shapes[i] == shape) {
                    done |= 1U << i;
                    gSPDisplayList(gfx++, batch->splatDL[i]);
                }
            }
        }
        gSPEndDisplayList(gfx++);
    }
    batch->isClosed = true;
}

static SplatBatch* GetBatch(Vec3f* pos, s32 kind, s32 scene) {
    s32 isTemporary = !Respawn_KeepsBodies();
    SplatBatch* batch;
    s32 i;

    // Only the last few are still open.
    for (i = 1; i <= OPEN_BATCHES; i++) {
        batch = &sBatches[(sNextBatch + MAX_BATCHES - i) % MAX_BATCHES];
        if ((batch->count > 0) && !batch->isClosed && (batch->scene == scene) && (batch->isTemporary == isTemporary) && (batch->kind == kind) &&
            (Math_Vec3f_DistXYZ(pos, &batch->origin) < BATCH_RADIUS)) {
            return batch;
        }
    }
    batch = &sBatches[(sNextBatch + MAX_BATCHES - OPEN_BATCHES) % MAX_BATCHES];
    if ((batch->count > 0) && !batch->isClosed) {
        CloseBatch(batch);
    }
    batch = &sBatches[sNextBatch];
    sNextBatch = (sNextBatch + 1) % MAX_BATCHES;
    batch->scene = scene;
    batch->allKnown = 0xFF;
    batch->count = 0;
    batch->isClosed = false;
    batch->isTemporary = isTemporary;
    batch->kind = kind;
    batch->isCovered = -1;
    batch->wash = 0.0f;
    batch->hidden = 0;
    batch->unchecked = 0;
    batch->radius = 0.0f;
    batch->origin = *pos;
    return batch;
}

// Its corners are there already.
static void FinishSplat(SplatBatch* batch, s32 shape, u32 time, u8 known) {
    Gfx* gfx = batch->splatDL[batch->count];

    gSPVertex(gfx++, batch->vtx[batch->count], SHAPE_VERTS, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 0, 2, 3, 0);
    gSPEndDisplayList(gfx++);
    batch->shapes[batch->count] = shape;
    batch->known[batch->count] = known;
    batch->allKnown &= known;

    batch->time = time;
    batch->count++;
    if (batch->count == BATCH_SPLATS) {
        CloseBatch(batch);
    }
}

static void DrySplat(Splat* splat) {
    MtxF* mf = &splat->mtx;
    Vtx* shape = sShapeVtx;
    SplatBatch* batch;
    Vtx* vtx;
    Vec3f pos;
    f32 sizeX = splat->targetSize * 0.01f;
    f32 sizeZ = sizeX * splat->targetStretch;
    f32 shift = splat->targetSize * (splat->targetStretch - 1.0f);
    s32 i;

    if (splat->targetSize <= 0.0f) {
        return;
    }
    pos.x = mf->xw;
    pos.y = mf->yw;
    pos.z = mf->zw;
    batch = GetBatch(&pos, splat->kind, sScene);
    vtx = batch->vtx[batch->count];
    for (i = 0; i < SHAPE_VERTS; i++) {
        f32 x = shape[i].v.ob[0] * sizeX;
        f32 z = (shape[i].v.ob[2] * sizeZ) + shift;
        f32 dx = (mf->xx * x) + (mf->xy * 0.1f) + (mf->xz * z) + pos.x - batch->origin.x;
        f32 dy = (mf->yx * x) + (mf->yy * 0.1f) + (mf->yz * z) + pos.y - batch->origin.y;
        f32 dz = (mf->zx * x) + (mf->zy * 0.1f) + (mf->zz * z) + pos.z - batch->origin.z;

        vtx[i] = shape[i];
        vtx[i].v.ob[0] = dx * BATCH_SCALE;
        vtx[i].v.ob[1] = dy * BATCH_SCALE;
        vtx[i].v.ob[2] = dz * BATCH_SCALE;
        vtx[i].v.cn[0] = vtx[i].v.cn[1] = vtx[i].v.cn[2] = (splat->shade * 255) / FULL_SHADE;
        batch->radius = MAX(batch->radius, sqrtf(SQ(dx) + SQ(dy) + SQ(dz)));
    }
    batch->unchecked |= 1U << batch->count; // A small part of it can still stick out over an edge.
    FinishSplat(batch, splat->shape, Respawn_GetTime(), splat->known);
}
// dry end

// All in one point
static void HideStain(Vtx* vtx) {
    s32 i;

    for (i = 1; i < SHAPE_VERTS; i++) {
        vtx[i] = vtx[0];
    }
}

// Nobody can step in it anymore.
static void ForgetPool(SplatBatch* batch, Vtx* vtx) {
    f32 x = batch->origin.x + ((vtx[0].v.ob[0] + vtx[2].v.ob[0]) / (2.0f * BATCH_SCALE));
    f32 z = batch->origin.z + ((vtx[0].v.ob[2] + vtx[2].v.ob[2]) / (2.0f * BATCH_SCALE));
    s32 i;

    for (i = 0; i < MAX_POOLS; i++) {
        if ((sPools[i].size > 0.0f) && (fabsf(sPools[i].mtx.xw - x) < (sPools[i].size * 0.5f)) &&
            (fabsf(sPools[i].mtx.zw - z) < (sPools[i].size * 0.5f)) &&
            (fabsf(sPools[i].size - (fabsf(vtx[0].v.ob[0] - vtx[2].v.ob[0]) + fabsf(vtx[0].v.ob[2] - vtx[2].v.ob[2])) / (3.4f * BATCH_SCALE)) <
             (sPools[i].size * 0.6f))) {
            sPools[i].size = 0.0f;
            return;
        }
    }
}

// Prints always have a limit, also when everything else stays.
static s32 IsLimited(SplatBatch* batch, s32 kind) {
    return (batch->kind == kind) && ((kind != KIND_BLOOD) || batch->isTemporary);
}

static void LimitTemporary(s32 max, s32 kind) {
    s32 total = 0;
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        if (IsLimited(&sBatches[i], kind)) {
            total += sBatches[i].count - sBatches[i].hidden;
        }
    }
    // From the oldest to the newest
    for (i = 0; (i < MAX_BATCHES) && (total > max); i++) {
        SplatBatch* batch = &sBatches[(sNextBatch + i) % MAX_BATCHES];

        if (!IsLimited(batch, kind)) {
            continue;
        }
        while ((batch->hidden < batch->count) && (total > max)) {
            if (kind == KIND_BLOOD) {
                ForgetPool(batch, batch->vtx[batch->hidden]);
            }
            HideStain(batch->vtx[batch->hidden++]);
            total--;
        }
        if (batch->hidden == batch->count) {
            batch->count = batch->hidden = 0;
        }
    }
}

// Which groups are there to be seen
static s32 IsBatchHere(PlayState* play, SplatBatch* batch, s32 keepsBodies) {
    return (batch->count > 0) && (batch->scene == play->sceneId) && (batch->isTemporary || keepsBodies);
}

void Splatter_Forget(u32 time) {
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        if (sBatches[i].time > time) {
            sBatches[i].count = sBatches[i].hidden = 0;
        }
    }
    bzero(sPools, sizeof(sPools));
    bzero(sWallSpots, sizeof(sWallSpots));
    Gore_Forget(time);
}

void Splatter_ForgetAll(void) {
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        sBatches[i].count = sBatches[i].hidden = 0;
    }
    bzero(sPools, sizeof(sPools));
    bzero(sWallSpots, sizeof(sWallSpots));
    Gore_ForgetAll();
}

static s32 IsBetween(f32 x, f32 y, f32 z, Vec3f* min, Vec3f* max) {
    return (x > min->x) && (x < max->x) && (y > min->y) && (y < max->y) && (z > min->z) && (z < max->z);
}

// What they were on is gone.
void Splatter_RemoveInside(Vec3f* min, Vec3f* max) {
    s32 i;
    s32 k;

    Gore_RemoveInside(min, max);
    for (i = 0; i < MAX_WALL_SPOTS; i++) {
        if (IsBetween(sWallSpots[i].pos.x, sWallSpots[i].pos.y, sWallSpots[i].pos.z, min, max)) {
            sWallSpots[i].size = 0.0f;
        }
    }

    for (i = 0; i < sSplatCount; i++) {
        Splat* splat = &sSplats[i];

        if (IsBetween(splat->mtx.xw, splat->mtx.yw, splat->mtx.zw, min, max)) {
            splat->size = splat->targetSize = 0.0f;
        }
    }
    for (i = 0; i < MAX_POOLS; i++) {
        if (IsBetween(sPools[i].mtx.xw, sPools[i].mtx.yw, sPools[i].mtx.zw, min, max)) {
            sPools[i].size = 0.0f;
        }
    }
    for (i = 0; i < MAX_BATCHES; i++) {
        SplatBatch* batch = &sBatches[i];

        if (batch->scene != sScene) {
            continue;
        }
        for (k = 0; k < batch->count; k++) {
            Vtx* vtx = batch->vtx[k];

            // The middle, between two opposite corners
            if (!IsBetween(batch->origin.x + ((vtx[0].v.ob[0] + vtx[2].v.ob[0]) / (2.0f * BATCH_SCALE)),
                           batch->origin.y + ((vtx[0].v.ob[1] + vtx[2].v.ob[1]) / (2.0f * BATCH_SCALE)),
                           batch->origin.z + ((vtx[0].v.ob[2] + vtx[2].v.ob[2]) / (2.0f * BATCH_SCALE)), min, max)) {
                continue;
            }
            HideStain(vtx);
        }
    }
}

// New holes, where stains could be in the air now
u32 osGetCount(void);

#define MAX_HOLES 12
#define HOLE_TIME (3 * 46875) // 3 ms
typedef struct {
    Vec3f pos;
    f32 radius;
} Hole;

static Hole sHoles[MAX_HOLES];
static s32 sHoleCount;
static s32 sHoleBatch;

// Takes away what hangs in the air around here.
void Splatter_CheckStains(Vec3f* pos, f32 radius) {
    Hole* hole;

    if (sHoleCount < MAX_HOLES) {
        hole = &sHoles[sHoleCount++];
        hole->pos = *pos;
        hole->radius = radius;
        return;
    }
    hole = &sHoles[MAX_HOLES - 1];
    hole->radius = MAX(hole->radius, Math_Vec3f_DistXYZ(&hole->pos, pos) + radius);
    sHoleBatch = 0; // Once more, for the larger one
}

void Splatter_OnHole(Vec3f* pos, f32 radius) {
    Gore_OnHole(pos, radius);
    Splatter_CheckStains(pos, radius);
}

static void CropStain(PlayState* play, SplatBatch* batch, Vtx* vtx, Hole* hole) {
    Vtx was[SHAPE_VERTS];
    Vec3f corners[SHAPE_VERTS];
    Vec3f middle;
    f32 left[2][2];
    f32 part;
    s32 i;
    s32 k;

    for (i = 0; i < SHAPE_VERTS; i++) {
        was[i] = vtx[i];
        corners[i].x = batch->origin.x + (vtx[i].v.ob[0] / BATCH_SCALE);
        corners[i].y = batch->origin.y + (vtx[i].v.ob[1] / BATCH_SCALE);
        corners[i].z = batch->origin.z + (vtx[i].v.ob[2] / BATCH_SCALE);
    }
    middle.x = (corners[0].x + corners[2].x) * 0.5f;
    middle.y = (corners[0].y + corners[2].y) * 0.5f;
    middle.z = (corners[0].z + corners[2].z) * 0.5f;
    if ((hole != NULL) && (Math_Vec3f_DistXYZ(&middle, &hole->pos) > ((hole->radius * 1.3f) + Math_Vec3f_DistXYZ(&middle, &corners[0])))) {
        return;
    }
    part = Surface_CropStain(play, corners, left);
    if (part >= 1.0f) {
        return;
    }
    if (part < 0.7f) {
        ForgetPool(batch, vtx);
    }
    if (part < 0.2f) {
        HideStain(vtx);
        return;
    }
    for (i = 0; i < SHAPE_VERTS; i++) {
        f32 u = left[0][(i == 1) || (i == 2)];
        f32 v = left[1][i >= 2];

        for (k = 0; k < 3; k++) {
            vtx[i].v.ob[k] = was[0].v.ob[k] + ((was[1].v.ob[k] - was[0].v.ob[k]) * u) + ((was[3].v.ob[k] - was[0].v.ob[k]) * v);
        }
        for (k = 0; k < 2; k++) {
            vtx[i].v.tc[k] = was[0].v.tc[k] + ((was[1].v.tc[k] - was[0].v.tc[k]) * u) + ((was[3].v.tc[k] - was[0].v.tc[k]) * v);
        }
    }
    batch->unchecked |= 1U << ((vtx - batch->vtx[0]) / SHAPE_VERTS); // What is left is looked at more closely.
}

static void CheckHoles(PlayState* play) {
    u32 start = osGetCount();
    s32 i;
    s32 k;

    // What they were on can be gone since we were here, or only in this game.
    for (i = 0; (i < MAX_BATCHES) && (play->roomCtx.curRoom.segment != NULL); i++) {
        SplatBatch* batch = &sBatches[i];
        u32 again = 0;

        if ((batch->unchecked == 0) || (batch->count == 0) || (batch->scene != play->sceneId)) {
            continue;
        }
        if ((osGetCount() - start) > HOLE_TIME) {
            return;
        }
        // Only the room that we are in is known.
        for (k = 0; (k < batch->count) && (play->roomList.count == 1); k++) {
            if (batch->unchecked & (1U << k)) {
                batch->unchecked &= ~(1U << k);
                CropStain(play, batch, batch->vtx[k], NULL);
                again |= batch->unchecked & (1U << k);
            }
        }
        batch->unchecked = again;
    }

    while (sHoleCount > 0) {
        Hole* hole = &sHoles[0];

        // The ones that are still spreading are done at once, so that there's only one kind to look at.
        for (i = 0; (sHoleBatch == 0) && (i < sSplatCount); i++) {
            Splat* splat = &sSplats[i];
            Vec3f pos = { splat->mtx.xw, splat->mtx.yw, splat->mtx.zw };

            if ((splat->targetSize > 0.0f) && (Math_Vec3f_DistXYZ(&pos, &hole->pos) <
                ((hole->radius * 1.3f) + (splat->targetSize * 2.4f * MAX(splat->targetStretch, 1.0f))))) {
                DrySplat(splat);
                splat->size = splat->targetSize = splat->puddle = splat->flow = 0.0f;
                splat->stretch = splat->targetStretch;
            }
        }
        for (; sHoleBatch < MAX_BATCHES; sHoleBatch++) {
            SplatBatch* batch = &sBatches[sHoleBatch];

            if ((batch->count == 0) || (batch->scene != play->sceneId) ||
                (Math_Vec3f_DistXYZ(&batch->origin, &hole->pos) > (batch->radius + (hole->radius * 1.3f)))) {
                continue;
            }
            if ((osGetCount() - start) > HOLE_TIME) {
                return;
            }
            for (i = 0; i < batch->count; i++) {
                CropStain(play, batch, batch->vtx[i], hole);
            }
        }
        sHoleBatch = 0;
        sHoleCount--;
        for (i = 0; i < sHoleCount; i++) {
            sHoles[i] = sHoles[i + 1];
        }
    }
}

static f32 GetDryness(u32 time) {
    return CLAMP(((f32)(s32)(Respawn_GetTime() - time) - DRY_START) / DRY_TIME, 0.0f, 1.0f);
}

// What the rain has thinned: light and see-through, without a dark edge
static void SetPaleColors(PlayState* play, f32 brightness) {
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, (u8)(172.0f * brightness), (u8)(48.0f * brightness), (u8)(42.0f * brightness), 118);
    gDPSetEnvColor(POLY_OPA_DISP++, (u8)(118.0f * brightness), (u8)(20.0f * brightness), (u8)(18.0f * brightness), 255);
    CLOSE_DISPS(play->state.gfxCtx);
}

// From the dark edge where it dries first to the light on it. More shiny in the rain, which also takes some of it away. Old
// blood gets dark and brown.
static void SetColors(PlayState* play, f32 shade, f32 brightness, f32 dry, f32 wash) {
    f32 shine = sWetness * 14.0f * brightness;

    shade *= brightness;

    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, (u8)MIN((shade * (1.18f - (0.50f * dry) + (0.12f * wash))) + shine, 255.0f),
                    (u8)((shade * (0.045f + (0.13f * dry) + (0.24f * wash))) + shine),
                    (u8)((shade * (0.05f + (0.05f * dry) + (0.21f * wash))) + shine), (u8)(244.0f - (96.0f * wash)));
    gDPSetEnvColor(POLY_OPA_DISP++, (u8)(shade * (0.27f - (0.10f * dry) + (0.30f * wash))), (u8)(shade * 0.05f * (dry + wash)),
                   (u8)(shade * 0.04f * wash), 255);
    CLOSE_DISPS(play->state.gfxCtx);
}

// Made for the edges, and used again for the insides
static Mtx* sBatchMtx[MAX_BATCHES];
static Mtx* sSplatMtx[MAX_SPLATS];

typedef enum { PASS_PALE, PASS_EDGE, PASS_INSIDE, PASS_COUNT } DrawPass;

// The insides leave out the brightness of each one.
static void SetPass(PlayState* play, s32 isInside) {
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    if (isInside) {
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0,
                          COMBINED, 0, 0, 0, COMBINED);
    } else {
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, COMBINED, 0,
                          SHADE, 0, 0, 0, 0, COMBINED);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void PlaceDried(PlayState* play, s32 keepsBodies) {
    Vec3f* eye = &play->view.eye;
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        SplatBatch* batch = &sBatches[i];
        // Slightly smaller, seen from the camera: that looks just the same, but it is in front of the floor everywhere.
        f32 nearer = 1.0f - 0.006f;
        f32 dx;
        f32 dy;
        f32 dz;

        sBatchMtx[i] = NULL;
        if (!IsBatchHere(play, batch, keepsBodies) || !Camera_CanSee(play, &batch->origin, batch->radius, sLevel->distance)) {
            continue;
        }
        dx = batch->origin.x - eye->x;
        dy = batch->origin.y - eye->y;
        dz = batch->origin.z - eye->z;
        Matrix_Translate(eye->x + (dx * nearer), eye->y + (dy * nearer), eye->z + (dz * nearer), MTXMODE_NEW);
        Matrix_Scale(nearer / BATCH_SCALE, nearer / BATCH_SCALE, nearer / BATCH_SCALE, MTXMODE_APPLY);
        sBatchMtx[i] = Matrix_Finalize(play->state.gfxCtx);
    }
}

// The render mode is the same as for the fresh ones.
static void DrawDried(PlayState* play, f32 brightness, DrawPass pass) {
    s32 isInside = pass == PASS_INSIDE;
    s32 last = -1;
    s32 i;
    s32 k;

    OPEN_DISPS(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_LIGHTING);
    if (pass == PASS_PALE) {
        SetPaleColors(play, brightness);
    }
    for (i = 0; i < MAX_BATCHES; i++) {
        SplatBatch* batch = &sBatches[i];

        if ((sBatchMtx[i] == NULL) || ((batch->kind == KIND_PALE) != (pass == PASS_PALE))) {
            continue;
        }
        if (pass != PASS_PALE) {
            // In steps, so most of them can share their color
            s32 dry = (s32)(GetDryness(batch->time) * 12.0f);
            s32 wash = (s32)(batch->wash * 12.0f);

            if (last != ((dry * 16) + wash)) {
                last = (dry * 16) + wash;
                SetColors(play, isInside ? INSIDE_SHADE : FULL_SHADE, brightness, dry / 12.0f, wash / 12.0f);
            }
        }
        POLY_OPA_DISP = FocusView_Still(POLY_OPA_DISP, BATCH_ID + i);
        gSPMatrix(POLY_OPA_DISP++, sBatchMtx[i], G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        if (batch->isClosed) {
            gSPDisplayList(POLY_OPA_DISP++, batch->allDL[isInside]);
        } else {
            for (k = 0; k < batch->count; k++) {
                if (isInside && IS_TRACK(batch->shapes[k])) {
                    continue;
                }
                gSPDisplayList(POLY_OPA_DISP++, GetPicture(batch->shapes[k], isInside));
                gSPDisplayList(POLY_OPA_DISP++, batch->splatDL[k]);
            }
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

s32 Splatter_ScaleCount(s32 count) {
    return MAX((s32)((count * sLevel->count) + 0.5f), 1);
}

s32 Splatter_GetMaxPieces(void) {
    return sLevel->pieces;
}

// For those who are somewhere else, see link.h

typedef struct {
    s16 scene;
    u8 kind;
    u8 count;
    u32 time;
    Vec3f origin;
    struct {
        s16 corners[3][3]; // The last one follows from the others.
        u8 shape;
        u8 light;
    } splats[BATCH_SPLATS];
} SplatNews;

static void TellBatch(SplatBatch* batch) {
    static SplatNews sNews;
    s32 i;
    s32 k;
    s32 n;

    bzero(&sNews, sizeof(sNews));
    sNews.scene = batch->scene;
    sNews.kind = batch->kind;
    sNews.time = batch->time;
    sNews.origin = batch->origin;
    for (i = batch->hidden; i < batch->count; i++) {
        if (batch->known[i] & gLinkTell) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            for (n = 0; n < 3; n++) {
                sNews.splats[sNews.count].corners[k][n] = batch->vtx[i][k].v.ob[n];
            }
        }
        sNews.splats[sNews.count].shape = batch->shapes[i];
        sNews.splats[sNews.count++].light = batch->vtx[i][0].v.cn[0];
        batch->known[i] |= gLinkTell;
    }
    batch->allKnown |= gLinkTell;
    if (sNews.count > 0) {
        Link_Tell(MEM_SPLATS, batch->time, &sNews,
                  sizeof(sNews) - ((BATCH_SPLATS - sNews.count) * sizeof(sNews.splats[0])));
    }
}

void Splatter_Tell(void) {
    s32 keepsBodies = Respawn_KeepsBodies();
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        SplatBatch* batch = &sBatches[i];

        if ((batch->count > 0) && Link_CanTell(batch->allKnown) && (keepsBodies || Link_IsAlong(batch->scene))) {
            TellBatch(batch);
        }
    }
    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];

        if ((pool->size > 0.0f) && Link_CanTell(pool->known) && (keepsBodies || Link_IsAlong(pool->scene))) {
            pool->known |= gLinkTell;
            Link_Tell(MEM_POOL, pool->time, pool, sizeof(Pool));
        }
    }
}

static void LearnSplats(SplatNews* news, s32 bytes) {
    s32 i;
    s32 k;
    s32 n;

    if ((news->count > BATCH_SPLATS) || (news->kind > KIND_PALE) ||
        (bytes < (s32)(sizeof(SplatNews) - ((BATCH_SPLATS - news->count) * sizeof(news->splats[0]))))) {
        return;
    }
    for (i = 0; i < news->count; i++) {
        SplatBatch* batch;
        Vtx* vtx;
        Vec3f pos;
        f32 corners[SHAPE_VERTS][3];
        f32* origin = &news->origin.x;

        if (news->splats[i].shape >= SHAPE_COUNT) {
            continue;
        }
        for (n = 0; n < 3; n++) {
            for (k = 0; k < 3; k++) {
                corners[k][n] = (news->splats[i].corners[k][n] / BATCH_SCALE) + origin[n];
            }
            corners[3][n] = corners[0][n] + corners[2][n] - corners[1][n];
        }
        pos.x = (corners[0][0] + corners[2][0]) * 0.5f;
        pos.y = (corners[0][1] + corners[2][1]) * 0.5f;
        pos.z = (corners[0][2] + corners[2][2]) * 0.5f;
        batch = GetBatch(&pos, news->kind, news->scene);
        vtx = batch->vtx[batch->count];
        origin = &batch->origin.x;
        for (k = 0; k < SHAPE_VERTS; k++) {
            f32 dist = 0.0f;

            vtx[k] = sShapeVtx[k];
            for (n = 0; n < 3; n++) {
                f32 at = corners[k][n] - origin[n];

                vtx[k].v.ob[n] = at * BATCH_SCALE;
                vtx[k].v.cn[n] = news->splats[i].light;
                dist += SQ(at);
            }
            batch->radius = MAX(batch->radius, sqrtf(dist));
        }
        batch->unchecked |= 1U << batch->count;
        FinishSplat(batch, news->splats[i].shape, news->time, 0xFF);
    }
    sHasPrinted = true; // So that there aren't too many
}

void Splatter_Learn(MemoryKind kind, void* data, s32 bytes) {
    if (kind == MEM_SPLATS) {
        LearnSplats(data, bytes);
    } else if (MEM_IS(Pool, bytes)) {
        Pool* pool = &sPools[sNextPool];

        sNextPool = (sNextPool + 1) % MAX_POOLS;
        *pool = *(Pool*)data;
        pool->shown = pool->size;
        pool->isCovered = -1;
        pool->streams = 0;
        pool->known = 0xFF;
    }
}

void Splatter_MarkKnown(u8 set, u8 clear) {
    s32 i;
    s32 k;

    for (i = 0; i < MAX_BATCHES; i++) {
        LINK_MARK(sBatches[i].allKnown, set, clear);
        for (k = 0; k < BATCH_SPLATS; k++) {
            LINK_MARK(sBatches[i].known[k], set, clear);
        }
    }
    for (i = 0; i < sSplatCount; i++) {
        LINK_MARK(sSplats[i].known, set, clear);
    }
    for (i = 0; i < MAX_POOLS; i++) {
        LINK_MARK(sPools[i].known, set, clear);
    }
}

void Splatter_Reset(void) {
    Tracks_Reset();
    BloodTextures_Make(); // While the area loads anyway
    s32 i;

    if (Respawn_KeepsBodies()) {
        for (i = 0; i < sSplatCount; i++) {
            DrySplat(&sSplats[i]);
        }
    } else {
        LimitTemporary(0, KIND_BLOOD);
        LimitTemporary(0, KIND_PRINT);
        LimitTemporary(0, KIND_PALE);
        bzero(sPools, sizeof(sPools));
        bzero(sWallSpots, sizeof(sWallSpots));
    }
    for (i = 0; i < MAX_BATCHES; i++) {
        sBatches[i].unchecked = 0xFFFFFFFF;
    }
    Gore_Reset();
    bzero(sRainRings, sizeof(sRainRings));
    sSplatCount = 0;
    sNextSplat = 0;
    for (i = 0; i < MAX_DROPS; i++) {
        sDrops[i].life = 0;
    }
}

// ---- The same in every game ----

// Each game lets the drops of a splash fly and land by itself. With the same start for its randomness, they all do the same.
static u32 sSavedSeed;
static s32 sSeedDepth;

static void StartSame(u32 seed) {
    if (sSeedDepth++ == 0) {
        sSavedSeed = Rand_Next();
        Rand_Seed(seed);
    }
}

static void EndSame(void) {
    if (--sSeedDepth == 0) {
        Rand_Seed(sSavedSeed);
    }
}

// After Link_Splat. Positions travel in whole numbers.
static void StartSplash(Vec3f* pos, Vec3f* at) {
    *at = *pos;
    if (Link_IsOn()) {
        at->x = (s16)pos->x;
        at->y = (s16)pos->y;
        at->z = (s16)pos->z;
    }
    StartSame(Link_GetSplatSeed());
}

// The stain points along z, and starts one size behind its position.
static Splat* PlaceSplat(PlayState* play, Vec3f* pos, Vec3f* n, Vec3f* along, f32 targetSize, f32 stretch, s32 kind) {
    Splat* splat;
    Vec3f z = *along;
    f32 fitted = targetSize;
    f32 wanted = stretch;
    f32 dot = (z.x * n->x) + (z.y * n->y) + (z.z * n->z);
    f32 length;

    z.x -= n->x * dot;
    z.y -= n->y * dot;
    z.z -= n->z * dot;
    length = sqrtf(SQ(z.x) + SQ(z.y) + SQ(z.z));
    if (length < 0.01f) {
        return NULL;
    }
    z.x /= length;
    z.y /= length;
    z.z /= length;
    if (!Surface_FitStain(play, pos, n, &z, &fitted, &stretch)) {
        return NULL; // It would hang in the air.
    }
    if ((wanted > 4.0f) && ((stretch < wanted) || (fitted < targetSize))) {
        return NULL; // Something that runs down needs all of its length.
    }

    if (sSplatCount < sLevel->splats) {
        splat = &sSplats[sSplatCount++];
    } else {
        splat = &sSplats[sNextSplat];
        DrySplat(splat);
        sNextSplat = (sNextSplat + 1) % sLevel->splats;
    }

    splat->mtx.xx = (n->y * z.z) - (n->z * z.y);
    splat->mtx.yx = (n->z * z.x) - (n->x * z.z);
    splat->mtx.zx = (n->x * z.y) - (n->y * z.x);
    splat->mtx.wx = 0.0f;
    splat->mtx.xy = n->x;
    splat->mtx.yy = n->y;
    splat->mtx.zy = n->z;
    splat->mtx.wy = 0.0f;
    splat->mtx.xz = z.x;
    splat->mtx.yz = z.y;
    splat->mtx.zz = z.z;
    splat->mtx.wz = 0.0f;
    splat->mtx.xw = pos->x + (n->x * 0.4f);
    splat->mtx.yw = pos->y + (n->y * 0.4f);
    splat->mtx.zw = pos->z + (n->z * 0.4f);
    splat->mtx.ww = 1.0f;
    splat->targetSize = fitted;
    splat->size = fitted;
    splat->stretch = MIN(stretch, 1.0f);
    splat->targetStretch = stretch;
    splat->flow = 0.0f;
    splat->puddle = 0.0f;
    splat->kind = kind;
    splat->known = Link_GetKnown();
    splat->shade = 95 + (s32)(Rand_ZeroOne() * 45.0f);
    return splat;
}

// A drop that runs down from here with a trail behind it. On the floor, when it gets there, it makes a small puddle.
static void AddRun(PlayState* play, Vec3f* pos, Vec3f* n, Vec3f* down, f32 width, f32 length, s32 kind) {
    CollisionPoly* poly;
    Splat* splat;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    f32 slope = 1.0f;
    f32 puddle = 0.0f;
    s32 isDrawn;
    s32 bgId;

    if (fabsf(n->y) < 0.6f) {
        slope = sqrtf(MAX(1.0f - SQ(n->y), 0.1f));
        from.x = pos->x + (n->x * 3.0f);
        from.y = pos->y + (n->y * 3.0f);
        from.z = pos->z + (n->z * 3.0f);
        to = from;
        to.y -= length + 4.0f;
        if (Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn)) {
            length = ((from.y - hit.y) / slope) - 1.0f;
            puddle = width * 3.0f;
        }
    }
    if (length < (width * 8.0f)) {
        return;
    }
    splat = PlaceSplat(play, pos, n, down, width, length / (width * 1.9f), kind);
    if (splat == NULL) {
        return;
    }
    splat->shape = BLOT_RUN;
    splat->flow = 0.35f + (Rand_ZeroOne() * 0.9f);
    splat->stretch = 0.5f;
    splat->puddle = puddle;
    if (kind == KIND_PALE) {
        splat->flow *= 1.8f; // Mostly water
    }
}

static const Vec3f sDown = { 0.0f, -1.0f, 0.0f };

static s32 PickShape(StainShape kind, f32 size) {
    s32 picture = BloodTextures_Pick(kind, size);

    return (picture < BLOT_COUNT) ? picture : (picture + TRACK_PICTURES);
}

static void AddSplat(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 size, f32 targetSize, Vec3f* velocity) {
    Splat* splat;
    Vec3f n;
    Vec3f z;
    f32 stretch;
    f32 wanted = targetSize;
    s32 isStreak = false;
    s32 isMirrored = Rand_ZeroOne() < 0.5f;
    s32 isWall;

    BloodTextures_Make();
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    isWall = fabsf(n.y) < 0.6f;

    // On walls the stain points down, so it can run. On floors it can point anywhere, but it follows a slope.
    if (isWall) {
        z = sDown;
        stretch = 1.2f + (Rand_ZeroOne() * 1.8f);
    } else if ((n.y > 0.0f) && (n.y < 0.985f) && (targetSize > 9.0f)) {
        z.x = n.x;
        z.y = 0.0f;
        z.z = n.z;
        stretch = CLAMP(1.2f + ((1.0f - n.y) * 7.0f), 1.0f, 2.4f);
    } else {
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);

        z.x = Math_SinS(angle);
        z.y = 0.0f;
        z.z = Math_CosS(angle);
        stretch = 0.8f + (Rand_ZeroOne() * 0.5f);
        // Most splashes point away from where it came from.
        if ((velocity != NULL) && ((SQ(velocity->x) + SQ(velocity->z)) > SQ(1.5f))) {
            angle = Math_Atan2S(velocity->x, velocity->z) + (s16)Rand_CenteredFloat(8000.0f);
            z.x = Math_SinS(angle);
            z.z = Math_CosS(angle);
        }
    }
    // At a flat angle it is drawn out along its path.
    if ((velocity != NULL) && (targetSize < (isWall ? 9.0f : 13.0f))) {
        f32 into = (velocity->x * n.x) + (velocity->y * n.y) + (velocity->z * n.z);
        f32 speed = sqrtf(SQ(velocity->x) + SQ(velocity->y) + SQ(velocity->z));
        f32 ratio = sqrtf(MAX(SQ(speed) - SQ(into), 0.0f)) / MAX(fabsf(into), 0.5f);

        if ((ratio > 0.75f) && (speed > 5.0f)) {
            isStreak = true;
            z = *velocity;
            stretch = CLAMP(0.75f + (ratio * 0.5f), 1.0f, 1.7f);
        }
    }
    splat = PlaceSplat(play, pos, &n, &z, targetSize, stretch, KIND_BLOOD);
    if (splat == NULL) {
        return;
    }
    targetSize = splat->targetSize;
    splat->size = size * (targetSize / wanted);
    if (isStreak) {
        splat->shape = PickShape(STAIN_STREAK, targetSize);
        splat->stretch = splat->targetStretch; // At once
        splat->size = targetSize * 0.8f;
    } else {
        StainShape kind = STAIN_SPLASH;

        if (isWall) {
            kind = ((targetSize < 5.0f) && (Rand_ZeroOne() < 0.6f)) ? STAIN_SPOT : STAIN_WALL; // Too little to run down
        } else if ((n.y > 0.6f) && (targetSize > 11.0f)) {
            kind = STAIN_POOL;
        } else if (targetSize < 4.5f) {
            kind = STAIN_SPOT;
        }
        splat->shape = PickShape(kind, targetSize);
    }
    if (!isWall && (n.y > 0.6f) && (targetSize > 11.0f)) {
        Pool* pool = &sPools[sNextPool];

        sNextPool = (sNextPool + 1) % MAX_POOLS;
        pool->mtx = splat->mtx;
        pool->size = targetSize;
        pool->shown = splat->size;
        pool->stretch = splat->targetStretch;
        pool->time = Respawn_GetTime();
        pool->scene = play->sceneId;
        pool->isCovered = -1;
        pool->hasHalo = false;
        pool->streams = 0;
        pool->known = splat->known;
    }
    if (isMirrored) {
        splat->mtx.xx = -splat->mtx.xx;
        splat->mtx.yx = -splat->mtx.yx;
        splat->mtx.zx = -splat->mtx.zx;
    }
    if (isWall && (targetSize > 5.0f)) {
        s32 runs = Splatter_ScaleCount((s32)(Rand_ZeroOne() * (1.0f + (targetSize * 0.16f))));
        s32 i;

        if ((runs == 1) && (Rand_ZeroOne() < 0.45f)) {
            runs = 0;
        }
        for (i = 0; i < runs; i++) {
            f32 side = Rand_CenteredFloat(targetSize * 0.8f);
            Vec3f start;

            start.x = pos->x + (n.z * side);
            start.y = pos->y;
            start.z = pos->z - (n.x * side);
            AddRun(play, &start, &n, (Vec3f*)&sDown, 0.8f + (Rand_ZeroOne() * 1.0f) + (targetSize * 0.03f),
                   14.0f + (Rand_ZeroOne() * Rand_ZeroOne() * targetSize * 9.0f), KIND_BLOOD);
        }
        if (targetSize > 6.5f) {
            WallSpot* spot = &sWallSpots[sNextWallSpot];

            sNextWallSpot = (sNextWallSpot + 1) % MAX_WALL_SPOTS;
            spot->pos = *pos;
            spot->n = n;
            spot->size = targetSize;
            spot->scene = play->sceneId;
            spot->isCovered = -1;
            spot->streams = 0;
        }
    }
}

void Splatter_Stain(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 size, Vec3f* velocity) {
    AddSplat(play, pos, poly, size * 0.7f, size, velocity);
}

// Behind something that slides down a wall
void Splatter_Smear(PlayState* play, Vec3f* pos, Vec3f* n, f32 width, f32 length) {
    Splat* splat = PlaceSplat(play, pos, n, (Vec3f*)&sDown, width, MAX(length / (width * 1.9f), 1.0f), KIND_BLOOD);

    if (splat != NULL) {
        splat->shape = BLOT_RUN;
        splat->flow = 0.2f;
    }
}

static Drop* AddDrop(Vec3f* pos, Vec3f* velocity, f32 size) {
    Drop* drop = &sDrops[sNextDrop];

    sNextDrop = (sNextDrop + 1) % sLevel->drops;
    drop->pos = *pos;
    drop->checkedPos = *pos;
    drop->velocity = *velocity;
    drop->size = size;
    drop->seed = Rand_Next();
    drop->life = DROP_LIFE;
    drop->isFine = false;
    drop->link = -1;
    drop->generation++;
    return drop;
}

static void AddFineDrop(Vec3f* pos, Vec3f* velocity, s32 life) {
    Drop* drop = AddDrop(pos, velocity, 1.0f);

    drop->isFine = true;
    drop->life = life;
}

void Splatter_Drip(Vec3f* pos, Vec3f* velocity, f32 size) {
    if (Blood_IsEnabled()) {
        AddDrop(pos, velocity, size);
    }
}

// Fine drops that are gone before they land
void Splatter_Fine(Vec3f* pos, s32 count, f32 speed, f32 up) {
    Vec3f at;
    s32 i;

    if (!Blood_IsEnabled() || Link_Splat(SPLAT_FINE, pos, NULL, 0, count, speed, up, 0.0f)) {
        return;
    }
    StartSplash(pos, &at);
    count = Splatter_ScaleCount(count);
    for (i = 0; i < count; i++) {
        Vec3f velocity;

        velocity.x = Rand_CenteredFloat(speed * 2.0f);
        velocity.y = up * (0.2f + Rand_ZeroOne());
        velocity.z = Rand_CenteredFloat(speed * 2.0f);
        AddFineDrop(&at, &velocity, 9 + (s32)(Rand_ZeroOne() * 9.0f));
    }
    EndSame();
}

// Blood holds together: some drops follow each other closely, and the string between them breaks when it gets too long.
static void AddString(Vec3f* pos, Vec3f* velocity, f32 size, s32 count) {
    s32 previous = -1;
    s32 i;

    for (i = 0; i < count; i++) {
        f32 slower = 1.0f - (i * (0.07f + (Rand_ZeroOne() * 0.04f)));
        s32 index = sNextDrop;
        Vec3f own;
        Drop* drop;

        own.x = (velocity->x * slower) + Rand_CenteredFloat(0.5f);
        own.y = (velocity->y * slower) + Rand_CenteredFloat(0.5f);
        own.z = (velocity->z * slower) + Rand_CenteredFloat(0.5f);
        drop = AddDrop(pos, &own, size * (0.55f + (Rand_ZeroOne() * 0.75f)));
        drop->link = previous;
        previous = index;
    }
}

static void SprayAround(Vec3f* pos, s16 yaw, s16 width, s32 count, f32 speed, f32 minSpeed, f32 up, f32 minUp, f32 size) {
    Vec3f at;
    s32 left;

    if (!Blood_IsEnabled()) {
        return;
    }
    StartSplash(pos, &at);
    left = Splatter_ScaleCount(count);
    while (left > 0) {
        s16 angle = yaw + (s16)Rand_CenteredFloat((u16)width);
        f32 xz = speed * (minSpeed + (Rand_ZeroOne() * (1.0f - minSpeed)));
        s32 string = MIN(left, 1 + (s32)(Rand_ZeroOne() * 4.0f));
        Vec3f velocity;

        velocity.x = Math_SinS(angle) * xz;
        velocity.y = up * (minUp + (Rand_ZeroOne() * (1.0f - minUp)));
        velocity.z = Math_CosS(angle) * xz;
        AddString(&at, &velocity, size, string);
        left -= string;
    }
    Link_SetQuiet(1);
    Splatter_Fine(&at, count / 3, speed * 0.6f, up * 0.8f);
    Link_SetQuiet(-1);
    EndSame();
}

// In all directions
void Splatter_Spray(Vec3f* pos, s32 count, f32 speed, f32 up, f32 size) {
    if (Link_Splat(SPLAT_SPRAY, pos, NULL, 0, count, speed, up, size)) {
        return;
    }
    SprayAround(pos, 0, -1, count, speed, 0.25f, up, -0.3f, size);
}

// In one direction, like from a severed artery
void Splatter_Jet(Vec3f* pos, s16 yaw, s32 count, f32 speed, f32 up, f32 size) {
    if (Link_Splat(SPLAT_JET, pos, NULL, yaw, count, speed, up, size)) {
        return;
    }
    SprayAround(pos, yaw, 0x1C00, count, speed, 0.4f, up * 1.2f, 0.33f, size);
}

static void ThrowChunks(Vec3f* pos, s32 count, f32 speed, s32 isWood) {
    Vec3f at;

    if (!Blood_IsEnabled() || Link_Splat(isWood ? SPLAT_WOOD : SPLAT_CHUNKS, pos, NULL, 0, count, speed, 0.0f, 0.0f)) {
        return;
    }
    StartSplash(pos, &at);
    Gore_Throw(&at, Splatter_ScaleCount(count), speed, isWood);
    if (!isWood && (count >= 8)) {
        s32 i;

        for (i = 0; i < 5; i++) {
            Gore_Mist(&at, 13.0f + (Rand_ZeroOne() * 9.0f), 5.0f, NULL);
        }
    }
    EndSame();
}

void Splatter_Chunks(Vec3f* pos, s32 count, f32 speed) {
    ThrowChunks(pos, count, speed, false);
}

void Splatter_WoodChunks(Vec3f* pos, s32 count, f32 speed) {
    ThrowChunks(pos, count, speed, true);
}

void Splatter_ChunksOf(Actor* actor, Vec3f* pos, s32 count, f32 speed) {
    ThrowChunks(pos, count, speed, Flesh_GetType(actor) == FLESH_WOOD);
}

// A bullet comes out at the back. When there is a wall close behind them, most of it ends up on that, with some flesh.
void Splatter_Exit(PlayState* play, Vec3f* pos, Vec3f* dir, f32 power, s32 isWood) {
    f32 reach = 120.0f + (power * 90.0f);
    s32 rays = Splatter_ScaleCount(4 + (s32)(power * 14.0f));
    s32 flesh = 0;
    Vec3f at;
    s32 i;

    if (!Blood_IsEnabled() || Link_Splat(SPLAT_EXIT, pos, dir, 0, isWood, 0.0f, 0.0f, power)) {
        return;
    }
    StartSplash(pos, &at);
    for (i = 0; i < rays; i++) {
        CollisionPoly* poly;
        Vec3f from = at;
        Vec3f to;
        Vec3f hit;
        Vec3f velocity;
        Vec3f n;
        f32 wide = 0.10f + (Rand_ZeroOne() * 0.55f);
        f32 near;
        f32 size;
        s32 isDrawn;
        s32 bgId;

        velocity.x = dir->x + Rand_CenteredFloat(wide);
        velocity.y = dir->y + Rand_CenteredFloat(wide);
        velocity.z = dir->z + Rand_CenteredFloat(wide);
        to.x = from.x + (velocity.x * reach);
        to.y = from.y + (velocity.y * reach);
        to.z = from.z + (velocity.z * reach);
        velocity.x *= 15.0f;
        velocity.y *= 15.0f;
        velocity.z *= 15.0f;
        if (!Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, true, &isDrawn) || !isDrawn || (bgId != BGCHECK_SCENE)) {
            if ((i % 3) == 0) {
                AddString(&at, &velocity, 5.0f + (power * 3.0f), 3);
            }
            continue;
        }
        near = 1.0f - (Math_Vec3f_DistXYZ(&from, &hit) / reach);
        size = (2.6f + (Rand_ZeroOne() * Rand_ZeroOne() * 7.0f) + (power * 2.2f)) * (0.6f + (near * 0.6f));
        if (i < 2) {
            size = 6.0f + (Rand_ZeroOne() * 2.0f) + (power * 5.0f); // Right behind them
        }
        CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
        AddSplat(play, &hit, poly, size * 0.75f, size, (i < 2) ? NULL : &velocity);
        if ((near > 0.25f) && !isWood && (flesh < (1 + (s32)(power * 7.0f))) && (Rand_ZeroOne() < (power * 0.9f))) {
            Gore_Stick(play, &hit, &n, (power > 0.8f) ? 2 : 1, 7.0f + (power * 5.0f));
            flesh += 2;
        }
        if ((i % 4) == 0) {
            hit.x += n.x * 5.0f;
            hit.y += n.y * 5.0f;
            hit.z += n.z * 5.0f;
            Gore_Mist(&hit, 6.0f + (power * 7.0f), 1.5f, &n);
        }
    }
    Gore_Mist(&at, 6.0f + (power * 8.0f), 3.0f + (power * 2.0f), dir);
    EndSame();
}

// A puddle that slowly spreads on the floor below
void Splatter_Pool(PlayState* play, Vec3f* pos, f32 size) {
    CollisionPoly* poly;
    Vec3f above = *pos;
    Vec3f below = *pos;
    Vec3f hit;
    s32 isDrawn;
    s32 bgId;

    if (!Blood_IsEnabled() || Link_Splat(SPLAT_POOL, pos, NULL, 0, 0, 0.0f, 0.0f, size)) {
        return;
    }
    above.y += 20.0f;
    below.y -= 60.0f;
    if (Water_Bleed(play, pos, size * 0.006f, false)) {
        return; // It mixes with the water instead.
    }
    if (sWetness > 0.0f) {
        size *= 1.0f + (sWetness * 0.3f); // The rain spreads it.
    }
    if (Surface_LineTest(play, &above, &below, &hit, &poly, &bgId, false, &isDrawn) && isDrawn && (bgId == BGCHECK_SCENE)) {
        StartSame(Link_GetSplatSeed());
        AddSplat(play, &hit, poly, size * 0.2f, size, NULL);
        EndSame();
    }
}

s32 Splatter_IsOnBlood(PlayState* play, Vec3f* pos) {
    s32 i;

    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];
        f32 dx = pool->mtx.xw - pos->x;
        f32 dz = pool->mtx.zw - pos->z;
        f32 radius = pool->size * 0.8f;

        if ((radius > 0.0f) && (fabsf(dx) < radius) && (fabsf(dz) < radius) && ((SQ(dx) + SQ(dz)) < SQ(radius)) &&
            (pool->scene == play->sceneId) && (fabsf(pool->mtx.yw - pos->y) < 14.0f)) {
            return true;
        }
    }
    return false;
}

// Already dry. The position is the middle of it.
void Splatter_AddPrint(PlayState* play, Vec3f* pos, s16 yaw, f32 halfWidth, f32 halfLength, s32 picture, s32 isMirrored) {
    CollisionPoly* poly;
    Splat splat;
    Vec3f from = *pos;
    Vec3f to = *pos;
    Vec3f start;
    Vec3f n;
    Vec3f z;
    f32 size = halfWidth / BLOT_EXTENT;
    f32 stretch = halfLength / halfWidth;
    f32 fitted = size;
    f32 fittedStretch = stretch;
    f32 dot;
    f32 flip = isMirrored ? -1.0f : 1.0f;
    s32 isDrawn;
    s32 bgId;

    from.y += 16.0f;
    to.y -= 16.0f;
    if (!Surface_LineTest(play, &from, &to, &start, &poly, &bgId, false, &isDrawn) || !isDrawn || (bgId != BGCHECK_SCENE)) {
        return;
    }
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    if (n.y < 0.6f) {
        return;
    }
    z.x = Math_SinS(yaw);
    z.z = Math_CosS(yaw);
    z.y = -((z.x * n.x) + (z.z * n.z)) / n.y;
    dot = 1.0f / sqrtf(SQ(z.x) + SQ(z.y) + SQ(z.z));
    z.x *= dot;
    z.y *= dot;
    z.z *= dot;
    // Stains are stretched from one end.
    dot = size * (stretch - 1.0f);
    start.x -= z.x * dot;
    start.y -= z.y * dot;
    start.z -= z.z * dot;
    if (!Surface_FitStain(play, &start, &n, &z, &fitted, &fittedStretch) || (fitted < (size * 0.99f)) ||
        (fittedStretch < (stretch * 0.99f))) {
        return; // Partly over an edge
    }
    splat.mtx.xx = ((n.y * z.z) - (n.z * z.y)) * flip;
    splat.mtx.yx = ((n.z * z.x) - (n.x * z.z)) * flip;
    splat.mtx.zx = ((n.x * z.y) - (n.y * z.x)) * flip;
    splat.mtx.xy = n.x;
    splat.mtx.yy = n.y;
    splat.mtx.zy = n.z;
    splat.mtx.xz = z.x;
    splat.mtx.yz = z.y;
    splat.mtx.zz = z.z;
    splat.mtx.xw = start.x + (n.x * 0.4f);
    splat.mtx.yw = start.y + (n.y * 0.4f);
    splat.mtx.zw = start.z + (n.z * 0.4f);
    splat.targetSize = size;
    splat.targetStretch = stretch;
    splat.shape = BLOT_COUNT + picture;
    splat.shade = FULL_SHADE;
    splat.kind = KIND_PRINT;
    splat.known = Link_GetKnown();
    DrySplat(&splat);
    sHasPrinted = true;
}

// Nothing above it to keep the rain out
static s32 IsRoofed(PlayState* play, f32 x, f32 y, f32 z) {
    CollisionPoly* poly;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    s32 isDrawn;
    s32 bgId;

    from.x = to.x = x;
    from.y = y + 6.0f;
    from.z = to.z = z;
    to.y = from.y + 900.0f;
    return Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn);
}

static s32 IsNear(Player* player, f32 x, f32 z) {
    return (fabsf(x - player->actor.world.pos.x) < 800.0f) && (fabsf(z - player->actor.world.pos.z) < 800.0f);
}

// The rain takes blood along: down the walls, and out of the pools over the floor around them. It gets thin and light there,
// but it doesn't go away.
static void WashDown(PlayState* play, Player* player) {
    Pool* pool = &sPools[CLAMP((s32)(Rand_ZeroOne() * MAX_POOLS), 0, MAX_POOLS - 1)];
    WallSpot* spot = &sWallSpots[CLAMP((s32)(Rand_ZeroOne() * MAX_WALL_SPOTS), 0, MAX_WALL_SPOTS - 1)];

    if ((pool->size > 0.0f) && (pool->scene == play->sceneId) && (pool->streams < 4) && IsNear(player, pool->mtx.xw, pool->mtx.zw)) {
        Vec3f n;
        Vec3f z;
        Vec3f pos;

        if (pool->isCovered < 0) {
            pool->isCovered = IsRoofed(play, pool->mtx.xw, pool->mtx.yw, pool->mtx.zw);
        }
        n.x = pool->mtx.xy;
        n.y = pool->mtx.yy;
        n.z = pool->mtx.zy;
        pos.x = pool->mtx.xw;
        pos.y = pool->mtx.yw;
        pos.z = pool->mtx.zw;
        if (pool->isCovered) {
            pool->streams = 4;
        } else if (!pool->hasHalo) {
            Splat* splat;

            pool->hasHalo = true;
            z.x = pool->mtx.xz;
            z.y = pool->mtx.yz;
            z.z = pool->mtx.zz;
            splat = PlaceSplat(play, &pos, &n, &z, pool->size * (1.7f + (Rand_ZeroOne() * 0.5f)), pool->stretch, KIND_PALE);
            if (splat != NULL) {
                splat->shape = (s32)(Rand_ZeroOne() * (BLOT_WALL - 0.01f));
                splat->size = MIN(pool->size, splat->targetSize);
                splat->stretch = splat->targetStretch;
            }
        } else {
            s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
            s32 isSloped = n.y < 0.99f;

            pool->streams++;
            z.x = Math_SinS(angle) * 0.35f;
            z.y = 0.0f;
            z.z = Math_CosS(angle) * 0.35f;
            if (isSloped) {
                f32 flat = sqrtf(SQ(n.x) + SQ(n.z));

                z.x += n.x / flat;
                z.z += n.z / flat;
            }
            pos.x += z.x * pool->size * 0.4f;
            pos.z += z.z * pool->size * 0.4f;
            pos.y -= ((z.x * n.x) + (z.z * n.z)) * pool->size * 0.4f / n.y;
            AddRun(play, &pos, &n, &z, 2.2f + (Rand_ZeroOne() * 2.4f),
                   isSloped ? (70.0f + (Rand_ZeroOne() * 110.0f)) : (30.0f + (Rand_ZeroOne() * 40.0f)), KIND_PALE);
        }
    }
    if ((spot->size > 0.0f) && (spot->scene == play->sceneId) && (spot->streams < 5) && IsNear(player, spot->pos.x, spot->pos.z)) {
        f32 side = Rand_CenteredFloat(spot->size * 1.1f);
        Vec3f pos;

        if (spot->isCovered < 0) {
            spot->isCovered = IsRoofed(play, spot->pos.x + (spot->n.x * 8.0f), spot->pos.y, spot->pos.z + (spot->n.z * 8.0f));
        }
        spot->streams = spot->isCovered ? 5 : (spot->streams + 1);
        if (!spot->isCovered) {
            pos.x = spot->pos.x + (spot->n.z * side);
            pos.y = spot->pos.y;
            pos.z = spot->pos.z - (spot->n.x * side);
            AddRun(play, &pos, &spot->n, (Vec3f*)&sDown, 1.4f + (Rand_ZeroOne() * 1.6f), 40.0f + (Rand_ZeroOne() * 90.0f), KIND_PALE);
        }
    }
}

// Every ten frames
static void WashOut(PlayState* play) {
    s32 checks = 2;
    s32 i;

    for (i = 0; i < MAX_BATCHES; i++) {
        SplatBatch* batch = &sBatches[i];

        if ((batch->count == 0) || (batch->scene != play->sceneId) || (batch->kind == KIND_PALE) || (batch->wash >= 1.0f)) {
            continue;
        }
        if (batch->isCovered < 0) {
            if (checks == 0) {
                continue;
            }
            checks--;
            batch->isCovered = IsRoofed(play, batch->origin.x, batch->origin.y, batch->origin.z);
        }
        if (!batch->isCovered) {
            batch->wash = MIN(batch->wash + (10.0f / WASH_FRAMES), 1.0f);
        }
    }
}

// Quickly at first, and slower when it gets thin
static void Spread(f32* size, f32 target) {
    Math_StepToF(size, target, (target * 0.0035f) + (fabsf(target - *size) * 0.035f));
}

// It stops now and then, until enough has come after it.
static void RunDown(PlayState* play, Splat* splat, s32 index) {
    f32 left = 1.0f - (splat->stretch / splat->targetStretch);
    f32 step = splat->flow * (0.15f + left) / (splat->targetSize * 3.4f);

    if (((play->gameplayFrames + (index * 37) + ((s32)(splat->mtx.xw) & 31)) % 48) < 13) {
        step *= 0.12f;
    }
    Math_StepToF(&splat->stretch, splat->targetStretch, step);
}

static void EndRun(PlayState* play, Splat* splat) {
    f32 length = splat->targetSize * ((splat->targetStretch * 1.9f) - 1.0f);
    Vec3f pos;

    pos.x = splat->mtx.xw + (splat->mtx.xz * length) + (splat->mtx.xy * 1.5f);
    pos.y = splat->mtx.yw + (splat->mtx.yz * length) + 2.0f;
    pos.z = splat->mtx.zw + (splat->mtx.zz * length) + (splat->mtx.zy * 1.5f);
    if (splat->kind == KIND_BLOOD) {
        Link_SetQuiet(1); // The other games have the same drop.
        Splatter_Pool(play, &pos, splat->puddle);
        Link_SetQuiet(-1);
    }
}

// Every drop of rain that falls into a pool makes a ring and throws up a bit of it.
static void UpdateRain(PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 rain = play->envCtx.precipitation[PRECIP_RAIN_CUR];
    s32 i;

    for (i = 0; i < MAX_RAIN_RINGS; i++) {
        DECR(sRainRings[i].life);
    }
    Math_StepToF(&sWetness, (rain > 0) ? 1.0f : 0.0f, (rain > 0) ? 0.01f : 0.0015f);
    if ((rain <= 0) || (player == NULL)) {
        return;
    }
    for (i = 0; i < 14; i++) {
        Pool* pool = &sPools[CLAMP((s32)(Rand_ZeroOne() * MAX_POOLS), 0, MAX_POOLS - 1)];
        RainRing* ring = &sRainRings[sNextRainRing];
        Vec3f velocity;
        f32 out;
        f32 dx;
        f32 dz;
        s16 angle;

        if ((pool->size <= 0.0f) || (pool->scene != play->sceneId) ||
            (fabsf(pool->mtx.xw - player->actor.world.pos.x) > 600.0f) || (fabsf(pool->mtx.zw - player->actor.world.pos.z) > 600.0f)) {
            continue;
        }
        sNextRainRing = (sNextRainRing + 1) % MAX_RAIN_RINGS;
        angle = (s16)(Rand_ZeroOne() * 65535.0f);
        out = sqrtf(Rand_ZeroOne()) * pool->size * 0.6f;
        dx = Math_SinS(angle) * out;
        dz = Math_CosS(angle) * out;
        ring->mtx = &pool->mtx;
        ring->pos.x = pool->mtx.xw + (pool->mtx.xx * dx) + (pool->mtx.xz * dz);
        ring->pos.y = pool->mtx.yw + (pool->mtx.yx * dx) + (pool->mtx.yz * dz);
        ring->pos.z = pool->mtx.zw + (pool->mtx.zx * dx) + (pool->mtx.zz * dz);
        ring->size = 3.5f + (Rand_ZeroOne() * 4.0f);
        ring->life = RAIN_RING_FRAMES;
        velocity.x = Rand_CenteredFloat(2.4f);
        velocity.y = 2.5f + (Rand_ZeroOne() * 2.5f);
        velocity.z = Rand_CenteredFloat(2.4f);
        AddFineDrop(&ring->pos, &velocity, 9);
    }
    if ((play->gameplayFrames % 3) == 0) {
        WashDown(play, player);
    }
    if ((play->gameplayFrames % 10) == 0) {
        WashOut(play);
    }
}

void Splatter_Update(PlayState* play) {
    s32 hasDried = false;
    s32 i;

    BloodTextures_Update();
    sScene = play->sceneId;
    sLevel = &sLevels[CLAMP(GET_SETTING(u32, "blood_amount"), 0, 2)];
    while (sSplatCount > sLevel->splats) {
        DrySplat(&sSplats[--sSplatCount]);
        hasDried = true;
    }
    sNextSplat %= sLevel->splats;
    sNextDrop %= sLevel->drops;

    CheckHoles(play);
    for (i = 0; i < sSplatCount; i++) {
        Splat* splat = &sSplats[i];

        Spread(&splat->size, splat->targetSize);
        if (splat->flow > 0.0f) {
            RunDown(play, splat, i);
        } else {
            Math_StepToF(&splat->stretch, splat->targetStretch, 0.03f);
        }
        if ((splat->size == splat->targetSize) && (splat->stretch == splat->targetStretch)) {
            Splat done = *splat;

            DrySplat(splat);
            *splat = sSplats[--sSplatCount];
            i--; // Another one has taken its place
            hasDried = true;
            if (done.puddle > 0.0f) {
                EndRun(play, &done);
            }
        }
    }
    if (Respawn_KeepsBodies()) {
        // The setting may just have changed.
        for (i = 0; hasDried && (i < MAX_BATCHES); i++) {
            sBatches[i].isTemporary = false;
        }
    } else if (hasDried) {
        LimitTemporary(MAX(sLevel->splats - sSplatCount, 0), KIND_BLOOD);
        LimitTemporary(MIN(sLevel->splats, MAX_PALE), KIND_PALE);
    }
    for (i = 0; i < MAX_POOLS; i++) {
        if (sPools[i].shown < sPools[i].size) {
            Spread(&sPools[i].shown, sPools[i].size);
        }
    }
    if (sHasPrinted) {
        sHasPrinted = false;
        LimitTemporary(MIN(sLevel->splats * 2, MAX_PRINTS), KIND_PRINT);
    }

    UpdateRain(play);
    Gore_Update(play, sLevel->flesh);
    for (i = 0; i < MAX_DROPS; i++) {
        Drop* drop = &sDrops[i];
        CollisionPoly* poly;
        Vec3f next;
        Vec3f hit;
        s32 isDrawn;
        s32 bgId;

        if (drop->life == 0) {
            continue;
        }
        drop->life--;
        drop->velocity.y -= 1.1f;
        next.x = drop->pos.x + drop->velocity.x;
        next.y = drop->pos.y + drop->velocity.y;
        next.z = drop->pos.z + drop->velocity.z;

        // Looking for walls is slow, so every drop only does it every other frame, for both frames at once.
        if (drop->isFine || (((drop->seed + drop->life) & 1) && (drop->life > 0))) {
            drop->pos = next;
            continue;
        }
        if (!Surface_LineTest(play, &drop->checkedPos, &next, &hit, &poly, &bgId, false, &isDrawn)) {
            drop->pos = drop->checkedPos = next;
            continue;
        }
        drop->life = 0;
        if (Water_Bleed(play, &hit, drop->size * 0.004f, false)) {
            continue;
        }
        // Stains can't follow moving things like doors and lifts.
        if ((bgId == BGCHECK_SCENE) && isDrawn) {
            StartSame(drop->seed);
            AddSplat(play, &hit, poly, drop->size * 0.7f, drop->size, &drop->velocity);
            EndSame();
        }
        // Large ones splash up again.
        if ((drop->size > 7.0f) && (drop->velocity.y < -7.0f)) {
            s32 k;

            for (k = 0; k < 2; k++) {
                Vec3f velocity;

                velocity.x = (drop->velocity.x * 0.3f) + Rand_CenteredFloat(3.0f);
                velocity.y = 2.0f + (Rand_ZeroOne() * 2.5f);
                velocity.z = (drop->velocity.z * 0.3f) + Rand_CenteredFloat(3.0f);
                AddFineDrop(&hit, &velocity, 6);
            }
        }
    }
}

// Blood isn't lit by the game's lights, so darken it at night and in caves.
static f32 GetBrightness(PlayState* play) {
    CurrentEnvLightSettings* light = &play->envCtx.lightSettings;
    f32 sum = light->ambientColor[0] + light->ambientColor[1] + light->ambientColor[2];

    sum += (light->light1Color[0] + light->light1Color[1] + light->light1Color[2]) * 0.6f;
    sum /= 3.0f * 255.0f;
    return CLAMP(sum, 0.35f, 1.0f);
}

// Along a line, with its flat side to the camera
static void DrawDrop(PlayState* play, const Vec3f* pos, const Vec3f* along, f32 width, f32 length, u32 id) {
    Vec3f* eye = &play->view.eye;
    MtxF mf;
    f32 zx = along->x;
    f32 zy = along->y;
    f32 zz = along->z;
    f32 ex = eye->x - pos->x;
    f32 ey = eye->y - pos->y;
    f32 ez = eye->z - pos->z;
    f32 xx;
    f32 xy;
    f32 xz;
    f32 scale = sqrtf(SQ(zx) + SQ(zy) + SQ(zz));

    if (scale < 0.01f) {
        zy = -1.0f;
        zx = zz = 0.0f;
        scale = 1.0f;
    }
    zx /= scale;
    zy /= scale;
    zz /= scale;
    xx = (ey * zz) - (ez * zy);
    xy = (ez * zx) - (ex * zz);
    xz = (ex * zy) - (ey * zx);
    scale = sqrtf(SQ(xx) + SQ(xy) + SQ(xz));
    if (scale < 0.01f) {
        return; // Straight at the camera
    }
    scale = width * 0.01f / scale;
    mf.xx = xx * scale;
    mf.yx = xy * scale;
    mf.zx = xz * scale;
    mf.wx = 0.0f;
    scale = sqrtf(SQ(ex) + SQ(ey) + SQ(ez)) * 100.0f;
    mf.xy = ex / scale;
    mf.yy = ey / scale;
    mf.zy = ez / scale;
    mf.wy = 0.0f;
    mf.xz = zx * length * 0.01f;
    mf.yz = zy * length * 0.01f;
    mf.zz = zz * length * 0.01f;
    mf.wz = 0.0f;
    mf.xw = pos->x;
    mf.yw = pos->y;
    mf.zw = pos->z;
    mf.ww = 1.0f;
    Matrix_Put(&mf);

    OPEN_DISPS(play->state.gfxCtx);
    gEXMatrixGroupSimple(POLY_OPA_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, sDropDL);
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawDrops(PlayState* play, f32 brightness) {
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
    gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_NONE);
    gDPSetTexturePersp(POLY_OPA_DISP++, G_TP_PERSP);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_FOG_SHADE_A, G_RM_ZB_XLU_SURF2);
    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0,
                      0, 0, COMBINED);
    gSPDisplayList(POLY_OPA_DISP++, BloodTextures_GetDrop());
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, (u8)(204.0f * brightness), (u8)(22.0f * brightness), (u8)(20.0f * brightness), 250);
    gDPSetEnvColor(POLY_OPA_DISP++, (u8)(36.0f * brightness), 0, 0, 255);
    CLOSE_DISPS(play->state.gfxCtx);

    for (i = 0; i < MAX_DROPS; i++) {
        Drop* drop = &sDrops[i];
        u32 id = DROP_ID + (i * 4) + ((drop->generation & 1) * 2);
        f32 speed;
        f32 width;

        if ((drop->life == 0) || !Camera_CanSee(play, &drop->pos, 20.0f, drop->isFine ? 700.0f : sLevel->distance)) {
            continue;
        }
        speed = sqrtf(SQ(drop->velocity.x) + SQ(drop->velocity.y) + SQ(drop->velocity.z));
        width = drop->isFine ? 0.42f : CLAMP(drop->size * 0.15f, 0.6f, 1.9f);
        DrawDrop(play, &drop->pos, &drop->velocity, width, width + (speed * (drop->isFine ? 0.16f : 0.24f)), id);

        if ((drop->link >= 0) && (sDrops[drop->link].life > 0)) {
            Drop* other = &sDrops[drop->link];
            Vec3f middle;
            Vec3f along;
            f32 dist;

            along.x = other->pos.x - drop->pos.x;
            along.y = other->pos.y - drop->pos.y;
            along.z = other->pos.z - drop->pos.z;
            dist = sqrtf(SQ(along.x) + SQ(along.y) + SQ(along.z));
            if (dist > 34.0f) {
                drop->link = -1; // Torn
                continue;
            }
            middle.x = drop->pos.x + (along.x * 0.5f);
            middle.y = drop->pos.y + (along.y * 0.5f);
            middle.z = drop->pos.z + (along.z * 0.5f);
            // Thinner while it is pulled
            DrawDrop(play, &middle, &along, width * (0.95f - (dist * 0.021f)), (dist * 0.62f) + 1.0f, id + 1);
        } else {
            drop->link = -1;
        }
    }
}

// Light on the pools. It stays in its place, whatever the camera does.
#define SHINE_POINTS 8
#define SHINE_REPEAT 2048.0f // Texture coordinates

static void DrawShine(PlayState* play, f32 brightness) {
    static const f32 sRadius[] = { 0.0f, 0.34f, 0.60f };
    static const u8 sStrength[] = { 255, 215, 0 };
    CurrentEnvLightSettings* light = &play->envCtx.lightSettings;
    Vec3f* eye = &play->view.eye;
    s32 isSetUp = false;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_POOLS; i++) {
        Pool* pool = &sPools[i];
        MtxF* mf = &pool->mtx;
        Vtx* vtx;
        Vec3f pos;
        f32 baseS = 0.0f;
        f32 baseT = 0.0f;
        f32 shift = pool->shown * (pool->stretch - 1.0f);
        f32 wet;
        f32 dist;
        s32 ring;
        s32 k;
        s32 count = 0;

        pos.x = mf->xw;
        pos.y = mf->yw;
        pos.z = mf->zw;
        if ((pool->size <= 0.0f) || (pool->scene != play->sceneId) || !Camera_CanSee(play, &pos, pool->size * 2.0f, 900.0f)) {
            continue;
        }
        wet = MAX(1.0f - (GetDryness(pool->time) * 1.6f), 0.12f);
        if ((sWetness > 0.0f) && (pool->isCovered != true)) {
            wet = MAX(wet, sWetness);
        }
        dist = Math_Vec3f_DistXYZ(&pos, eye);
        if (!isSetUp) {
            isSetUp = true;
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, 0, TEXEL0, 0, TEXEL0, 0, SHADE, 0, 0, 0, 0, COMBINED, COMBINED, 0,
                              PRIMITIVE, 0);
            gDPSetRenderMode(POLY_OPA_DISP++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
            gSPClearGeometryMode(POLY_OPA_DISP++, G_FOG);
            gSPDisplayList(POLY_OPA_DISP++, BloodTextures_GetShine());
        }
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, (u8)MIN((150.0f + (light->ambientColor[0] * 0.8f)) * brightness, 255.0f),
                        (u8)MIN((104.0f + (light->ambientColor[1] * 0.8f)) * brightness, 255.0f),
                        (u8)MIN((106.0f + (light->ambientColor[2] * 0.85f)) * brightness, 255.0f),
                        (u8)(140.0f * wet * (1.0f - (dist / 900.0f))));
        vtx = GRAPH_ALLOC(play->state.gfxCtx, sizeof(Vtx) * (1 + (SHINE_POINTS * 2)));
        for (ring = 0; ring < 3; ring++) {
            for (k = 0; k < ((ring == 0) ? 1 : SHINE_POINTS); k++) {
                f32 x = Math_SinS(k * (0x10000 / SHINE_POINTS)) * sRadius[ring] * pool->shown;
                f32 z = (Math_CosS(k * (0x10000 / SHINE_POINTS)) * sRadius[ring] * pool->shown * pool->stretch) + shift;
                f32 px = (mf->xx * x) + (mf->xz * z);
                f32 py = (mf->yx * x) + (mf->yz * z);
                f32 pz = (mf->zx * x) + (mf->zz * z);
                f32 s;
                f32 t;

                // The bends keep it from looking the same everywhere.
                s = ((pos.x + px) * 0.011f) + (Math_SinS((s16)(s32)((pos.z + pz) * 420.0f)) * 0.06f);
                t = ((pos.z + pz) * 0.011f) + (Math_CosS((s16)(s32)((pos.x + px) * 420.0f)) * 0.06f);
                if (ring == 0) {
                    baseS = (f32)(s32)s;
                    baseT = (f32)(s32)t;
                }
                vtx[count].v.ob[0] = (s16)(px * BATCH_SCALE);
                vtx[count].v.ob[1] = (s16)(py * BATCH_SCALE);
                vtx[count].v.ob[2] = (s16)(pz * BATCH_SCALE);
                vtx[count].v.flag = 0;
                vtx[count].v.tc[0] = (s16)CLAMP((s - baseS) * SHINE_REPEAT, -30000.0f, 30000.0f);
                vtx[count].v.tc[1] = (s16)CLAMP((t - baseT) * SHINE_REPEAT, -30000.0f, 30000.0f);
                vtx[count].v.cn[0] = vtx[count].v.cn[1] = vtx[count].v.cn[2] = 255;
                vtx[count].v.cn[3] = sStrength[ring];
                count++;
            }
        }
        Matrix_Translate(pos.x + ((eye->x - pos.x) * 0.0065f), pos.y + ((eye->y - pos.y) * 0.0065f),
                         pos.z + ((eye->z - pos.z) * 0.0065f), MTXMODE_NEW);
        Matrix_Scale(1.0f / BATCH_SCALE, 1.0f / BATCH_SCALE, 1.0f / BATCH_SCALE, MTXMODE_APPLY);
        POLY_OPA_DISP = FocusView_Still(POLY_OPA_DISP, SHINE_ID + i);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPVertex(POLY_OPA_DISP++, vtx, count, 0);
        for (k = 0; k < SHINE_POINTS; k++) {
            s32 next = (k + 1) % SHINE_POINTS;

            gSP1Triangle(POLY_OPA_DISP++, 0, 1 + k, 1 + next, 0);
            gSP2Triangles(POLY_OPA_DISP++, 1 + k, 1 + SHINE_POINTS + k, 1 + SHINE_POINTS + next, 0, 1 + k,
                          1 + SHINE_POINTS + next, 1 + next, 0);
        }
    }
    if (isSetUp) {
        gDPPipeSync(POLY_OPA_DISP++);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_FOG);
        gDPSetRenderMode(POLY_OPA_DISP++, G_RM_FOG_SHADE_A, G_RM_ZB_XLU_SURF2);
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0,
                          COMBINED, 0, 0, 0, COMBINED);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawRainRings(PlayState* play, f32 brightness) {
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, BloodTextures_GetRing());
    gDPSetEnvColor(POLY_OPA_DISP++, (u8)(70.0f * brightness), 0, 0, 255);
    for (i = 0; i < MAX_RAIN_RINGS; i++) {
        RainRing* ring = &sRainRings[i];
        f32 age = 1.0f - ((f32)ring->life / RAIN_RING_FRAMES);
        f32 scale = ring->size * (0.25f + (age * 0.75f)) / SHAPE_SIZE;
        f32 dist;

        if ((ring->life == 0) || !Camera_CanSee(play, &ring->pos, 10.0f, 900.0f)) {
            continue;
        }
        dist = Math_Vec3f_DistXYZ(&ring->pos, &play->view.eye);
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, (u8)(255.0f * brightness), (u8)(185.0f * brightness), (u8)(185.0f * brightness),
                        (u8)(230.0f * (1.0f - age)));
        Matrix_Put(ring->mtx);
        Matrix_Translate(((ring->pos.x - ring->mtx->xw) * ring->mtx->xx) + ((ring->pos.y - ring->mtx->yw) * ring->mtx->yx) +
                             ((ring->pos.z - ring->mtx->zw) * ring->mtx->zx),
                         0.25f + (dist * 0.0045f),
                         ((ring->pos.x - ring->mtx->xw) * ring->mtx->xz) + ((ring->pos.y - ring->mtx->yw) * ring->mtx->yz) +
                             ((ring->pos.z - ring->mtx->zw) * ring->mtx->zz),
                         MTXMODE_APPLY);
        Matrix_Scale(scale, 1.0f, scale, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, sRingShapeDL);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawFresh(PlayState* play, f32 brightness, DrawPass pass) {
    s32 isInside = pass == PASS_INSIDE;
    s32 shape = -1;
    s32 drawn = 0;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < sSplatCount; i++) {
        Splat* splat = &sSplats[i];
        f32 fresh;

        if (pass == PASS_PALE) { // The first one
            f32 shift = splat->size * (splat->stretch - 1.0f);
            f32 dx = splat->mtx.xw - play->view.eye.x;
            f32 dy = splat->mtx.yw - play->view.eye.y;
            f32 dz = splat->mtx.zw - play->view.eye.z;
            f32 lift;
            Vec3f pos;

            sSplatMtx[i] = NULL;
            pos.x = splat->mtx.xw;
            pos.y = splat->mtx.yw;
            pos.z = splat->mtx.zw;
            if ((splat->size <= 0.0f) ||
                !Camera_CanSee(play, &pos, splat->size * MAX(splat->stretch, 1.0f) * 3.0f, sLevel->distance)) {
                continue;
            }
            // Further above the floor when it's far away, where depth is less exact
            lift = 0.1f + (sqrtf(SQ(dx) + SQ(dy) + SQ(dz)) * 0.003f);
            Matrix_Put(&splat->mtx);
            Matrix_Translate(0.0f, lift, shift, MTXMODE_APPLY);
            Matrix_Scale(splat->size * 0.01f, 1.0f, splat->size * splat->stretch * 0.01f, MTXMODE_APPLY);
            sSplatMtx[i] = Matrix_Finalize(play->state.gfxCtx);
        }
        if ((sSplatMtx[i] == NULL) || ((splat->kind == KIND_PALE) != (pass == PASS_PALE))) {
            continue;
        }
        // Bright red at first
        if (pass == PASS_PALE) {
            SetPaleColors(play, brightness);
        } else {
            fresh = 1.0f + (0.22f * (1.0f - (splat->size / splat->targetSize)));
            SetColors(play, (isInside ? INSIDE_SHADE : splat->shade) * fresh, brightness, 0.0f, 0.0f);
        }
        if (splat->shape != shape) {
            shape = splat->shape;
            gSPDisplayList(POLY_OPA_DISP++, GetPicture(shape, isInside));
        }
        if ((drawn++ % 16) == 0) {
            POLY_OPA_DISP = FocusView_Still(POLY_OPA_DISP, SPLAT_ID + (drawn / 16));
        }
        gSPMatrix(POLY_OPA_DISP++, sSplatMtx[i], G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPDisplayList(POLY_OPA_DISP++, sShapeDL);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void Splatter_Draw(PlayState* play) {
    f32 brightness = GetBrightness(play);
    s32 keepsBodies = Respawn_KeepsBodies();
    s32 hasDried = false;
    s32 hasDrops = false;
    s32 i;

    if (gSaveContext.gameMode == GAMEMODE_NORMAL) {
        for (i = 0; (i < MAX_BATCHES) && !hasDried; i++) {
            hasDried = IsBatchHere(play, &sBatches[i], keepsBodies);
        }
    }
    for (i = 0; (i < MAX_DROPS) && !hasDrops; i++) {
        hasDrops = sDrops[i].life != 0;
    }
    Matrix_Push();
    Gore_Draw(play, brightness, sLevel->distance);
    Matrix_Pop();
    if ((sSplatCount == 0) && !hasDried && !hasDrops) {
        return;
    }

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();

    if ((sSplatCount > 0) || hasDried) {
        POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
        gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
        gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
        gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_NONE);
        gDPSetTexturePersp(POLY_OPA_DISP++, G_TP_PERSP);
        gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, COMBINED, 0,
                          SHADE, 0, 0, 0, 0, COMBINED);
        // Not as a decal: those have to be level with the floor to be seen, and from close by even the smallest gap is
        // too much. These lie on top of it.
        gDPSetRenderMode(POLY_OPA_DISP++, G_RM_FOG_SHADE_A, G_RM_ZB_XLU_SURF2);
        // They don't move, and shouldn't be mixed up with each other when one comes into view.
        gEXMatrixGroupNoInterpolate(POLY_OPA_DISP++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);

        if (hasDried) {
            PlaceDried(play, keepsBodies);
        }
        for (i = 0; i < PASS_COUNT; i++) {
            SetPass(play, i == PASS_INSIDE);
            DrawFresh(play, brightness, i);
            if (hasDried) {
                DrawDried(play, brightness, i);
            }
        }
        DrawShine(play, brightness);
        if (sWetness > 0.0f) {
            DrawRainRings(play, brightness);
        }
        Destruction_DrawOverBlood(play);
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    }

    if (hasDrops) {
        DrawDrops(play, brightness);
    }

    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}
