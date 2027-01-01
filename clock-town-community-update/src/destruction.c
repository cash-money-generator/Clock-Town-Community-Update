#include "base.h"
#include "link.h"
#include "texture_noise.h"
#include "recompconfig.h"
#include "rt64_extended_gbi.h"
#include "carve.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"
#include "overlays/actors/ovl_Obj_Tree/z_obj_tree.h"
#include "overlays/actors/ovl_En_Wood02/z_en_wood02.h"

// What guns and explosions do to the surroundings: bullet holes, craters, flying debris, and things that break.
// Everything has a fixed maximum. When there's no more room, the oldest one makes place.

#define HOLES_PER_GROUP 32
#define MAX_HOLE_GROUPS 10
#define HOLE_POINTS 6
#define HOLE_MOVING (1 + HOLE_POINTS) // The bottom
#define HOLE_VERTS (HOLE_MOVING + (HOLE_POINTS * 3))
#define HOLE_SCALE 8.0f
#define HOLE_REACH 1800.0f // Of a group
#define MAX_CRATERS 24
#define SPOKES 14
#define RINGS 5
#define CRATER_VERTS (1 + (SPOKES * RINGS))
#define CRATER_SCALE 16.0f
#define CRATER_MTX_ID 0x4C7A0000
#define HOLE_MTX_ID 0x4C7B0000
#define RUBBLE_MTX_ID 0x4C7C0000
#define DEBRIS_MTX_ID 0x4C7D0000
#define MAX_DEBRIS 260
#define MAX_BLASTS 12

// What the Destruction option changes
typedef struct {
    s32 holeGroups;
    s32 craters;
    s32 debris;
    f32 count;
} DestructionLevel;

static DestructionLevel sLevels[] = {
    { 0, 0, 0, 0.0f }, // Off
    { 2, 6, 70, 0.5f },
    { 5, 14, 150, 0.8f },
    { MAX_HOLE_GROUPS, MAX_CRATERS, MAX_DEBRIS, 1.3f },
};
static DestructionLevel* sLevel = &sLevels[2];

typedef enum {
    MATERIAL_STONE,
    MATERIAL_DIRT,
    MATERIAL_WOOD,
    MATERIAL_CLOTH,
    MATERIAL_CLAY,
    MATERIAL_PLANT,
    MATERIAL_SNOW,
    MATERIAL_METAL,
    MATERIAL_THATCH,
    MATERIAL_BANNER,
    MATERIAL_GLASS,
    MATERIAL_PORCELAIN,
} Material;

typedef struct {
    Color_RGB8 light;
    Color_RGB8 dark;
    u8 shape;
    u16 sfx; // When it breaks
} MaterialInfo;

typedef enum {
    DEBRIS_ROCK,
    DEBRIS_PLANK,
    DEBRIS_SHRED,
    DEBRIS_SHARD, // Of bottles and dishes. Only small things break into these.
    DEBRIS_SHAPES,
} DebrisShape;

static MaterialInfo sMaterials[] = {
    { { 168, 160, 146 }, { 104, 98, 90 }, DEBRIS_ROCK, NA_SE_EV_ROCK_BROKEN },
    { { 134, 104, 68 }, { 84, 62, 40 }, DEBRIS_ROCK, NA_SE_EV_ROCK_BROKEN },
    { { 158, 112, 66 }, { 96, 62, 34 }, DEBRIS_PLANK, NA_SE_EV_WOODBOX_BREAK },
    { { 84, 150, 92 }, { 200, 184, 120 }, DEBRIS_SHRED, NA_SE_EV_WOODPLATE_BROKEN },
    { { 190, 104, 62 }, { 140, 70, 44 }, DEBRIS_ROCK, NA_SE_EV_POT_BROKEN },
    { { 70, 132, 52 }, { 214, 150, 60 }, DEBRIS_SHRED, NA_SE_PL_PULL_UP_PLANT },
    { { 236, 240, 248 }, { 170, 180, 200 }, DEBRIS_ROCK, NA_SE_EV_ROCK_BROKEN },
    { { 190, 60, 50 }, { 90, 86, 84 }, DEBRIS_PLANK, NA_SE_EV_BOX_BREAK },
    { { 178, 146, 84 }, { 100, 66, 38 }, DEBRIS_PLANK, NA_SE_EV_WOODBOX_BREAK },
    { { 196, 104, 104 }, { 178, 186, 178 }, DEBRIS_SHRED, NA_SE_EV_WOODPLATE_BROKEN },
    { { 205, 220, 225 }, { 150, 165, 175 }, DEBRIS_ROCK, NA_SE_EV_GLASSBROKEN_IMPACT },
    { { 225, 215, 220 }, { 170, 150, 165 }, DEBRIS_ROCK, NA_SE_EV_POT_BROKEN },
};

// Things that are a part of the town itself

typedef enum {
    PIECE_SOLID, // Bullets stop at it by themselves
    PIECE_LOOSE, // They would go through it, so they are tested against its box
    PIECE_ROPE,  // Mostly air, so only explosions
    PIECE_POST,  // Solid too, and its bottom part stays
    PIECE_TIED,  // Can't be hit, but falls down with the rest
    PIECE_SMALL, // Something on a shelf or on the floor of a house, see small_props.h
    PIECE_TOWER, // Not a part of the area, but actors. How high it is depends on the day.
} PieceType;

typedef struct {
    Vec3s min;
    Vec3s max;
    u8 type;
} Piece;

typedef struct {
    s16 scene;
    u8 material;
    u8 health;
    u8 count;
    s16 first;
} Breakable;

// Goes with the last ones of the list
typedef struct {
    s8 room;
    s16 first;
    u8 count; // Of its parts
    Color_RGB8 color;
} SmallProp;

#define TOWER_PIECE 69
#define TOWER 29

// The strings of flags that are tied to the tower at one end and to a stall at the other
static u8 sTowerRopes[] = { 4, 7, 10 };

static Piece sPieces[] = {
    { { -673, 120, -355 }, { -420, 180, -43 }, PIECE_SOLID },
    { { -504, 0, -274 }, { -464, 40, -134 }, PIECE_SOLID },
    { { -464, 0, -194 }, { -454, 60, -154 }, PIECE_SOLID },
    { { -438, 100, -315 }, { -149, 138, -303 }, PIECE_ROPE },
    { { -436, 109, -87 }, { -358, 154, 92 }, PIECE_ROPE },
    { { -185, 119, -339 }, { 1, 180, -51 }, PIECE_SOLID },
    { { -131, 0, -263 }, { -91, 40, -123 }, PIECE_SOLID },
    { { -221, 113, -75 }, { -145, 150, 90 }, PIECE_ROPE },
    { { -141, 119, 417 }, { 148, 180, 603 }, PIECE_SOLID },
    { { -62, 0, 472 }, { 78, 40, 512 }, PIECE_SOLID },
    { { -222, 113, 228 }, { -117, 155, 457 }, PIECE_ROPE },
    { { -630, 3, 392 }, { -600, 16, 470 }, PIECE_SOLID },
    { { -628, 0, 450 }, { -603, 4, 459 }, PIECE_SOLID },
    { { -628, 0, 403 }, { -603, 4, 413 }, PIECE_SOLID },
    { { 200, 147, 120 }, { 200, 214, 360 }, PIECE_LOOSE },
    { { 404, 103, -615 }, { 434, 116, -537 }, PIECE_SOLID },
    { { 406, 100, -557 }, { 432, 104, -548 }, PIECE_SOLID },
    { { 406, 100, -604 }, { 432, 104, -594 }, PIECE_SOLID },
    { { 1345, 103, -146 }, { 1375, 116, -68 }, PIECE_SOLID },
    { { 1348, 100, -135 }, { 1373, 104, -125 }, PIECE_SOLID },
    { { 1348, 100, -88 }, { 1373, 104, -79 }, PIECE_SOLID },
    { { 954, 100, 294 }, { 1043, 228, 360 }, PIECE_SOLID },
    { { 1134, 100, 114 }, { 1200, 228, 203 }, PIECE_SOLID },
    { { 1383, 232, -371 }, { 1400, 288, -322 }, PIECE_SOLID },
    { { 1383, 236, -224 }, { 1400, 292, -175 }, PIECE_SOLID },
    { { 1063, 261, -1381 }, { 1197, 306, -1381 }, PIECE_LOOSE },
    { { 1067, 327, -1992 }, { 1132, 398, -1972 }, PIECE_LOOSE },
    { { 893, 328, -518 }, { 1000, 407, -402 }, PIECE_SOLID },
    { { 922, 100, -472 }, { 946, 336, -448 }, PIECE_POST },
    { { 750, 288, -865 }, { 914, 384, -501 }, PIECE_TIED },
    { { 720, 280, -420 }, { 914, 383, -119 }, PIECE_TIED },
    { { 980, 260, -500 }, { 1280, 383, -460 }, PIECE_TIED },
    { { 1088, 372, -1778 }, { 1204, 451, -1671 }, PIECE_SOLID },
    { { 1132, 200, -1724 }, { 1160, 380, -1700 }, PIECE_POST },
    { { 800, 389, -1693 }, { 1106, 538, -1623 }, PIECE_TIED },
    { { 1188, 360, -1692 }, { 1380, 429, -1654 }, PIECE_TIED },
    { { 703, 148, -851 }, { 751, 196, -851 }, PIECE_LOOSE },
    { { 120, 240, -2356 }, { 160, 375, -2316 }, PIECE_POST },
    { { 200, 240, -2533 }, { 240, 304, -2493 }, PIECE_POST },
    { { 320, 240, -2533 }, { 360, 346, -2493 }, PIECE_POST },
    { { 155, 240, -2278 }, { 395, 360, -2118 }, PIECE_SOLID },
    { { 280, 240, -2413 }, { 430, 360, -2263 }, PIECE_SOLID },
    { { -1441, 203, -1376 }, { -1410, 216, -1297 }, PIECE_SOLID },
    { { -1439, 200, -1364 }, { -1413, 204, -1355 }, PIECE_SOLID },
    { { -1438, 200, -1318 }, { -1413, 204, -1308 }, PIECE_SOLID },
    { { -1966, 193, -1392 }, { -1906, 338, -1392 }, PIECE_LOOSE },
    { { -1834, 193, -1392 }, { -1774, 338, -1392 }, PIECE_LOOSE },
    { { -1860, 214, -738 }, { -1848, 246, -726 }, PIECE_LOOSE },
    { { -1847, 208, -706 }, { -1835, 240, -693 }, PIECE_LOOSE },
    { { -1838, 204, -689 }, { -1826, 236, -677 }, PIECE_LOOSE },
    { { -1830, 200, -672 }, { -1818, 232, -659 }, PIECE_LOOSE },
    { { -1773, 163, -507 }, { -1760, 195, -495 }, PIECE_LOOSE },
    { { -1758, 159, -498 }, { -1746, 191, -486 }, PIECE_LOOSE },
    { { -1757, 155, -476 }, { -1745, 187, -463 }, PIECE_LOOSE },
    { { -1725, 143, -431 }, { -1713, 175, -418 }, PIECE_LOOSE },
    { { -1724, 146, -446 }, { -1712, 178, -434 }, PIECE_LOOSE },
    { { -1710, 140, -422 }, { -1698, 172, -409 }, PIECE_LOOSE },
    { { -1582, 101, -293 }, { -1569, 133, -280 }, PIECE_LOOSE },
    { { -1574, 98, -280 }, { -1562, 130, -268 }, PIECE_LOOSE },
    { { -1562, 95, -270 }, { -1549, 127, -258 }, PIECE_LOOSE },
    { { -1524, 86, -248 }, { -1512, 118, -236 }, PIECE_LOOSE },
    { { -1508, 82, -245 }, { -1496, 114, -233 }, PIECE_LOOSE },
    { { -1495, 80, -242 }, { -1483, 112, -230 }, PIECE_LOOSE },
    { { -1332, 43, -176 }, { -1320, 75, -163 }, PIECE_LOOSE },
    { { -1318, 39, -175 }, { -1306, 71, -162 }, PIECE_LOOSE },
    { { -1301, 36, -171 }, { -1289, 68, -159 }, PIECE_LOOSE },
    { { -1242, 27, -158 }, { -1230, 59, -146 }, PIECE_LOOSE },
    { { -1220, 24, -157 }, { -1207, 56, -144 }, PIECE_LOOSE },
    { { -1199, 20, -157 }, { -1186, 52, -145 }, PIECE_LOOSE },
    { { -358, 0, 92 }, { -222, 320, 228 }, PIECE_TOWER },
#define SMALL_PIECES
#include "small_props.h"
#undef SMALL_PIECES
};

static Breakable sBreakables[] = {
    { SCENE_CLOCKTOWER, MATERIAL_THATCH, 14, 5, 0 }, // stall1
    { SCENE_CLOCKTOWER, MATERIAL_THATCH, 14, 3, 5 }, // stall2
    { SCENE_CLOCKTOWER, MATERIAL_THATCH, 14, 3, 8 }, // stall3
    { SCENE_CLOCKTOWER, MATERIAL_WOOD, 5, 3, 11 }, // bench1
    { SCENE_CLOCKTOWER, MATERIAL_CLOTH, 2, 1, 14 }, // bunting
    { SCENE_TOWN, MATERIAL_WOOD, 5, 3, 15 }, // bench2
    { SCENE_TOWN, MATERIAL_WOOD, 5, 3, 18 }, // bench3
    { SCENE_TOWN, MATERIAL_WOOD, 6, 1, 21 }, // trellis1
    { SCENE_TOWN, MATERIAL_WOOD, 6, 1, 22 }, // trellis2
    { SCENE_TOWN, MATERIAL_WOOD, 3, 1, 23 }, // target1
    { SCENE_TOWN, MATERIAL_WOOD, 3, 1, 24 }, // target2
    { SCENE_TOWN, MATERIAL_CLOTH, 2, 1, 25 }, // banner1
    { SCENE_TOWN, MATERIAL_CLOTH, 2, 1, 26 }, // banner2
    { SCENE_TOWN, MATERIAL_CLAY, 6, 5, 27 }, // pot
    { SCENE_TOWN, MATERIAL_CLAY, 6, 4, 32 }, // pot2
    { SCENE_TOWN, MATERIAL_WOOD, 3, 1, 36 }, // round
    { SCENE_BACKTOWN, MATERIAL_WOOD, 10, 1, 37 }, // pillar1
    { SCENE_BACKTOWN, MATERIAL_WOOD, 8, 1, 38 }, // pillar2
    { SCENE_BACKTOWN, MATERIAL_WOOD, 9, 1, 39 }, // pillar3
    { SCENE_BACKTOWN, MATERIAL_WOOD, 22, 2, 40 }, // playground
    { SCENE_ICHIBA, MATERIAL_WOOD, 5, 3, 42 }, // bench4
    { SCENE_ICHIBA, MATERIAL_WOOD, 3, 1, 45 }, // sign1
    { SCENE_ICHIBA, MATERIAL_WOOD, 3, 1, 46 }, // sign2
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 4, 47 }, // flowers1
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 3, 51 }, // flowers2
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 3, 54 }, // flowers3
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 6, 57 }, // flowers4
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 3, 63 }, // flowers5
    { SCENE_ICHIBA, MATERIAL_PLANT, 1, 3, 66 }, // flowers6
    { SCENE_CLOCKTOWER, MATERIAL_WOOD, 60, 1, 69 }, // tower
#define SMALL_BREAKABLES
#include "small_props.h"
#undef SMALL_BREAKABLES
};

#define SMALL_INFO
#include "small_props.h"
#undef SMALL_INFO
#define FIRST_SMALL ((s32)ARRAY_COUNT(sBreakables) - SMALL_PROPS)

typedef struct {
    f32 damage;
    u32 time;
    u8 isBroken;
    u8 isRemoved; // From the area as it is loaded now
    u8 known;     // See link.h
} BreakableState;

static BreakableState sStates[ARRAY_COUNT(sBreakables)];

// Actors that the game itself has no way of breaking
typedef struct {
    s16 id;
    u8 material;
    u8 health;
    s16 radius;
    s16 height;
} BreakableActor;

static BreakableActor sBreakableActors[] = {
    { ACTOR_EN_PST, MATERIAL_METAL, 9, 22, 72 },
    { ACTOR_OBJ_TREE, MATERIAL_WOOD, 16, 26, 150 },
    { ACTOR_OBJ_SYOKUDAI, MATERIAL_WOOD, 7, 16, 62 },
    // These only fall over with destructible terrain.
    { ACTOR_EN_WOOD02, MATERIAL_WOOD, 14, 18, 190 },
    { ACTOR_EN_SNOWWD, MATERIAL_WOOD, 14, 18, 190 },
    { ACTOR_OBJ_YASI, MATERIAL_WOOD, 14, 16, 280 },
};

// Which ones are broken. They can be placed again at any time, like when night falls.
#define MAX_GONE 96

typedef struct {
    s16 scene; // -1 if it's empty
    s16 id;
    s16 side;     // The way a tree fell, or -1 for something else
    s16 endAngle; // How far it fell
    u32 time;
    Vec3f pos;
    u8 known;
} GoneActor;

static GoneActor sGone[MAX_GONE];
static s32 sNextGone;

// Trees that fell over
#define MAX_TREES 64

typedef struct {
    Actor* actor; // NULL if it's empty
    ActorFunc update;
    ActorFunc draw;
    Vec3f pos; // Where it stood
    s16 side;  // Every quarter turn from the way it faces, so that it doesn't have to turn first
    s16 angle;
    s16 endAngle;
    s16 speed;
    s16 length;
    u8 isDown;
    u8 hasHit;
    u8 isThere;
} FallenTree;

static FallenTree sTrees[MAX_TREES];

#define MAX_ACTOR_DAMAGE 8

typedef struct {
    Actor* actor;
    f32 damage;
} ActorDamage;

static ActorDamage sActorDamage[MAX_ACTOR_DAMAGE];
static s32 sNextActorDamage;

typedef struct {
    Vec3f normal;
    f32 size; // 0 if it's gone
    s16 pos[HOLE_MOVING][3];
} HoleBottom;

// All it takes to make the same one in another game
typedef struct {
    s16 scene;
    u8 material;
    u8 known;
    u32 seed;
    u32 time;
    f32 size;
    Vec3f pos;
    Vec3f normal;
} HoleNews;

typedef struct {
    s16 scene; // -1 if it's empty
    s16 count;
    s16 next; // Where the next one goes. The old ones there stay until then.
    u8 hasDL;
    u32 time;
    f32 radius;
    Vec3f origin;
    HoleBottom bottoms[HOLES_PER_GROUP];
    HoleNews news[HOLES_PER_GROUP];
    Vtx vtx[2][HOLES_PER_GROUP][HOLE_VERTS]; // One is still being drawn while the other one changes.
    Gfx dl[2][(HOLES_PER_GROUP * (1 + (HOLE_POINTS / 2) + (HOLE_POINTS * 2))) + 1];
} HoleGroup;

static HoleGroup sHoles[MAX_HOLE_GROUPS];
static s32 sHoleSide;
static s32 sNextHole; // Group

typedef struct {
    s16 scene; // -1 if it's empty
    u8 hasDL;
    u8 known;
    u32 time;
    f32 radius;
    Vec3f pos;
    Vtx vtx[CRATER_VERTS];
    Vtx deep[2][CRATER_VERTS]; // As seen from where the camera is. One is still being drawn while the other one changes.
    Gfx dl[2][1 + (SPOKES / 2) + ((RINGS - 1) * (1 + SPOKES)) + 1];
} Crater;

static Crater sCraters[MAX_CRATERS];
static s32 sNextCrater;

typedef struct {
    Vec3f pos;
    Vec3f checkedPos;
    Vec3f velocity;
    Vec3f size;
    Vec3s rot;
    Vec3s spin;
    Color_RGB8 color;
    u8 shape;
    s16 life; // 0 if it isn't used
    u8 isResting;
    u8 isChip; // Too small and too short to bump into anything
    u8 gloss;  // How much it glints
    u8 generation;
} Debris;

static Debris sDebris[MAX_DEBRIS];
static s32 sNextDebris;

// Rubble: what's left of something that broke. Unlike the flying pieces, it stays.

#define CHUNKS 16
#define MAX_RUBBLE 224
#define RUBBLE_SCALE 16.0f
#define GRAIN_SIZE 32
#define REST_HELD 10000    // Stuck in a wall
#define REST_UNKNOWN 10001 // It came from another game

typedef struct {
    s16 scene; // -1 if it's empty
    s16 owner; // Which breakable, or -1
    u8 hasDL;
    u8 count;
    u8 isStone; // Which texture it has
    u8 known;
    u32 time;
    f32 radius;
    f32 drop; // How high it still is above the ground
    f32 fall;
    s16 rest[CHUNKS]; // How high each one lies above the ground, or one of the values below
    s16 left[CHUNKS]; // How far it still has to fall, in the units of its corners
    s16 speed[CHUNKS];
    u32 falling;      // A bit for each
    Vec3f pos;
    Vtx vtx[CHUNKS * 8];
    Gfx dl[((CHUNKS / 4) * (1 + (4 * 6))) + 1];
} Rubble;

static Rubble sRubble[MAX_RUBBLE];
static s32 sNextRubble;
static u8 sGrainTex[GRAIN_SIZE * GRAIN_SIZE] __attribute__((aligned(8)));
static u8 sStoneTex[GRAIN_SIZE * GRAIN_SIZE] __attribute__((aligned(8)));

static Actor* sBlasts[MAX_BLASTS];
static s32 sIsReady;
static s32 sIsNewVisit = true;
static s32 sTowerWait;

s32 Destruction_IsEnabled(void) {
    return GET_SETTING(u32, "destruction") != 0;
}

static void ClearMarks(void) {
    s32 i;

    for (i = 0; i < MAX_RUBBLE; i++) {
        sRubble[i].scene = -1;
    }
    for (i = 0; i < MAX_GONE; i++) {
        sGone[i].scene = -1;
    }

    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        sHoles[i].scene = -1;
        sHoles[i].count = 0;
        sHoles[i].next = 0;
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        sCraters[i].scene = -1;
    }
    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        sStates[i].isBroken = false;
        sStates[i].damage = 0.0f;
    }
    sNextHole = 0;
    sNextCrater = 0;
    sIsReady = true;
}

// Everything after this moment never happened. See respawn.c
void Destruction_Forget(u32 time) {
    s32 i;

    Carve_Forget(time);

    for (i = 0; i < MAX_RUBBLE; i++) {
        if (sRubble[i].time > time) {
            sRubble[i].scene = -1;
        }
    }
    for (i = 0; i < MAX_GONE; i++) {
        if (sGone[i].time > time) {
            sGone[i].scene = -1;
        }
    }

    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        if (sHoles[i].time > time) {
            sHoles[i].scene = -1;
            sHoles[i].count = 0;
            sHoles[i].next = 0;
        }
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        if (sCraters[i].time > time) {
            sCraters[i].scene = -1;
        }
    }
    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        // What is gone from the area stays away until it is loaded again.
        if (sStates[i].time > time) {
            sStates[i].isBroken = false;
            sStates[i].damage = 0.0f;
        }
    }
}

static s32 sJobCount;
static s32 sSettleCount;
static void DropChunks(Rubble* rubble);

void Destruction_ForgetAll(void) {
    sJobCount = sSettleCount = 0;
    Carve_ForgetAll();
    ClearMarks();
}

// The area is left. The game loads it again as it was, and then everything that was broken is broken again. That lasts
// until the three days start over.
void Destruction_Reset(void) {
    s32 i;

    sJobCount = sSettleCount = 0;
    Carve_Reset();
    for (i = 0; i < MAX_TREES; i++) {
        sTrees[i].actor = NULL;
    }
    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        sStates[i].isRemoved = false;
    }
    for (i = 0; i < MAX_DEBRIS; i++) {
        sDebris[i].life = 0;
    }
    for (i = 0; i < MAX_RUBBLE; i++) {
        sRubble[i].drop = 0.0f;
        while ((sRubble[i].scene >= 0) && (sRubble[i].falling != 0)) {
            DropChunks(&sRubble[i]);
        }
    }
    sIsNewVisit = true;
    for (i = 0; i < MAX_BLASTS; i++) {
        sBlasts[i] = NULL;
    }
    for (i = 0; i < MAX_ACTOR_DAMAGE; i++) {
        sActorDamage[i].actor = NULL;
    }
}

static f32 RandRange(f32 min, f32 max) {
    return min + (Rand_ZeroOne() * (max - min));
}

static s32 GetMaterial(PlayState* play, CollisionPoly* poly, s32 bgId) {
    switch (SurfaceType_GetMaterial(&play->colCtx, poly, bgId)) {
        case SURFACE_MATERIAL_BRIDGE:
        case SURFACE_MATERIAL_WOOD:
            return MATERIAL_WOOD;
        case SURFACE_MATERIAL_STONE:
        case SURFACE_MATERIAL_CARPET:
        case SURFACE_MATERIAL_LAVA:
            return MATERIAL_STONE;
        case SURFACE_MATERIAL_ICE:
        case SURFACE_MATERIAL_SNOW:
            return MATERIAL_SNOW;
        default:
            // Walls hardly ever have the right one, but there are no walls of dirt or grass in a town.
            return (fabsf(COLPOLY_GET_NORMAL(poly->normal.y)) < 0.5f) ? MATERIAL_STONE : MATERIAL_DIRT;
    }
}

static void SetVtx(Vtx* vtx, Vec3f* pos, Vec3f* origin, f32 scale, Color_RGB8* color, f32 light, s32 alpha) {
    vtx->v.ob[0] = (pos->x - origin->x) * scale;
    vtx->v.ob[1] = (pos->y - origin->y) * scale;
    vtx->v.ob[2] = (pos->z - origin->z) * scale;
    vtx->v.flag = 0;
    vtx->v.tc[0] = vtx->v.tc[1] = 0;
    vtx->v.cn[0] = (u8)CLAMP(color->r * light, 0.0f, 255.0f);
    vtx->v.cn[1] = (u8)CLAMP(color->g * light, 0.0f, 255.0f);
    vtx->v.cn[2] = (u8)CLAMP(color->b * light, 0.0f, 255.0f);
    vtx->v.cn[3] = alpha;
}

// Two directions along a surface. Seen from the front, turning from side to up goes counterclockwise.
static void GetSides(Vec3f* normal, Vec3f* side, Vec3f* up) {
    f32 length;

    if (fabsf(normal->y) > 0.9f) {
        side->x = 1.0f - SQ(normal->x);
        side->y = -normal->x * normal->y;
        side->z = -normal->x * normal->z;
    } else {
        side->x = normal->z;
        side->y = 0.0f;
        side->z = -normal->x;
    }
    length = MAX(sqrtf(SQ(side->x) + SQ(side->y) + SQ(side->z)), 0.001f);
    side->x /= length;
    side->y /= length;
    side->z /= length;
    up->x = (normal->y * side->z) - (normal->z * side->y);
    up->y = (normal->z * side->x) - (normal->x * side->z);
    up->z = (normal->x * side->y) - (normal->y * side->x);
}

static void GetPlane(CollisionPoly* poly, Vec3f* normal, Vec3f* side, Vec3f* up) {
    CollisionPoly_GetNormalF(poly, &normal->x, &normal->y, &normal->z);
    GetSides(normal, side, up);
}

static void OnPlane(Vec3f* dest, Vec3f* pos, Vec3f* side, Vec3f* up, f32 x, f32 y) {
    dest->x = pos->x + (side->x * x) + (up->x * y);
    dest->y = pos->y + (side->y * x) + (up->y * y);
    dest->z = pos->z + (side->z * x) + (up->z * y);
}

// Debris

static const Color_RGB8* sTint; // Instead of the colors of the material

static Debris* AddDebris(Vec3f* pos, Vec3f* velocity, s32 material, f32 size, s32 life, s32 isChip) {
    MaterialInfo* info = &sMaterials[material];
    Debris* debris;
    const Color_RGB8* color = (sTint != NULL) ? sTint : (Rand_ZeroOne() < 0.6f) ? &info->light : &info->dark;
    f32 light = RandRange(0.75f, 1.05f);

    if (sLevel->debris == 0) {
        return NULL;
    }
    debris = &sDebris[sNextDebris % sLevel->debris];
    sNextDebris = (sNextDebris + 1) % sLevel->debris;
    debris->pos = debris->checkedPos = *pos;
    debris->velocity = *velocity;
    debris->shape = info->shape;
    debris->size.x = size * RandRange(0.7f, 1.3f);
    debris->size.y = size * RandRange(0.6f, 1.0f);
    debris->size.z = size * RandRange(0.7f, 1.3f);
    if (info->shape == DEBRIS_PLANK) {
        debris->size.x *= 0.45f;
        debris->size.y *= 0.25f;
        debris->size.z *= 2.0f;
    } else if (info->shape == DEBRIS_SHRED) {
        debris->size.y = 1.0f;
    }
    debris->rot.x = Rand_ZeroOne() * 0x7FFF;
    debris->rot.y = Rand_ZeroOne() * 0x7FFF;
    debris->rot.z = 0;
    debris->spin.x = (s16)Rand_CenteredFloat(0x3000);
    debris->spin.y = (s16)Rand_CenteredFloat(0x2000);
    debris->spin.z = 0;
    debris->color.r = color->r * light;
    debris->color.g = color->g * light;
    debris->color.b = color->b * light;
    debris->life = life;
    debris->isResting = false;
    debris->isChip = isChip;
    debris->gloss = 0;
    debris->generation++;
    return debris;
}

static void Dust(PlayState* play, Vec3f* pos, s32 scale, s32 life) {
    Vec3f velocity = { 0.0f, 0.8f, 0.0f };
    Vec3f accel = { 0.0f, 0.05f, 0.0f };

    velocity.x = Rand_CenteredFloat(3.0f);
    velocity.z = Rand_CenteredFloat(3.0f);
    func_800B1210(play, pos, &velocity, &accel, scale, life);
}

// Broken glass on the floor. Not all of them, or it would be a lot of noise.
static void Tinkle(PlayState* play, Debris* debris, f32 speed) {
    static u32 sLast;

    if ((debris->gloss == 0) || (speed < 3.0f) || ((play->gameplayFrames - sLast) < 3)) {
        return;
    }
    sLast = play->gameplayFrames;
    SoundSource_PlaySfxAtFixedWorldPos(play, &debris->pos, 20, NA_SE_EV_GLASSBROKEN_BOUND);
}

static void UpdateDebris(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_DEBRIS; i++) {
        Debris* debris = &sDebris[i];
        CollisionPoly* poly;
        Vec3f next;
        Vec3f hit;
        Vec3f n;
        f32 dot;
        s32 bgId;
        s32 isDrawn;
        s32 isShred = debris->shape == DEBRIS_SHRED;

        if (debris->life == 0) {
            continue;
        }
        debris->life--;
        if (debris->isResting) {
            continue;
        }
        debris->velocity.y -= isShred ? 0.35f : 1.3f;
        if (isShred) {
            debris->velocity.x *= 0.93f;
            debris->velocity.z *= 0.93f;
            debris->velocity.y = MAX(debris->velocity.y, -3.0f);
        }
        debris->rot.x += debris->spin.x;
        debris->rot.y += debris->spin.y;
        next.x = debris->pos.x + debris->velocity.x;
        next.y = debris->pos.y + debris->velocity.y;
        next.z = debris->pos.z + debris->velocity.z;
        // Looking for walls is slow, so it only happens every other frame, for both frames at once.
        if (debris->isChip || ((i + play->gameplayFrames) & 1)) {
            debris->pos = next;
            continue;
        }
        if (!Surface_LineTest(play, &debris->checkedPos, &next, &hit, &poly, &bgId, false, &isDrawn)) {
            debris->pos = debris->checkedPos = next;
            continue;
        }
        CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
        dot = (debris->velocity.x * n.x) + (debris->velocity.y * n.y) + (debris->velocity.z * n.z);
        debris->velocity.x = (debris->velocity.x - (n.x * dot * 1.4f)) * 0.65f;
        debris->velocity.y = (debris->velocity.y - (n.y * dot * 1.4f)) * 0.65f;
        debris->velocity.z = (debris->velocity.z - (n.z * dot * 1.4f)) * 0.65f;
        debris->pos.x = hit.x + n.x;
        debris->pos.y = hit.y + n.y;
        debris->pos.z = hit.z + n.z;
        debris->checkedPos = debris->pos;
        Tinkle(play, debris, -dot);
        debris->spin.x = debris->spin.x * 0.6f;
        debris->spin.y = debris->spin.y * 0.6f;
        if ((n.y > 0.6f) && ((SQ(debris->velocity.x) + SQ(debris->velocity.y) + SQ(debris->velocity.z)) < 6.0f)) {
            // Flat on the ground
            debris->isResting = true;
            debris->pos.y += debris->size.y * 0.3f;
            debris->rot.x = 0;
        }
    }
}

// Bullet holes

static void MakeHoleDL(HoleGroup* group) {
    s32 side;
    s32 i;
    s32 k;

    for (side = 0; side < 2; side++) {
        Gfx* gfx = group->dl[side];

        for (i = 0; i < HOLES_PER_GROUP; i++) {
            gSPVertex(gfx++, group->vtx[side][i], HOLE_VERTS, 0);
            // The bottom, the wall of the hole, and the dirt around it
            for (k = 0; k < HOLE_POINTS; k += 2) {
                gSP2Triangles(gfx++, 0, 1 + k, 2 + k, 0, 0, 2 + k, 1 + ((k + 2) % HOLE_POINTS), 0);
            }
            for (k = 0; k < HOLE_POINTS; k++) {
                s32 a = 1 + k;
                s32 b = 1 + ((k + 1) % HOLE_POINTS);

                gSP2Triangles(gfx++, a, a + HOLE_POINTS, b + HOLE_POINTS, 0, a, b + HOLE_POINTS, b, 0);
            }
            for (k = 0; k < HOLE_POINTS; k++) {
                s32 a = 1 + (HOLE_POINTS * 2) + k;
                s32 b = 1 + (HOLE_POINTS * 2) + ((k + 1) % HOLE_POINTS);

                gSP2Triangles(gfx++, a, a + HOLE_POINTS, b + HOLE_POINTS, 0, a, b + HOLE_POINTS, b, 0);
            }
        }
        gSPEndDisplayList(gfx++);
    }
    group->hasDL = true;
}

// Seen from the side, the bottom of a hole isn't right behind its opening. Moving it along makes the hole look deep.
static void MoveBottoms(PlayState* play, HoleGroup* group, s32 side) {
    Vec3f* eye = &play->view.eye;
    s32 i;
    s32 k;

    for (i = 0; i < group->count; i++) {
        HoleBottom* bottom = &group->bottoms[i];
        Vtx* vtx = group->vtx[side][i];
        Vec3f to;
        f32 height;
        f32 length;
        f32 shift;

        if (bottom->size == 0.0f) {
            continue;
        }
        to.x = eye->x - group->origin.x - (bottom->pos[0][0] / HOLE_SCALE);
        to.y = eye->y - group->origin.y - (bottom->pos[0][1] / HOLE_SCALE);
        to.z = eye->z - group->origin.z - (bottom->pos[0][2] / HOLE_SCALE);
        height = (to.x * bottom->normal.x) + (to.y * bottom->normal.y) + (to.z * bottom->normal.z);
        if (height < 1.0f) {
            continue; // Seen from the back
        }
        to.x -= bottom->normal.x * height;
        to.y -= bottom->normal.y * height;
        to.z -= bottom->normal.z * height;
        length = MAX(sqrtf(SQ(to.x) + SQ(to.y) + SQ(to.z)), 0.01f);
        shift = MIN(length / height, 0.42f) * bottom->size * HOLE_SCALE / length;
        for (k = 0; k < HOLE_MOVING; k++) {
            vtx[k].v.ob[0] = bottom->pos[k][0] + (s16)(to.x * shift);
            vtx[k].v.ob[1] = bottom->pos[k][1] + (s16)(to.y * shift);
            vtx[k].v.ob[2] = bottom->pos[k][2] + (s16)(to.z * shift);
        }
    }
}

static void MakeHole(HoleNews* news) {
    static Color_RGB8 sBlack = { 14, 12, 10 };
    HoleGroup* group;
    HoleBottom* bottom;
    Color_RGB8 inside;
    Vtx* vtx;
    s32 k;
    Vec3f normal = news->normal;
    Vec3f* pos = &news->pos;
    f32 size = news->size;
    Vec3f side;
    Vec3f up;
    Vec3f point;
    Vec3f center;
    s16 turn;
    u32 seed = Rand_Next();
    s32 slot;
    s32 i;

    if (sLevel->holeGroups == 0) {
        return;
    }
    for (i = 0; i < sLevel->holeGroups; i++) {
        group = &sHoles[i];
        if ((group->scene == news->scene) && (group->next < HOLES_PER_GROUP) &&
            (Math_Vec3f_DistXYZ(&group->origin, pos) <= HOLE_REACH)) {
            break;
        }
    }
    if (i == sLevel->holeGroups) {
        sNextHole %= sLevel->holeGroups;
        group = &sHoles[sNextHole++];
        if ((group->scene != news->scene) || (Math_Vec3f_DistXYZ(&group->origin, pos) > HOLE_REACH)) {
            // Starts over here
            bzero(group->vtx, sizeof(group->vtx));
            bzero(group->bottoms, sizeof(group->bottoms));
            group->scene = news->scene;
            group->count = 0;
            group->radius = 0.0f;
            group->origin = *pos;
            if (!group->hasDL) {
                MakeHoleDL(group);
            }
        }
        group->next = 0;
    }
    slot = group->next++;
    group->count = MAX(group->count, slot + 1);
    group->time = news->time;
    group->radius = MAX(group->radius, Math_Vec3f_DistXYZ(&group->origin, pos) + 10.0f);
    group->news[slot] = *news;
    Rand_Seed(news->seed);
    turn = (s16)(Rand_ZeroOne() * 65535.0f);

    // Warmer than rubble, like the walls of the town
    inside = sMaterials[news->material].light;
    inside.g = (inside.g * 7) / 8;
    inside.b = (inside.b * 3) / 4;
    vtx = group->vtx[0][slot];
    bottom = &group->bottoms[slot];
    GetSides(&normal, &side, &up);
    center.x = pos->x + (normal.x * 0.3f);
    center.y = pos->y + (normal.y * 0.3f);
    center.z = pos->z + (normal.z * 0.3f);
    SetVtx(&vtx[0], &center, &group->origin, HOLE_SCALE, &sBlack, 0.6f, 255);
    for (i = 0; i < HOLE_POINTS; i++) {
        s16 angle = turn + (i * (0x10000 / HOLE_POINTS)) + (s16)Rand_CenteredFloat(0x1400);
        f32 sin = Math_SinS(angle);
        f32 cos = Math_CosS(angle);
        f32 rim = size * RandRange(0.7f, 0.88f);
        f32 inner = size * RandRange(0.3f, 0.38f);
        f32 outer = rim * RandRange(1.4f, 1.8f);
        // Light comes from above, so it falls on the lower side of a hole in a wall.
        f32 light = 0.46f - (((side.y * cos) + (up.y * sin)) * 0.42f) + (normal.y * 0.1f);

        OnPlane(&point, &center, &side, &up, cos * inner, sin * inner);
        SetVtx(&vtx[1 + i], &point, &group->origin, HOLE_SCALE, &inside, 0.04f + (light * 0.22f), 255);
        OnPlane(&point, &center, &side, &up, cos * rim, sin * rim);
        SetVtx(&vtx[1 + HOLE_POINTS + i], &point, &group->origin, HOLE_SCALE, &inside,
               light * RandRange(0.9f, 1.05f), 255);
        SetVtx(&vtx[1 + (HOLE_POINTS * 2) + i], &point, &group->origin, HOLE_SCALE, &sBlack, 1.0f, 120);
        OnPlane(&point, &center, &side, &up, cos * outer, sin * outer);
        SetVtx(&vtx[1 + (HOLE_POINTS * 3) + i], &point, &group->origin, HOLE_SCALE, &sBlack, 1.0f, 0);
    }
    bottom->normal = normal;
    bottom->size = size;
    for (i = 0; i < HOLE_MOVING; i++) {
        for (k = 0; k < 3; k++) {
            bottom->pos[i][k] = vtx[i].v.ob[k];
        }
    }
    for (i = 0; i < HOLE_VERTS; i++) {
        group->vtx[1][slot][i] = vtx[i];
    }
    Rand_Seed(seed);
}

static void AddHole(PlayState* play, Vec3f* pos, CollisionPoly* poly, s32 material, f32 size) {
    HoleNews news;

    news.scene = play->sceneId;
    news.material = material;
    news.known = Link_GetKnown();
    news.seed = Rand_Next();
    news.time = Respawn_GetTime();
    news.size = size;
    news.pos = *pos;
    CollisionPoly_GetNormalF(poly, &news.normal.x, &news.normal.y, &news.normal.z);
    MakeHole(&news);
    if (Link_CanSend()) {
        u32 words[9];

        words[0] = material;
        words[1] = Link_Word(size);
        words[2] = news.seed;
        words[3] = Link_Word(pos->x);
        words[4] = Link_Word(pos->y);
        words[5] = Link_Word(pos->z);
        words[6] = Link_Word(news.normal.x);
        words[7] = Link_Word(news.normal.y);
        words[8] = Link_Word(news.normal.z);
        Link_Send(LINK_HOLE, words, 9);
    }
}

// Someone else's bullet made one.
void Destruction_OnHole(PlayState* play, u32* words) {
    HoleNews news;

    if (!Destruction_IsEnabled() || (sLevel == NULL) || (words[0] >= ARRAY_COUNT(sMaterials))) {
        return;
    }
    if (!sIsReady) {
        ClearMarks();
    }
    news.scene = play->sceneId;
    news.material = words[0];
    news.known = Link_GetKnown();
    news.seed = words[2];
    news.time = Respawn_GetTime();
    news.size = CLAMP(Link_Float(words[1]), 1.0f, 12.0f);
    news.pos.x = Link_Float(words[3]);
    news.pos.y = Link_Float(words[4]);
    news.pos.z = Link_Float(words[5]);
    news.normal.x = Link_Float(words[6]);
    news.normal.y = Link_Float(words[7]);
    news.normal.z = Link_Float(words[8]);
    MakeHole(&news);
}

// A bullet hit a wall, the floor or the ceiling.
void Destruction_BulletHit(PlayState* play, Vec3f* pos, Vec3f* dir, CollisionPoly* poly, s32 bgId, s32 isShotgun, s32 isHeavy,
                           s32 isTheirs) {
    s32 material;
    s32 count;
    s32 i;
    Vec3f n;

    if (!Destruction_IsEnabled() || (poly == NULL)) {
        return;
    }
    material = GetMaterial(play, poly, bgId);
    // Holes can't follow moving things like doors. Where those of the others are is up to them.
    if ((bgId == BGCHECK_SCENE) && !isTheirs) {
        AddHole(play, pos, poly, material, isHeavy ? 9.5f : isShotgun ? 3.8f : 5.2f);
    }
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    count = isHeavy ? 9 : isShotgun ? 1 : 3;
    for (i = 0; i < count; i++) {
        Vec3f velocity;

        velocity.x = (n.x * RandRange(2.0f, 6.0f)) + Rand_CenteredFloat(5.0f);
        velocity.y = (n.y * RandRange(2.0f, 6.0f)) + RandRange(0.0f, 5.0f);
        velocity.z = (n.z * RandRange(2.0f, 6.0f)) + Rand_CenteredFloat(5.0f);
        AddDebris(pos, &velocity, material, RandRange(1.0f, isHeavy ? 3.6f : 2.2f), 12 + (s32)(Rand_ZeroOne() * 8.0f), true);
    }
}

// Craters


static void MakeCraterDL(Crater* crater) {
    s32 side;
    s32 ring;
    s32 i;

    for (side = 0; side < 2; side++) {
        Gfx* gfx = crater->dl[side];

        // The first ring with the middle, two triangles at a time
        gSPVertex(gfx++, crater->deep[side], 1 + SPOKES, 0);
        for (i = 0; i < SPOKES; i += 2) {
            gSP2Triangles(gfx++, 0, 1 + i, 2 + i, 0, 0, 2 + i, 1 + ((i + 2) % SPOKES), 0);
        }
        for (ring = 0; ring < (RINGS - 1); ring++) {
            gSPVertex(gfx++, &crater->deep[side][1 + (ring * SPOKES)], SPOKES * 2, 0);
            for (i = 0; i < SPOKES; i++) {
                s32 next = (i + 1) % SPOKES;

                gSP2Triangles(gfx++, i, i + SPOKES, next + SPOKES, 0, i, next + SPOKES, next, 0);
            }
        }
        gSPEndDisplayList(gfx++);
    }
    crater->hasDL = true;
}

// Like the bottom of a bullet hole, the middle of a crater moves along with the camera. That makes it look as deep as it
// would really be, while the ground below it is still flat.
static void DeepenCrater(PlayState* play, Crater* crater, s32 side) {
    static const f32 sDepth[] = { 0.5f, 0.42f, 0.17f }; // The middle and the first two rings, compared to the radius
    Vtx* a = &crater->vtx[1 + SPOKES];
    Vtx* b = &crater->vtx[1 + SPOKES + (SPOKES / 3)];
    Vtx* c = &crater->vtx[1 + SPOKES + ((SPOKES * 2) / 3)];
    Vec3f ab = { b->v.ob[0] - a->v.ob[0], b->v.ob[1] - a->v.ob[1], b->v.ob[2] - a->v.ob[2] };
    Vec3f ac = { c->v.ob[0] - a->v.ob[0], c->v.ob[1] - a->v.ob[1], c->v.ob[2] - a->v.ob[2] };
    Vec3f normal;
    Vec3f to;
    f32 height;
    f32 length;
    s32 i;
    s32 k;

    for (i = 0; i < CRATER_VERTS; i++) {
        crater->deep[side][i] = crater->vtx[i];
    }
    if (crater->vtx[0].v.cn[3] != 255) {
        return; // Only soot
    }
    Math3D_Vec3f_Cross(&ab, &ac, &normal);
    length = sqrtf(SQ(normal.x) + SQ(normal.y) + SQ(normal.z));
    if (length < 1.0f) {
        return;
    }
    Math_Vec3f_Scale(&normal, 1.0f / length);
    Math_Vec3f_Diff(&play->view.eye, &crater->pos, &to);
    height = (to.x * normal.x) + (to.y * normal.y) + (to.z * normal.z);
    if (fabsf(height) < 1.0f) {
        return;
    }
    to.x -= normal.x * height;
    to.y -= normal.y * height;
    to.z -= normal.z * height;
    height = fabsf(height);
    length = sqrtf(SQ(to.x) + SQ(to.y) + SQ(to.z));
    for (i = 0; i < (1 + (SPOKES * 2)); i++) {
        f32 depth = crater->radius * sDepth[(i == 0) ? 0 : (i <= SPOKES) ? 1 : 2];
        f32 shift = depth / (height + depth);

        // Never past the rim
        if ((length * shift) > (depth * 0.7f)) {
            shift = (depth * 0.7f) / length;
        }
        for (k = 0; k < 3; k++) {
            crater->deep[side][i].v.ob[k] += (s16)((&to.x)[k] * shift * CRATER_SCALE);
        }
    }
}

// Another one in the same place in the list isn't the same one, so it shouldn't glide from there to here. The height is left
// out, because rubble falls.
static u32 GetPlaceId(u32 id, s32 index, const Vec3f* pos) {
    return id + (index * 0x100) + (((s32)pos->x + ((s32)pos->z * 7)) & 0xFF);
}

// The middle of a crater and the bottom of a bullet hole only follow the camera 20 times a second. Without this they stutter
// on a screen that shows more pictures than that, while everything around them moves smoothly.
static void StartSmooth(PlayState* play, u32 id) {

    OPEN_DISPS(play->state.gfxCtx);
    gEXMatrixGroupSimple(POLY_OPA_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP,
                         G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void EndSmooth(PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    CLOSE_DISPS(play->state.gfxCtx);
}

static Crater* GetCrater(PlayState* play, Vec3f* pos, f32* radius) {
    Crater* crater;
    s32 i;

    // A second explosion in the same place makes the same crater a bit bigger.
    for (i = 0; i < sLevel->craters; i++) {
        crater = &sCraters[i];
        if ((crater->scene == play->sceneId) && (Math_Vec3f_DistXYZ(&crater->pos, pos) < (crater->radius * 0.45f))) {
            *radius = CLAMP(MAX(*radius, crater->radius * 1.12f), 0.0f, 85.0f);
            return crater;
        }
    }
    sNextCrater %= sLevel->craters;
    crater = &sCraters[sNextCrater++];
    return crater;
}

// Not a real hole: a ring of broken ground with a dark middle. It follows the shape of the ground, and stops at walls.
static void AddCrater(PlayState* play, Vec3f* pos, CollisionPoly* poly, s32 material, f32 radius, s32 isScorch) {
    static f32 sRadius[RINGS] = { 0.36f, 0.66f, 0.86f, 1.12f, 1.9f };
    static f32 sHeight[RINGS] = { 0.2f, 0.9f, 1.0f, 0.3f, 0.2f }; // The third one is the rim.
    static Color_RGB8 sBlack = { 16, 13, 11 };
    MaterialInfo* info = &sMaterials[material];
    Crater* crater;
    Vec3f normal;
    Vec3f side;
    Vec3f up;
    Vec3f above;
    s32 spoke;
    s32 ring;

    if (sLevel->craters == 0) {
        return;
    }
    crater = GetCrater(play, pos, &radius);
    crater->scene = play->sceneId;
    crater->time = Respawn_GetTime();
    crater->pos = *pos;
    crater->radius = radius;
    crater->known = Link_GetKnown();
    GetPlane(poly, &normal, &side, &up);
    above.x = pos->x + (normal.x * 8.0f);
    above.y = pos->y + (normal.y * 8.0f);
    above.z = pos->z + (normal.z * 8.0f);
    {
        Vec3f center;

        OnPlane(&center, pos, &normal, &side, 0.3f, 0.0f);
        SetVtx(&crater->vtx[0], &center, pos, CRATER_SCALE, isScorch ? &sBlack : &info->dark, isScorch ? 0.8f : 0.13f,
               isScorch ? 215 : 255);
    }

    for (spoke = 0; spoke < SPOKES; spoke++) {
        s16 angle = (spoke * (0x10000 / SPOKES)) + (s16)Rand_CenteredFloat(0x500);
        f32 sin = Math_SinS(angle);
        f32 cos = Math_CosS(angle);
        f32 stretch = RandRange(0.8f, 1.2f);
        f32 limit = 10000.0f;
        // As if the light comes from one side: the slopes that face it are lighter.
        f32 light = 1.0f + (cos * 0.2f);
        Vec3f last = *pos;
        Vec3f end;
        Vec3f hit;
        CollisionPoly* hitPoly;
        s32 isDrawn;
        s32 bgId;

        OnPlane(&end, &above, &side, &up, cos * radius * 2.2f, sin * radius * 2.2f);
        if (Surface_LineTest(play, &above, &end, &hit, &hitPoly, &bgId, false, &isDrawn)) {
            limit = MAX(Math_Vec3f_DistXYZ(&above, &hit) - 1.0f, 1.0f);
        }
        for (ring = 0; ring < RINGS; ring++) {
            f32 dist = MIN(radius * sRadius[ring] * stretch * RandRange(0.92f, 1.08f), limit);
            f32 height = sHeight[ring];
            Vec3f flat;
            Vec3f from;
            Vec3f to;
            Vec3f point;
            Color_RGB8* color;
            f32 shade;
            s32 alpha = 255;
            s32 isThere = true;

            OnPlane(&flat, pos, &side, &up, cos * dist, sin * dist);
            from.x = flat.x + (normal.x * 22.0f);
            from.y = flat.y + (normal.y * 22.0f);
            from.z = flat.z + (normal.z * 22.0f);
            to.x = flat.x - (normal.x * 22.0f);
            to.y = flat.y - (normal.y * 22.0f);
            to.z = flat.z - (normal.z * 22.0f);
            if (Surface_LineTest(play, &from, &to, &hit, &hitPoly, &bgId, false, &isDrawn) && isDrawn &&
                (bgId == BGCHECK_SCENE) && (Math_Vec3f_DistXYZ(&flat, &hit) < 30.0f)) {
                // Where nothing is drawn, it finds what is behind that, which can be on the other side of the area.
                last = hit;
            } else {
                // Over an edge: stays where the ground ended
                limit = MIN(limit, dist);
                isThere = false;
            }
            if (isScorch) {
                static u8 sAlpha[RINGS] = { 205, 170, 125, 70, 0 };

                height = 0.3f;
                color = &sBlack;
                shade = 1.0f;
                alpha = sAlpha[ring];
                if (!isThere) {
                    alpha = 0; // Nothing to be black
                }
            } else if (ring == 0) {
                color = &info->dark;
                shade = RandRange(0.16f, 0.3f);
            } else if (ring == 1) {
                height = radius * RandRange(0.01f, 0.07f);
                color = &info->dark;
                shade = RandRange(0.28f, 0.6f) * (2.0f - light);
            } else if (ring == 2) {
                // Broken lumps, one higher than the other
                height = radius * ((spoke & 1) ? RandRange(0.03f, 0.09f) : RandRange(0.1f, 0.17f));
                color = (Rand_ZeroOne() < 0.4f) ? &info->light : &info->dark;
                shade = RandRange(0.6f, 0.95f) * light;
            } else if (ring == 3) {
                color = &info->dark;
                shade = RandRange(0.3f, 0.65f) * light;
                alpha = 225;
            } else {
                color = &sBlack;
                shade = 1.0f;
                alpha = 0;
            }
            point.x = last.x + (normal.x * height);
            point.y = last.y + (normal.y * height);
            point.z = last.z + (normal.z * height);
            SetVtx(&crater->vtx[1 + (ring * SPOKES) + spoke], &point, pos, CRATER_SCALE, color, shade, alpha);
        }
    }
    if (!crater->hasDL) {
        MakeCraterDL(crater);
    }
}

// The surface next to a hole, if it's there. The result is how far it is from the flat plane through the middle.
static s32 FindBeside(PlayState* play, Vec3f* pos, Vec3f* normal, Vec3f* side, Vec3f* up, f32 x, f32 y, Vec3f* hit,
                      f32* height) {
    CollisionPoly* poly;
    Vec3f flat;
    Vec3f from;
    Vec3f to;
    s32 isDrawn;
    s32 bgId;

    OnPlane(&flat, pos, side, up, x, y);
    from.x = flat.x + (normal->x * 22.0f);
    from.y = flat.y + (normal->y * 22.0f);
    from.z = flat.z + (normal->z * 22.0f);
    to.x = flat.x - (normal->x * 22.0f);
    to.y = flat.y - (normal->y * 22.0f);
    to.z = flat.z - (normal->z * 22.0f);
    if (!Surface_LineTest(play, &from, &to, hit, &poly, &bgId, false, &isDrawn) || !isDrawn || (bgId != BGCHECK_SCENE)) {
        return false;
    }
    *height = ((hit->x - flat.x) * normal->x) + ((hit->y - flat.y) * normal->y) + ((hit->z - flat.z) * normal->z);
    return fabsf(*height) < 23.0f; // Where nothing is drawn, it finds what is far behind that.
}

static void ClearSpokes(Crater* crater, u8* isGone) {
    s32 spoke;
    s32 ring;

    // Those next to it as well, or what is between them would hang over the hole.
    for (spoke = 0; spoke < SPOKES; spoke++) {
        if (isGone[spoke] || isGone[(spoke + 1) % SPOKES] || isGone[(spoke + SPOKES - 1) % SPOKES]) {
            for (ring = 0; ring < RINGS; ring++) {
                crater->vtx[1 + (ring * SPOKES) + spoke].v.cn[3] = 0;
            }
        }
    }
}

// The dust and dirt around a real hole, which gets thinner in long points away from it. A hole isn't round, so its edge is looked for.
static void AddSoot(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 radius) {
    static f32 sBeyond[RINGS] = { 0.0f, 0.0f, 0.0f, 0.32f, 0.85f }; // From the edge
    static u8 sAlpha[RINGS] = { 0, 0, 84, 38, 0 };
    static Color_RGB8 sBlack = { 46, 37, 29 };
    Crater* crater;
    Vec3f normal;
    Vec3f side;
    Vec3f up;
    u8 isGone[SPOKES];
    s32 spoke;
    s32 ring;
    s32 i;

    if (sLevel->craters == 0) {
        return;
    }
    crater = GetCrater(play, pos, &radius);
    crater->scene = play->sceneId;
    crater->time = Respawn_GetTime();
    crater->pos = *pos;
    crater->radius = radius;
    crater->known = Link_GetKnown();
    GetPlane(poly, &normal, &side, &up);
    SetVtx(&crater->vtx[0], pos, pos, CRATER_SCALE, &sBlack, 1.0f, 0);

    for (spoke = 0; spoke < SPOKES; spoke++) {
        s16 angle = (spoke * (0x10000 / SPOKES)) + (s16)Rand_CenteredFloat(0x500);
        f32 sin = Math_SinS(angle);
        f32 cos = Math_CosS(angle);
        f32 inside = radius * 0.6f;
        f32 edge = radius * 1.3f;
        Vec3f last = *pos;
        Vec3f hit;
        f32 height;
        f32 slope;
        s32 isThere = FindBeside(play, pos, &normal, &side, &up, cos * edge, sin * edge, &last, &height);

        isGone[spoke] = !isThere;
        if (isThere) {
            slope = height / edge;
            for (i = 0; i < 4; i++) {
                f32 middle = (inside + edge) * 0.5f;

                if (FindBeside(play, pos, &normal, &side, &up, cos * middle, sin * middle, &hit, &height) &&
                    (fabsf(height - (slope * middle)) < 7.0f)) {
                    edge = middle;
                    last = hit;
                } else {
                    inside = middle;
                }
            }
        }
        for (ring = 0; ring < RINGS; ring++) {
            f32 dist = edge + (radius * sBeyond[ring] * ((ring == 4) ? ((spoke & 1) ? 0.8f : 1.2f) * RandRange(0.8f, 1.2f) : 1.0f));
            Vec3f point;

            if (isThere && (ring > 2)) {
                isThere = FindBeside(play, pos, &normal, &side, &up, cos * dist, sin * dist, &hit, &height);
                if (isThere) {
                    last = hit;
                }
            }
            point.x = last.x + (normal.x * 0.3f);
            point.y = last.y + (normal.y * 0.3f);
            point.z = last.z + (normal.z * 0.3f);
            SetVtx(&crater->vtx[1 + (ring * SPOKES) + spoke], &point, pos, CRATER_SCALE, &sBlack, 1.0f,
                   isThere ? sAlpha[ring] : 0);
        }
    }
    ClearSpokes(crater, isGone);
    if (!crater->hasDL) {
        MakeCraterDL(crater);
    }
}

void Destruction_Scorch(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 radius) {
    if (Destruction_IsEnabled()) {
        AddCrater(play, pos, poly, 0, radius, true);
    }
}

static void MakeGrain(void) {
    s32 x;
    s32 y;

    for (x = 0; x < GRAIN_SIZE; x++) {
        f32 base = RandRange(150.0f, 255.0f) - (((x & 7) == 0) ? 70.0f : 0.0f); // Lines along the wood

        for (y = 0; y < GRAIN_SIZE; y++) {
            base += Rand_CenteredFloat(18.0f);
            base = CLAMP(base, 80.0f, 255.0f);
            sGrainTex[(y * GRAIN_SIZE) + x] = base;
        }
    }
    // Rough stone: large stains, small pits that catch the light on one side, and two cracks
    for (y = 0; y < GRAIN_SIZE; y++) {
        for (x = 0; x < GRAIN_SIZE; x++) {
            f32 here = Texture_Noise(x * 0.25f, y * 0.25f, 8, 8, 41);
            f32 next = Texture_Noise(((x + 1) % GRAIN_SIZE) * 0.25f, ((y + 1) % GRAIN_SIZE) * 0.25f, 8, 8, 41);
            f32 light = 176.0f + (Texture_Noise(x * 0.125f, y * 0.125f, 4, 4, 40) * 60.0f) + ((next - here) * 190.0f) +
                        ((Texture_Hash(x, y, 42) - 0.5f) * 44.0f);
            f32 crack = fabsf(Texture_Noise(x * 0.125f, y * 0.125f, 4, 4, 43) - 0.5f);

            if (crack < 0.035f) {
                light *= 0.55f;
            }
            sStoneTex[(y * GRAIN_SIZE) + x] = CLAMP(light, 50.0f, 255.0f);
        }
    }
}

// The corners of a box: 1 is right, 2 is up, 4 is the far end
static const u8 sFaces[6][4] = { { 2, 6, 7, 3 }, { 0, 1, 5, 4 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 }, { 4, 5, 7, 6 }, { 0, 2, 3, 1 } };

static void MakeRubbleDL(Rubble* rubble) {
    Gfx* gfx = rubble->dl;
    s32 i;
    s32 k;

    for (i = 0; i < CHUNKS; i++) {
        s32 base = (i % 4) * 8;

        if (base == 0) {
            gSPVertex(gfx++, &rubble->vtx[i * 8], 32, 0);
        }
        for (k = 0; k < 6; k++) {
            s32 a = base + sFaces[k][0];
            s32 b = base + sFaces[k][1];
            s32 c = base + sFaces[k][2];
            s32 d = base + sFaces[k][3];

            gSP2Triangles(gfx++, a, b, c, 0, a, c, d, 0);
        }
    }
    gSPEndDisplayList(gfx++);
    rubble->hasDL = true;
}

static Rubble* NewRubble(PlayState* play, s32 owner, Vec3f* pos, f32 drop) {
    Rubble* rubble = &sRubble[sNextRubble];
    s32 i;

    sNextRubble = (sNextRubble + 1) % MAX_RUBBLE;
    if (sGrainTex[1] == 0) {
        MakeGrain();
    }
    bzero(rubble->vtx, sizeof(rubble->vtx));
    if (!rubble->hasDL) {
        MakeRubbleDL(rubble);
    }
    rubble->scene = play->sceneId;
    rubble->owner = owner;
    rubble->known = Link_GetKnown();
    rubble->count = 0;
    rubble->time = Respawn_GetTime();
    rubble->radius = 0.0f;
    rubble->pos = *pos;
    rubble->drop = drop;
    rubble->fall = 0.0f;
    rubble->falling = 0;
    for (i = 0; i < CHUNKS; i++) {
        rubble->rest[i] = REST_UNKNOWN;
    }
    return rubble;
}

// size.z is the length. The corners are never quite where they should be, and the ends are splintered.
static void AddChunk(Rubble* rubble, Vec3f* pos, Vec3f* size, s16 yaw, s16 pitch, s16 roll, s32 material, f32 rough) {
    MaterialInfo* info = &sMaterials[material];
    Color_RGB8* color = (Rand_ZeroOne() < 0.6f) ? &info->light : &info->dark;
    s32 hasGrain = material != MATERIAL_METAL;
    f32 light = RandRange(0.78f, 1.05f);
    f32 sinY = Math_SinS(yaw);
    f32 cosY = Math_CosS(yaw);
    f32 sinP = Math_SinS(pitch);
    f32 cosP = Math_CosS(pitch);
    f32 sinR = Math_SinS(roll);
    f32 cosR = Math_CosS(roll);
    f32 height = (size->x * fabsf(sinR)) + (size->y * fabsf(cosR)) + (size->z * fabsf(sinP)) + 0.1f;
    s32 i;

    if (rubble->count >= CHUNKS) {
        return;
    }
    rubble->isStone = info->shape == DEBRIS_ROCK;
    for (i = 0; i < 8; i++) {
        Vtx* vtx = &rubble->vtx[(rubble->count * 8) + i];
        f32 x = ((i & 1) ? size->x : -size->x) * RandRange(1.0f - rough, 1.0f);
        f32 y = ((i & 2) ? size->y : -size->y) * RandRange(1.0f - rough, 1.0f);
        f32 z = ((i & 4) ? size->z : -size->z) * RandRange(1.0f - MAX(rough, 0.3f), 1.0f);
        f32 rolledX = (x * cosR) - (y * sinR);
        f32 rolledY = (x * sinR) + (y * cosR);
        f32 pitchedY = (rolledY * cosP) + (z * sinP);
        f32 pitchedZ = (z * cosP) - (rolledY * sinP);
        Vec3f corner;

        corner.x = pos->x + (rolledX * cosY) + (pitchedZ * sinY);
        corner.y = pos->y + pitchedY;
        corner.z = pos->z + (pitchedZ * cosY) - (rolledX * sinY);
        SetVtx(vtx, &corner, &rubble->pos, RUBBLE_SCALE, color,
               light * (0.75f + (0.25f * CLAMP(pitchedY / height, -1.0f, 1.0f))) * RandRange(0.88f, 1.0f), 255);
        vtx->v.tc[0] = hasGrain ? (s16)((x + y + 40.0f) * 1.6f * 32.0f) : (4 << 5);
        vtx->v.tc[1] = hasGrain ? (s16)(z * 32.0f) : (4 << 5);
        rubble->radius = MAX(rubble->radius, Math_Vec3f_DistXYZ(&corner, &rubble->pos));
    }
    rubble->count++;
}

static f32 GetLowest(Rubble* rubble, s32 chunk) {
    s32 lowest = 0x7FFF;
    s32 i;

    for (i = 0; i < 8; i++) {
        lowest = MIN(lowest, rubble->vtx[(chunk * 8) + i].v.ob[1]);
    }
    return rubble->pos.y + (lowest / RUBBLE_SCALE);
}

// The last one that was added lies on this ground, or on others that do.
static void SetRest(Rubble* rubble, f32 floorY) {
    if (rubble->count > 0) {
        rubble->rest[rubble->count - 1] = GetLowest(rubble, rubble->count - 1) - floorY;
    }
}

static void SetHeld(Rubble* rubble) {
    if (rubble->count > 0) {
        rubble->rest[rubble->count - 1] = REST_HELD;
    }
}

static s32 FindFloor(PlayState* play, Vec3f* pos) {
    CollisionPoly* poly;
    s32 bgId;
    f32 y = BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, pos);

    if ((y <= BGCHECK_Y_MIN) || ((pos->y - y) > 700.0f)) {
        return false;
    }
    pos->y = y;
    return true;
}

// The bottom part of a pole that's still standing
static void AddStump(PlayState* play, s32 owner, f32 x, f32 y, f32 z, f32 radius, f32 height, s32 material) {
    Vec3f pos = { x, y + 10.0f, z };
    Vec3f size = { radius, radius, height * 0.6f };
    Rubble* rubble;
    s32 i;

    if (!FindFloor(play, &pos)) {
        return;
    }
    rubble = NewRubble(play, owner, &pos, 0.0f);
    AddChunk(rubble, &pos, &size, (s16)Rand_CenteredFloat(0x1000), 0x4000, 0, material, 0.15f);
    SetRest(rubble, pos.y);
    // Long splinters
    for (i = 0; i < 3; i++) {
        Vec3f at = pos;
        Vec3f thin = { radius * 0.35f, radius * 0.3f, height * RandRange(0.7f, 1.0f) };

        at.x += Rand_CenteredFloat(radius * 1.3f);
        at.z += Rand_CenteredFloat(radius * 1.3f);
        AddChunk(rubble, &at, &thin, (s16)Rand_CenteredFloat(60000.0f), 0x4000 + (s16)Rand_CenteredFloat(0x700), 0, material, 0.3f);
        SetRest(rubble, pos.y);
    }
}

// A pile where it stood, higher in the middle. from is where it was hit from: signs on a wall fall to that side.
static void AddPile(PlayState* play, s32 owner, Vec3f* min, Vec3f* max, s32 material, s32 count, f32 length, f32 height,
                    Vec3f* from) {
    s32 shape = sMaterials[material].shape;
    Rubble* rubble = NULL;
    Vec3f center;
    f32 halfX = (max->x - min->x) * 0.5f;
    f32 halfZ = (max->z - min->z) * 0.5f;
    s32 i;

    center.x = (min->x + max->x) * 0.5f;
    center.z = (min->z + max->z) * 0.5f;
    if (halfX < 10.0f) {
        center.x += (from->x > center.x) ? (12.0f - halfX) : (halfX - 12.0f);
        halfX = 10.0f;
    }
    if (halfZ < 10.0f) {
        center.z += (from->z > center.z) ? (12.0f - halfZ) : (halfZ - 12.0f);
        halfZ = 10.0f;
    }

    if (sMaterials[material].shape != DEBRIS_SHRED) {
        // Big things fall down in a heap.
        halfX = MIN(halfX, 85.0f);
        halfZ = MIN(halfZ, 85.0f);
    }

    for (i = 0; i < count; i++) {
        f32 x = Rand_CenteredFloat(2.0f);
        f32 z = Rand_CenteredFloat(2.0f);
        f32 middle = 1.0f - MAX(fabsf(x), fabsf(z));
        s16 pitch = (s16)Rand_CenteredFloat(0x1200);
        s16 roll = (s16)Rand_CenteredFloat(0x1800);
        Vec3f pos;
        Vec3f size;
        f32 floorY;

        pos.x = center.x + (halfX * x * 1.05f);
        pos.y = min->y + 5.0f;
        pos.z = center.z + (halfZ * z * 1.05f);
        if (!FindFloor(play, &pos)) {
            continue;
        }
        floorY = pos.y;
        if (rubble == NULL) {
            rubble = NewRubble(play, owner, &pos, CLAMP(((min->y + max->y) * 0.5f) - pos.y, 10.0f, 160.0f));
        }
        if (shape == DEBRIS_ROCK) {
            size.x = length * RandRange(0.3f, 0.6f);
            size.y = length * RandRange(0.12f, 0.35f);
            size.z = length * RandRange(0.3f, 0.6f);
        } else if (shape == DEBRIS_SHRED) {
            size.x = length * RandRange(0.35f, 0.7f);
            size.y = 0.35f;
            size.z = length * RandRange(0.5f, 0.9f);
            pitch /= 3;
            roll /= 3;
        } else {
            size.x = CLAMP(length * RandRange(0.12f, 0.24f), 1.5f, 6.0f);
            size.y = size.x * RandRange(0.3f, 0.6f);
            size.z = length * RandRange(0.5f, 1.0f);
            // Some stick up out of the pile.
            if ((i % 6) == 5) {
                pitch = 0x1400 + (s16)(Rand_ZeroOne() * 0x1000);
            }
        }
        pos.y += (height * middle * Rand_ZeroOne()) + (size.y * 0.7f) + (size.z * fabsf(Math_SinS(pitch)) * 0.6f);
        AddChunk(rubble, &pos, &size, (s16)Rand_CenteredFloat(65000.0f), pitch, roll, material, (shape == DEBRIS_ROCK) ? 0.45f : 0.12f);
        SetRest(rubble, floorY);
        if (rubble->count >= CHUNKS) {
            rubble = NULL;
        }
    }
}

static void AddRubble(PlayState* play, s32 owner, Vec3f* min, Vec3f* max, s32 type, s32 material, Vec3f* from) {
    f32 sum = (max->x - min->x) + (max->y - min->y) + (max->z - min->z);
    f32 length = CLAMP(sum * 0.07f, (material == MATERIAL_PLANT) ? 5.0f : 11.0f, 30.0f);
    s32 count = CLAMP((s32)(sum * 0.065f), (material == MATERIAL_PLANT) ? 3 : 7, 40);

    switch (type) {
        case PIECE_TOWER: {
            s32 i;

            AddPile(play, owner, min, max, MATERIAL_WOOD, 64, 40.0f, 42.0f, from);
            AddPile(play, owner, min, max, MATERIAL_BANNER, 16, 24.0f, 40.0f, from);
            for (i = 0; i < 4; i++) {
                AddStump(play, owner, (i & 1) ? (min->x + 5.0f) : (max->x - 5.0f), min->y, (i & 2) ? (min->z + 5.0f) : (max->z - 5.0f),
                         5.0f, RandRange(22.0f, 70.0f), MATERIAL_WOOD);
            }
            break;
        }

        case PIECE_POST: {
            f32 x = (min->x + max->x) * 0.5f;
            f32 z = (min->z + max->z) * 0.5f;
            Vec3f low = { x - 32.0f, min->y, z - 32.0f };
            Vec3f high = { x + 32.0f, max->y, z + 32.0f };

            AddStump(play, owner, x, min->y, z, (max->x - min->x) * 0.4f, CLAMP((max->y - min->y) * 0.2f, 16.0f, 38.0f), MATERIAL_WOOD);
            AddPile(play, owner, &low, &high, MATERIAL_WOOD, CLAMP(count, 9, 14), CLAMP(length, 14.0f, 24.0f), 8.0f, from);
            break;
        }

        case PIECE_TIED:
        case PIECE_ROPE:
            AddPile(play, owner, min, max, MATERIAL_CLOTH, 5, 11.0f, 0.0f, from);
            break;

        default:
            AddPile(play, owner, min, max, material, count, length, CLAMP(sum * 0.03f, 1.0f, 16.0f), from);
            break;
    }
}

// Whatever something lies on can be blown away, and so can the wall that it's stuck in. Then it falls down as well. That is
// looked at after everything that breaks, a little later, when the game knows about the new holes.
#define MAX_SETTLES 16
#define SETTLE_WAIT 4
#define SETTLE_TIME (2 * 46875) // 2 ms per update
#define EVERYWHERE 100000.0f

typedef struct {
    Vec3f pos;
    f32 radius;
    s16 wait;
    s16 next; // Which one is looked at next
} Settle;

static Settle sSettles[MAX_SETTLES];
static s32 sSettleCount;

u32 osGetCount(void);

static void AddSettle(Vec3f* pos, f32 radius, s32 wait) {
    Settle* settle;
    s32 i;

    // One for all explosions at the same place
    for (i = 0; i < sSettleCount; i++) {
        settle = &sSettles[i];
        if ((settle->radius < EVERYWHERE) && (Math_Vec3f_DistXYZ(&settle->pos, pos) < 40.0f)) {
            settle->radius = MAX(settle->radius, radius + 40.0f);
            settle->wait = wait;
            settle->next = 0;
            return;
        }
    }
    if (sSettleCount >= MAX_SETTLES) {
        return;
    }
    settle = &sSettles[sSettleCount++];
    settle->pos = *pos;
    settle->radius = radius;
    settle->wait = wait;
    settle->next = 0;
}

// Whether there is any wall, beam or edge right next to it
static s32 IsHeld(PlayState* play, Vec3f* center) {
    s32 i;

    for (i = 0; i < 24; i++) {
        s16 yaw = i * 0x2000;
        f32 x = Math_SinS(yaw) * 13.0f;
        f32 z = Math_CosS(yaw) * 13.0f;
        f32 y = center->y + (((i / 8) - 1) * 7.0f);
        Vec3f from = { center->x - x, y, center->z - z };
        Vec3f to = { center->x + x, y, center->z + z };
        Vec3f hit;
        CollisionPoly* poly;
        s32 isDrawn;
        s32 bgId;

        if (Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn)) {
            return true;
        }
    }
    return false;
}

static void SettleChunk(PlayState* play, Rubble* rubble, s32 chunk, Settle* settle) {
    Vec3f center = { 0.0f, 0.0f, 0.0f };
    Vec3f above;
    CollisionPoly* poly;
    s16 rest = rubble->rest[chunk];
    f32 lowest;
    f32 gap;
    s32 bgId;
    s32 i;

    if (rubble->falling & (1 << chunk)) {
        return;
    }
    for (i = 0; i < 8; i++) {
        center.x += rubble->vtx[(chunk * 8) + i].v.ob[0] * (0.125f / RUBBLE_SCALE);
        center.y += rubble->vtx[(chunk * 8) + i].v.ob[1] * (0.125f / RUBBLE_SCALE);
        center.z += rubble->vtx[(chunk * 8) + i].v.ob[2] * (0.125f / RUBBLE_SCALE);
    }
    center.x += rubble->pos.x;
    center.y += rubble->pos.y;
    center.z += rubble->pos.z;
    if ((settle->radius < EVERYWHERE) ? (Math_Vec3f_DistXYZ(&center, &settle->pos) > settle->radius) : (rest == REST_HELD)) {
        return;
    }
    above = center;
    above.y += 5.0f;
    lowest = GetLowest(rubble, chunk);
    gap = lowest - BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &above);
    if (rest >= REST_HELD) {
        if ((gap < 12.0f) || IsHeld(play, &center)) {
            return;
        }
        rest = 0;
    }
    gap -= rest;
    if (gap < 3.0f) {
        return;
    }
    rubble->rest[chunk] = rest;
    if (gap > 700.0f) {
        gap = 700.0f; // Out of sight, below everything
    }
    rubble->falling |= 1 << chunk;
    rubble->left[chunk] = CLAMP(gap * RUBBLE_SCALE, 1.0f, 32000.0f);
    rubble->speed[chunk] = 0;
    rubble->radius += gap;
}

static void RunSettles(PlayState* play) {
    u32 start = osGetCount();
    Settle* settle = &sSettles[0];
    s32 i;

    for (i = 0; i < sSettleCount; i++) {
        sSettles[i].wait = MAX(sSettles[i].wait - 1, 0);
    }
    if ((sSettleCount == 0) || (settle->wait > 0)) {
        return;
    }
    if (settle->next == 0) {
        // Those that fly around and have come to rest just go on.
        for (i = 0; i < MAX_DEBRIS; i++) {
            Debris* debris = &sDebris[i];

            if (debris->isResting && (Math_Vec3f_DistXYZ(&debris->pos, &settle->pos) < settle->radius)) {
                debris->isResting = false;
                debris->velocity.x = debris->velocity.y = debris->velocity.z = 0.0f;
                debris->spin.x = debris->spin.y = 0;
                debris->checkedPos = debris->pos;
            }
        }
    }
    while (settle->next < (MAX_RUBBLE * CHUNKS)) {
        Rubble* rubble = &sRubble[settle->next / CHUNKS];
        s32 chunk = settle->next % CHUNKS;

        if ((rubble->scene != play->sceneId) || (chunk >= rubble->count) ||
            (Math_Vec3f_DistXYZ(&rubble->pos, &settle->pos) > (settle->radius + rubble->radius))) {
            settle->next += CHUNKS - chunk;
            continue;
        }
        SettleChunk(play, rubble, chunk, settle);
        settle->next++;
        if ((osGetCount() - start) > SETTLE_TIME) {
            break;
        }
    }
    if (settle->next >= (MAX_RUBBLE * CHUNKS)) {
        sSettleCount--;
        for (i = 0; i < sSettleCount; i++) {
            sSettles[i] = sSettles[i + 1];
        }
    }
}

static void DropChunks(Rubble* rubble) {
    s32 chunk;
    s32 i;

    for (chunk = 0; chunk < rubble->count; chunk++) {
        s32 step;

        if (!(rubble->falling & (1 << chunk))) {
            continue;
        }
        rubble->speed[chunk] = MIN(rubble->speed[chunk] + (s32)(2.2f * RUBBLE_SCALE), (s32)(40.0f * RUBBLE_SCALE));
        step = MIN(rubble->speed[chunk], rubble->left[chunk]);
        rubble->left[chunk] -= step;
        for (i = 0; i < 8; i++) {
            Vtx* vtx = &rubble->vtx[(chunk * 8) + i];

            vtx->v.ob[1] = MAX(vtx->v.ob[1] - step, -0x7FFF);
        }
        if (rubble->left[chunk] <= 0) {
            rubble->falling &= ~(1 << chunk);
        }
    }
}

static void UpdateRubble(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_RUBBLE; i++) {
        Rubble* rubble = &sRubble[i];

        if ((rubble->scene == play->sceneId) && (rubble->falling != 0)) {
            DropChunks(rubble);
        }
        if ((rubble->scene != play->sceneId) || (rubble->drop <= 0.0f)) {
            continue;
        }
        rubble->fall += 2.6f;
        rubble->drop -= rubble->fall;
        if (rubble->drop <= 0.0f) {
            rubble->drop = 0.0f;
            Dust(play, &rubble->pos, 200, 18);
        }
    }
}

// Taking things out of the area

static Vtx* sCache[32];
static s32 sHasMtx;
static Vec3f sMtxPos;
static Breakable* sRemoving;

static void* sRoomSegment;

static void* GetSegmentPtr(PlayState* play, u32 addr) {
    u8* segment = NULL;

    if ((addr >> 24) == 0x03) {
        segment = play->roomCtx.curRoom.segment;
    } else if ((addr >> 24) == 0x02) {
        segment = play->sceneSegment;
    }
    return (segment != NULL) ? (segment + (addr & 0xFFFFFF)) : NULL;
}

static s32 IsInside(Piece* piece, f32 x, f32 y, f32 z, f32 margin, f32 below) {
    return (x >= (piece->min.x - margin)) && (x <= (piece->max.x + margin)) && (y >= (piece->min.y - margin - below)) &&
           (y <= (piece->max.y + margin)) && (z >= (piece->min.z - margin)) && (z <= (piece->max.z + margin));
}

static s32 IsSolid(Piece* piece) {
    return (piece->type == PIECE_SOLID) || (piece->type == PIECE_POST);
}

// Bottles stand so close together that their boxes overlap.
static s32 IsOfSmall(Vtx* vtx, s32 index) {
    const SmallProp* prop = &sSmallProps[index - FIRST_SMALL];
    s32 number = ((u8*)vtx - (u8*)sRoomSegment) / (s32)sizeof(Vtx);
    s32 i;

    for (i = 0; i < prop->count; i++) {
        const u16* part = sSmallVertices[prop->first + i];

        if ((number >= part[0]) && (number <= part[1])) {
            return true;
        }
    }
    return false;
}

static s32 IsTriangleGone(u32 corners) {
    Vtx* vtx[3];
    s32 i;
    s32 k;

    vtx[0] = sCache[((corners >> 16) & 0xFF) / 2 % 32];
    vtx[1] = sCache[((corners >> 8) & 0xFF) / 2 % 32];
    vtx[2] = sCache[(corners & 0xFF) / 2 % 32];
    if ((vtx[0] == NULL) || (vtx[1] == NULL) || (vtx[2] == NULL)) {
        return false;
    }
    if ((sRemoving - sBreakables) >= FIRST_SMALL && (sRemoving < &sBreakables[ARRAY_COUNT(sBreakables)])) {
        return IsOfSmall(vtx[0], sRemoving - sBreakables);
    }
    for (i = 0; i < sRemoving->count; i++) {
        Piece* piece = &sPieces[sRemoving->first + i];

        if (sHasMtx) {
            // A pole, which always faces the camera
            if (IsSolid(piece) && IsInside(piece, sMtxPos.x, piece->min.y, sMtxPos.z, 1.0f, 0.0f) &&
                (sMtxPos.y <= piece->max.y) && (sMtxPos.y > (piece->min.y - 400.0f))) {
                return true;
            }
            continue;
        }
        for (k = 0; k < 3; k++) {
            if (!IsInside(piece, vtx[k]->v.ob[0], vtx[k]->v.ob[1], vtx[k]->v.ob[2], 0.6f, 0.0f)) {
                break;
            }
        }
        if (k == 3) {
            return true;
        }
    }
    return false;
}

// Goes through what is drawn, and makes the triangles of the broken thing disappear.
static void RemoveFromDL(PlayState* play, Gfx* gfx, s32 depth) {
    u32 half = 0;
    s32 i;

    if ((gfx == NULL) || (depth > 8)) {
        return;
    }
    for (i = 0; i < 4000; i++, gfx++) {
        u32 w0 = gfx->words.w0;
        u32 w1 = gfx->words.w1;

        switch (w0 >> 24) {
            case G_ENDDL:
                return;

            case G_DL:
                RemoveFromDL(play, GetSegmentPtr(play, w1), depth + 1);
                if ((w0 >> 16) & 1) {
                    return;
                }
                break;

            case G_RDPHALF_1:
                half = w1;
                break;

            case G_BRANCH_Z:
                // There's a simpler version for far away. Both have to go.
                RemoveFromDL(play, GetSegmentPtr(play, half), depth + 1);
                break;

            case G_MTX:
                if ((w1 >> 24) == 0x03) {
                    Mtx* mtx = GetSegmentPtr(play, w1);

                    sHasMtx = true;
                    sMtxPos.x = (s16)mtx->intPart[3][0];
                    sMtxPos.y = (s16)mtx->intPart[3][1];
                    sMtxPos.z = (s16)mtx->intPart[3][2];
                }
                break;

            case G_POPMTX:
                sHasMtx = false;
                break;

            case G_VTX: {
                Vtx* vtx = GetSegmentPtr(play, w1);
                s32 count = (w0 >> 12) & 0xFF;
                s32 first = ((w0 >> 1) & 0x7F) - count;
                s32 k;

                for (k = 0; k < count; k++) {
                    if (((first + k) >= 0) && ((first + k) < 32)) {
                        sCache[first + k] = (vtx != NULL) ? (vtx + k) : NULL;
                    }
                }
                break;
            }

            case G_TRI1:
                if (IsTriangleGone(w0)) {
                    gfx->words.w0 = w0 & 0xFF000000;
                }
                break;

            case G_TRI2:
            case G_QUAD:
                if (IsTriangleGone(w0)) {
                    gfx->words.w0 = w0 & 0xFF000000;
                }
                if (IsTriangleGone(w1)) {
                    gfx->words.w1 = 0;
                }
                break;

            default:
                break;
        }
    }
}

static void RemoveFromCollision(PlayState* play) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < header->numPolygons; i++) {
        CollisionPoly* poly = &header->polyList[i];
        Vec3s* vtx[3];

        vtx[0] = &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)];
        vtx[1] = &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)];
        vtx[2] = &header->vtxList[COLPOLY_VTX_INDEX(poly->vIC)];
        for (k = 0; k < sRemoving->count; k++) {
            Piece* piece = &sPieces[sRemoving->first + k];

            f32 margin = (piece->type == PIECE_SMALL) ? 3.0f : 11.0f;
            f32 below = (piece->type == PIECE_SMALL) ? 3.0f : 600.0f;

            if (!IsSolid(piece) && (piece->type != PIECE_SMALL)) {
                continue;
            }
            for (n = 0; n < 3; n++) {
                if (!IsInside(piece, vtx[n]->x, vtx[n]->y, vtx[n]->z, margin, below)) {
                    break;
                }
            }
            if (n == 3) {
                // Nothing touches it anymore: not people, not the camera, and not bullets.
                poly->flags_vIA |= (COLPOLY_IGNORE_CAMERA | COLPOLY_IGNORE_ENTITY | COLPOLY_IGNORE_PROJECTILES) << 13;
                break;
            }
        }
    }
}

// Bullet holes, scorch marks and blood on something that is gone
static void RemoveMarks(PlayState* play, Piece* piece, s32 isRaised) {
    f32 low = isRaised ? -5.0f : 5.0f; // What it stood on keeps its own.
    Vec3f min = { piece->min.x - 5.0f, piece->min.y + low, piece->min.z - 5.0f };
    Vec3f max = { piece->max.x + 5.0f, piece->max.y + 5.0f, piece->max.z + 5.0f };
    s32 i;
    s32 k;
    s32 n;

    Splatter_RemoveInside(&min, &max);
    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        HoleGroup* group = &sHoles[i];

        if (group->scene != play->sceneId) {
            continue;
        }
        for (k = 0; k < group->count; k++) {
            Vtx* vtx = group->vtx[0][k];

            if (IsInside(piece, group->origin.x + (vtx->v.ob[0] / HOLE_SCALE), group->origin.y + (vtx->v.ob[1] / HOLE_SCALE) - 5.0f,
                         group->origin.z + (vtx->v.ob[2] / HOLE_SCALE), 5.0f, -low)) {
                for (n = 0; n < HOLE_VERTS; n++) {
                    group->vtx[1][k][n] = vtx[0];
                    vtx[n] = vtx[0];
                }
                group->bottoms[k].size = 0.0f;
            }
        }
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        if ((sCraters[i].scene == play->sceneId) && (sCraters[i].pos.y > min.y) && (sCraters[i].pos.y < max.y) &&
            (sCraters[i].pos.x > min.x) && (sCraters[i].pos.x < max.x) && (sCraters[i].pos.z > min.z) &&
            (sCraters[i].pos.z < max.z)) {
            sCraters[i].scene = -1;
        }
    }
}

// Whether there is nothing right below it, like a roof
static s32 IsRaised(PlayState* play, Piece* piece) {
    Vec3f pos = { (piece->min.x + piece->max.x) * 0.5f, piece->min.y + 3.0f, (piece->min.z + piece->max.z) * 0.5f };
    CollisionPoly* poly;
    s32 bgId;

    return BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &pos) < (piece->min.y - 8.0f);
}

// The festival tower. More of it is built every day.
static void RemoveTower(PlayState* play) {
    Piece* piece = &sPieces[TOWER_PIECE];
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_BG].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_OBJ_TOKEI_TURRET) && (actor->update != NULL) && (actor->init == NULL)) {
            Actor_Kill(actor);
        }
    }
    // There's a chest on top of it on the last day.
    for (actor = play->actorCtx.actorLists[ACTORCAT_CHEST].first; actor != NULL; actor = actor->next) {
        if ((play->sceneId == SCENE_CLOCKTOWER) && (actor->world.pos.y > piece->min.y) && (actor->init == NULL) &&
            IsInside(piece, actor->world.pos.x, piece->min.y, actor->world.pos.z, 0.0f, 0.0f)) {
            actor->world.pos.y = MAX(actor->world.pos.y - 14.0f, piece->min.y);
        }
    }
}

static s32 IsLastNight(void) {
    return (gSaveContext.save.day >= 3) && gSaveContext.save.isNight;
}

static void UpdateTower(PlayState* play) {
    Actor* actor;
    s32 i;

    if (sTowerWait > 0) {
        sTowerWait--;
    }
    if ((play->sceneId != SCENE_CLOCKTOWER) && (play->sceneId != SCENE_TOWN)) {
        return;
    }
    if (sStates[TOWER].isBroken && sIsNewVisit && IsLastNight()) {
        // It's back when the carnival starts, because it might be needed to get up to the clock.
        sStates[TOWER].isBroken = false;
        sStates[TOWER].damage = 0.0f;
        for (i = 0; i < MAX_RUBBLE; i++) {
            if (sRubble[i].owner == TOWER) {
                sRubble[i].scene = -1;
            }
        }
    }
    if (sStates[TOWER].isBroken || sStates[TOWER].isRemoved) {
        // Also what is added to it the next day
        RemoveTower(play);
        return;
    }
    sPieces[TOWER_PIECE].max.y = sPieces[TOWER_PIECE].min.y;
    for (actor = play->actorCtx.actorLists[ACTORCAT_BG].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_OBJ_TOKEI_TURRET) && (actor->update != NULL) && ((actor->params & 3) < 2)) {
            sPieces[TOWER_PIECE].max.y = MAX(sPieces[TOWER_PIECE].max.y, (s16)actor->world.pos.y + 80);
        }
    }
}

// The flames on the poles
static void RemoveFlames(PlayState* play, s32 index) {
    Actor* actor;
    s32 i;

    for (i = 0; i < sBreakables[index].count; i++) {
        Piece* piece = &sPieces[sBreakables[index].first + i];

        if (piece->type != PIECE_POST) {
            continue;
        }
        for (actor = play->actorCtx.actorLists[ACTORCAT_ITEMACTION].first; actor != NULL; actor = actor->next) {
            if ((actor->id == ACTOR_EN_LIGHT) && (actor->update != NULL) && (actor->init == NULL) &&
                IsInside(piece, actor->world.pos.x, piece->min.y, actor->world.pos.z, 20.0f, 0.0f)) {
                Actor_Kill(actor);
            }
        }
    }
}

// The same as what RemoveFromDL and RemoveFromCollision look for
static s32 IsOfRemoved(const Vec3f pos[3], s32 isCollision) {
    s32 i;
    s32 k;

    for (i = 0; i < sRemoving->count; i++) {
        Piece* piece = &sPieces[sRemoving->first + i];

        if (isCollision && !IsSolid(piece)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            if (!IsInside(piece, pos[k].x, pos[k].y, pos[k].z, isCollision ? 11.0f : 0.6f, isCollision ? 600.0f : 0.0f)) {
                break;
            }
        }
        if (k == 3) {
            return true;
        }
    }
    return false;
}

static void RemoveFromArea(PlayState* play, Breakable* breakable) {
    RoomShape* shape = play->roomCtx.curRoom.roomShape;
    s32 i;

    sRemoving = breakable;
    if (Carve_HasCut(play, IsOfRemoved)) {
        // Everything has to be done again without it.
        Carve_Suspend(play);
    }
    bzero(sCache, sizeof(sCache));
    sHasMtx = false;
    sRoomSegment = play->roomCtx.curRoom.segment;
    if (shape->base.type == ROOM_SHAPE_TYPE_CULLABLE) {
        RoomShapeCullableEntry* entries = Lib_SegmentedToVirtual(shape->cullable.entries);

        for (i = 0; i < shape->cullable.numEntries; i++) {
            RemoveFromDL(play, GetSegmentPtr(play, (u32)entries[i].opa), 0);
            RemoveFromDL(play, GetSegmentPtr(play, (u32)entries[i].xlu), 0);
        }
    } else if (shape->base.type == ROOM_SHAPE_TYPE_NORMAL) {
        RoomShapeDListsEntry* entries = Lib_SegmentedToVirtual(shape->normal.entries);

        for (i = 0; i < shape->normal.numEntries; i++) {
            RemoveFromDL(play, GetSegmentPtr(play, (u32)entries[i].opa), 0);
            RemoveFromDL(play, GetSegmentPtr(play, (u32)entries[i].xlu), 0);
        }
    }
    RemoveFromCollision(play);
    Surface_Forget();
    for (i = 0; i < breakable->count; i++) {
        Piece* piece = &sPieces[breakable->first + i];
        Vec3f center = { (piece->min.x + piece->max.x) * 0.5f, (piece->min.y + piece->max.y) * 0.5f, (piece->min.z + piece->max.z) * 0.5f };
        Vec3f corner = { piece->max.x, piece->max.y, piece->max.z };

        Splatter_CheckStains(&center, Math_Vec3f_DistXYZ(&center, &corner) + 15.0f);
    }
}

static s32 IsTowerRope(s32 piece) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sTowerRopes); i++) {
        if (sTowerRopes[i] == piece) {
            return true;
        }
    }
    return false;
}

static void Remove(PlayState* play, s32 index) {
    s32 i;

    sStates[index].isRemoved = true;
    if (index != TOWER) {
        RemoveFromArea(play, &sBreakables[index]);
        return;
    }
    RemoveTower(play);
    if (sBreakables[index].scene != play->sceneId) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sTowerRopes); i++) {
        static Breakable sRope;

        sRope = sBreakables[index];
        sRope.first = sTowerRopes[i];
        sRope.count = 1;
        RemoveFromArea(play, &sRope);
    }
}

static void Shatter(PlayState* play, Vec3f* min, Vec3f* max, s32 material, Vec3f* from, f32 force) {
    f32 volume = (max->x - min->x) + (max->y - min->y) + (max->z - min->z);
    s32 count = CLAMP((s32)(volume * 0.05f), 2, 16) * sLevel->count;
    s32 i;

    for (i = 0; i < MAX(count, 2); i++) {
        Vec3f pos;
        Vec3f velocity;
        f32 length;

        pos.x = RandRange(min->x, max->x);
        pos.y = RandRange(min->y, max->y) + 2.0f;
        pos.z = RandRange(min->z, max->z);
        velocity.x = pos.x - from->x;
        velocity.y = 0.0f;
        velocity.z = pos.z - from->z;
        length = MAX(sqrtf(SQ(velocity.x) + SQ(velocity.z)), 1.0f);
        velocity.x = (velocity.x / length * force * RandRange(0.3f, 1.0f)) + Rand_CenteredFloat(5.0f);
        velocity.z = (velocity.z / length * force * RandRange(0.3f, 1.0f)) + Rand_CenteredFloat(5.0f);
        velocity.y = RandRange(2.0f, 5.0f + force);
        AddDebris(&pos, &velocity, material, CLAMP(volume * 0.045f, 4.0f, 15.0f), 160 + (s32)(Rand_ZeroOne() * 120.0f), false);
        if ((i & 3) == 0) {
            Dust(play, &pos, 160, 16);
        }
    }
}

// Pieces in the color of what it was, and as large as its own sides: at first they still have its shape, and then it flies apart.
static void ShatterSmall(PlayState* play, s32 index, Vec3f* from, f32 force) {
    static u32 sFrame;
    static s32 sSounds;
    Breakable* breakable = &sBreakables[index];
    Piece* piece = &sPieces[breakable->first];
    const Color_RGB8* color = &sSmallProps[index - FIRST_SMALL].color;
    s32 material = breakable->material;
    s32 isGlass = material == MATERIAL_GLASS;
    s32 isBrittle = isGlass || (material == MATERIAL_PORCELAIN);
    f32 halfX = (piece->max.x - piece->min.x) * 0.5f;
    f32 halfZ = (piece->max.z - piece->min.z) * 0.5f;
    f32 height = piece->max.y - piece->min.y;
    f32 width = halfX + halfZ;
    f32 size = (width * 2.0f) + height;
    f32 part = MIN(sLevel->count, 1.0f);
    s32 count = CLAMP((s32)(size * 0.2f), 9, 22) * part;
    Vec3f center;
    Vec3f away;
    f32 length;
    s32 i;

    // An explosion can break a whole shelf at once.
    if (sFrame != play->gameplayFrames) {
        sFrame = play->gameplayFrames;
        sSounds = 0;
    }
    sSounds++;
    if (sSounds > 4) {
        count = MAX(count / 2, 4);
    }

    center.x = (piece->min.x + piece->max.x) * 0.5f;
    center.y = (piece->min.y + piece->max.y) * 0.5f;
    center.z = (piece->min.z + piece->max.z) * 0.5f;
    // Mostly back to where the hit came from, because behind it there usually is a wall
    away.x = from->x - center.x;
    away.z = from->z - center.z;
    length = MAX(sqrtf(SQ(away.x) + SQ(away.z)), 1.0f);
    away.x /= length;
    away.z /= length;
    force = MIN(force, 14.0f);

    for (i = 0; i < count; i++) {
        s16 angle = (i * (0x10000 / MAX(count, 1)) * 3) + (s16)Rand_CenteredFloat(0x1800);
        f32 up = Rand_ZeroOne();
        f32 toUs = RandRange(0.5f, 4.5f);
        f32 out = RandRange(1.0f, 4.0f) + (force * RandRange(0.1f, 0.4f));
        Color_RGB8 shade = *color;
        f32 light = RandRange(0.85f, 1.35f);
        Vec3f pos;
        Vec3f velocity;
        Debris* debris;

        shade.r = MIN(shade.r * light, 255.0f);
        shade.g = MIN(shade.g * light, 255.0f);
        shade.b = MIN(shade.b * light, 255.0f);
        pos.x = center.x + (Math_SinS(angle) * halfX * 0.8f);
        pos.y = piece->min.y + (height * up);
        pos.z = center.z + (Math_CosS(angle) * halfZ * 0.8f);
        velocity.x = (Math_SinS(angle) * out) + (away.x * toUs);
        velocity.y = RandRange(0.5f, 3.5f) + (up * 3.0f) + (force * 0.25f);
        velocity.z = (Math_CosS(angle) * out) + (away.z * toUs);
        sTint = (Rand_ZeroOne() < 0.88f) ? &shade : NULL;
        debris = AddDebris(&pos, &velocity, material, CLAMP(size * 0.05f, 2.5f, 9.0f), 500 + (s32)(Rand_ZeroOne() * 400.0f), false);
        sTint = NULL;
        if (debris == NULL) {
            break;
        }
        if (isBrittle) {
            debris->shape = DEBRIS_SHARD;
            debris->gloss = isGlass ? 230 : 130;
            debris->size.x = CLAMP(width * RandRange(0.2f, 0.42f), 1.8f, 11.0f);
            debris->size.y = debris->size.x * 0.6f;
            debris->size.z = CLAMP(height * RandRange(0.1f, 0.26f), 1.8f, 12.0f);
            // Standing up, with its outside to the outside
            debris->rot.x = 0x4000;
            debris->rot.y = angle;
            debris->spin.x = (s16)(((i & 1) ? 1 : -1) * RandRange(0x700, 0x1C00));
        } else if (material == MATERIAL_WOOD) {
            debris->size.z = CLAMP(MAX(MAX(halfX, halfZ) * 2.0f, height) * RandRange(0.15f, 0.36f), 3.0f, 17.0f);
        }
    }

    // Splinters, which are gone in a moment
    count = CLAMP((s32)(size * 0.16f), 8, 16) * part;
    for (i = 0; (i < count) && (sSounds <= 6); i++) {
        s16 angle = (s16)Rand_CenteredFloat(65000.0f);
        f32 out = RandRange(2.0f, 7.0f + (force * 0.3f));
        Vec3f pos = center;
        Vec3f velocity = { (Math_SinS(angle) * out) + (away.x * 2.0f), RandRange(1.0f, 9.0f),
                           (Math_CosS(angle) * out) + (away.z * 2.0f) };
        Debris* debris;

        pos.y += Rand_CenteredFloat(height * 0.8f);
        debris = AddDebris(&pos, &velocity, material, RandRange(0.8f, 1.7f), 14 + (s32)(Rand_ZeroOne() * 12.0f), true);
        if ((debris != NULL) && isBrittle) {
            debris->shape = DEBRIS_SHARD;
            debris->gloss = 255;
        }
    }

    for (i = 0; (i < (isBrittle ? 1 : 3)) && (sSounds <= 4); i++) {
        Vec3f pos = { center.x + Rand_CenteredFloat(width), center.y + Rand_CenteredFloat(height * 0.6f),
                      center.z + Rand_CenteredFloat(width) };

        Dust(play, &pos, isBrittle ? 70 : 130, isBrittle ? 8 : 14);
    }
    if (sSounds <= 3) {
        SoundSource_PlaySfxAtFixedWorldPos(play, &center, 30, sMaterials[material].sfx);
        if (material == MATERIAL_PORCELAIN) {
            SoundSource_PlaySfxAtFixedWorldPos(play, &center, 30, NA_SE_EV_GLASSBROKEN_IMPACT);
        }
    }
}

static void Break(PlayState* play, s32 index, Vec3f* from, f32 force) {
    Breakable* breakable = &sBreakables[index];
    Vec3f center = { 0.0f, 0.0f, 0.0f };
    s32 i;

    sStates[index].isBroken = true;
    sStates[index].time = Respawn_GetTime();
    sStates[index].known = Link_GetKnown();
    if (Link_CanSend()) {
        u32 words[5];

        words[0] = index;
        words[1] = Link_Word(from->x);
        words[2] = Link_Word(from->y);
        words[3] = Link_Word(from->z);
        words[4] = Link_Word(force);
        Link_Send(LINK_BREAK, words, 5);
    }
    Remove(play, index);
    if (index >= FIRST_SMALL) {
        RemoveMarks(play, &sPieces[breakable->first], IsRaised(play, &sPieces[breakable->first]));
        ShatterSmall(play, index, from, force);
        return;
    }
    for (i = 0; i < breakable->count; i++) {
        Piece* piece = &sPieces[breakable->first + i];
        Vec3f min;
        Vec3f max;
        Vec3f middle;

        if (sStates[TOWER].isBroken && IsTowerRope(breakable->first + i)) {
            continue; // Already fell down together with the tower
        }
        RemoveMarks(play, piece, IsRaised(play, piece));
        Math_Vec3s_ToVec3f(&min, &piece->min);
        Math_Vec3s_ToVec3f(&max, &piece->max);
        Shatter(play, &min, &max,
                ((piece->type == PIECE_ROPE) || (piece->type == PIECE_TIED)) ? MATERIAL_CLOTH
                : (piece->type == PIECE_POST)                                ? MATERIAL_WOOD
                                                                             : breakable->material,
                from, force);
        AddRubble(play, index, &min, &max, piece->type, breakable->material, from);
        middle.x = (min.x + max.x) * 0.5f;
        middle.y = (min.y + max.y) * 0.5f;
        middle.z = (min.z + max.z) * 0.5f;
        AddSettle(&middle, (Math_Vec3f_DistXYZ(&min, &max) * 0.5f) + 30.0f, SETTLE_WAIT);
        if (i == 0) {
            center.x = (min.x + max.x) * 0.5f;
            center.y = (min.y + max.y) * 0.5f;
            center.z = (min.z + max.z) * 0.5f;
        }
    }
    SoundSource_PlaySfxAtFixedWorldPos(play, &center, 40, sMaterials[breakable->material].sfx);
    if (index == TOWER) {
        for (i = 0; i < ARRAY_COUNT(sTowerRopes); i++) {
            Piece* piece = &sPieces[sTowerRopes[i]];
            Vec3f min;
            Vec3f max;

            // The first three things in the list are the stalls that they are tied to.
            if (sStates[i].isBroken) {
                continue;
            }
            Math_Vec3s_ToVec3f(&min, &piece->min);
            Math_Vec3s_ToVec3f(&max, &piece->max);
            Shatter(play, &min, &max, MATERIAL_CLOTH, from, force);
            AddRubble(play, index, &min, &max, piece->type, breakable->material, from);
        }
        for (i = 0; i < 14; i++) {
            Vec3f pos = { center.x + Rand_CenteredFloat(180.0f), RandRange(5.0f, center.y), center.z + Rand_CenteredFloat(180.0f) };

            Dust(play, &pos, 450, 30);
        }
        SoundSource_PlaySfxAtFixedWorldPos(play, &center, 60, NA_SE_EV_ROCK_BROKEN);
        Actor_RequestQuake(play, 9, 24);
    }
}

static s32 IsInRoom(PlayState* play, s32 index) {
    return (index < FIRST_SMALL) || (sSmallProps[index - FIRST_SMALL].room == play->roomCtx.curRoom.num);
}

static s32 IsHere(PlayState* play, s32 index) {
    if ((index == TOWER) && (sPieces[TOWER_PIECE].max.y <= sPieces[TOWER_PIECE].min.y)) {
        return false;
    }
    return (sBreakables[index].scene == play->sceneId) && IsInRoom(play, index) && !sStates[index].isRemoved && !sStates[index].isBroken;
}

static void Damage(PlayState* play, s32 index, f32 damage, Vec3f* pos, Vec3f* from, f32 force) {
    Breakable* breakable = &sBreakables[index];
    s32 i;

    if ((index == TOWER) && (damage > 35.0f)) {
        // Too big for one explosion
        if (sTowerWait > 0) {
            return;
        }
        sTowerWait = 15;
        damage = 35.0f;
        for (i = 0; i < 8; i++) {
            Vec3f at = { RandRange(sPieces[TOWER_PIECE].min.x, sPieces[TOWER_PIECE].max.x),
                         RandRange(pos->y, sPieces[TOWER_PIECE].max.y),
                         RandRange(sPieces[TOWER_PIECE].min.z, sPieces[TOWER_PIECE].max.z) };
            Vec3f velocity = { Rand_CenteredFloat(14.0f), RandRange(0.0f, 9.0f), Rand_CenteredFloat(14.0f) };

            AddDebris(&at, &velocity, MATERIAL_WOOD, RandRange(8.0f, 15.0f), 200, false);
            Dust(play, &at, 200, 18);
        }
    }
    sStates[index].damage += damage;
    sStates[index].time = Respawn_GetTime();
    if (sStates[index].damage >= breakable->health) {
        Break(play, index, from, force);
        return;
    }
    for (i = 0; i < 2; i++) {
        Vec3f velocity;

        velocity.x = Rand_CenteredFloat(7.0f);
        velocity.y = RandRange(1.0f, 6.0f);
        velocity.z = Rand_CenteredFloat(7.0f);
        AddDebris(pos, &velocity, breakable->material, RandRange(1.5f, 3.5f), 18, true);
    }
}

// Trees fall over

static void Tree_Update(Actor* thisx, PlayState* play);

static s32 IsTree(Actor* actor) {
    return (actor->id == ACTOR_OBJ_TREE) || (actor->id == ACTOR_EN_WOOD02) || (actor->id == ACTOR_EN_SNOWWD) ||
           (actor->id == ACTOR_OBJ_YASI);
}

static FallenTree* GetTree(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_TREES; i++) {
        if (sTrees[i].actor == actor) {
            return &sTrees[i];
        }
    }
    return NULL;
}

static s16 GetTreeYaw(Actor* actor, s32 side) {
    return actor->shape.rot.y + (s16)(side * 0x4000);
}

static void PoseTree(FallenTree* tree) {
    Actor* actor = tree->actor;
    s16 yaw = GetTreeYaw(actor, tree->side);
    f32 out = Math_SinS(tree->angle);

    // Next to what is left of it
    actor->world.pos.x = tree->pos.x + (Math_SinS(yaw) * out * 14.0f);
    actor->world.pos.y = tree->pos.y + (out * 9.0f);
    actor->world.pos.z = tree->pos.z + (Math_CosS(yaw) * out * 14.0f);
    if (actor->id == ACTOR_OBJ_YASI) {
        actor->home.rot.y = yaw; // That one can bend in every direction by itself.
        actor->shape.rot.x = tree->angle;
        return;
    }
    actor->shape.rot.x = (tree->side == 0) ? tree->angle : ((tree->side == 2) ? -tree->angle : 0);
    actor->shape.rot.z = (tree->side == 1) ? -tree->angle : ((tree->side == 3) ? tree->angle : 0);
}

// Leaves, and dust from the ground
static void ShakeLeaves(PlayState* play, FallenTree* tree, s32 count, s32 hasDust) {
    s16 yaw = GetTreeYaw(tree->actor, tree->side);
    s32 i;

    for (i = 0; i < count; i++) {
        f32 along = tree->length * RandRange(0.3f, 0.95f);
        f32 out = along * Math_SinS(tree->angle);
        Vec3f pos = tree->pos;
        Vec3f velocity;

        pos.x += (Math_SinS(yaw) * out) + Rand_CenteredFloat(50.0f);
        pos.y += (along * Math_CosS(tree->angle)) + RandRange(8.0f, 40.0f);
        pos.z += (Math_CosS(yaw) * out) + Rand_CenteredFloat(50.0f);
        velocity.x = Rand_CenteredFloat(7.0f);
        velocity.y = RandRange(0.0f, 7.0f);
        velocity.z = Rand_CenteredFloat(7.0f);
        if (TreeFire_HasLeaves(tree->actor)) {
            AddDebris(&pos, &velocity, MATERIAL_PLANT, RandRange(3.0f, 7.0f), 60 + (s32)(Rand_ZeroOne() * 60.0f), false);
        }
        if (hasDust && ((i % 2) == 0)) {
            Dust(play, &pos, 300, 20);
        }
    }
}

static void Tree_Update(Actor* thisx, PlayState* play) {
    FallenTree* tree = GetTree(thisx);

    if (tree == NULL) {
        return;
    }
    if (thisx->id == ACTOR_EN_WOOD02) {
        // Some of them take care of others around them, from where they stood.
        thisx->world.pos = tree->pos;
        tree->update(thisx, play);
        if (thisx->update == NULL) {
            tree->actor = NULL;
            return;
        }
    }
    if (!tree->isDown) {
        s32 angle;

        tree->speed += (s16)(25.0f + (Math_SinS(tree->angle) * 150.0f));
        angle = tree->angle + tree->speed;
        if (angle >= tree->endAngle) {
            angle = tree->endAngle;
            if (!tree->hasHit) {
                tree->hasHit = true;
                ShakeLeaves(play, tree, 14 * sLevel->count, true);
                SoundSource_PlaySfxAtFixedWorldPos(play, &thisx->world.pos, 40, NA_SE_EV_LOG_BOUND);
                Actor_RequestQuakeAndRumble(thisx, play, 4, 8);
            }
            if (tree->speed > 500) {
                tree->speed = -(tree->speed / 5);
            } else {
                tree->isDown = true;
            }
        }
        tree->angle = angle;
    }
    PoseTree(tree);
}

// The leaves of this one turn along with it twice.
static void Tree_Draw(Actor* thisx, PlayState* play) {
    FallenTree* tree = GetTree(thisx);
    s16 x = thisx->shape.rot.x;
    s16 z = thisx->shape.rot.z;

    if (tree != NULL) {
        thisx->shape.rot.x = thisx->shape.rot.z = 0;
        tree->draw(thisx, play);
        thisx->shape.rot.x = x;
        thisx->shape.rot.z = z;
    }
}

static void SetTreeCollision(PlayState* play, Actor* actor, s32 isOn) {
    if ((actor->id == ACTOR_OBJ_TREE) || (actor->id == ACTOR_OBJ_YASI)) {
        s32 bgId = ((DynaPolyActor*)actor)->bgId;

        // The large ones have none.
        if ((bgId >= 0) && (bgId < BG_ACTOR_MAX) && (play->colCtx.dyna.bgActors[bgId].actor == actor)) {
            if (isOn) {
                DynaPoly_EnableCollision(play, &play->colCtx.dyna, bgId);
            } else {
                DynaPoly_DisableCollision(play, &play->colCtx.dyna, bgId);
            }
        }
    } else if (actor->id == ACTOR_EN_WOOD02) {
        ((EnWood02*)actor)->collider.dim.radius = isOn ? 18 : 0;
        ((EnWood02*)actor)->collider.dim.height = isOn ? 60 : 0;
    }
}

static s32 GetTreeLength(Actor* actor) {
    switch (actor->id) {
        case ACTOR_OBJ_TREE:
            return OBJTREE_ISLARGE(actor) ? 240 : 160;
        case ACTOR_OBJ_YASI:
            return 280;
        case ACTOR_EN_WOOD02:
            return 190.0f * actor->scale.y;
        default:
            return 190;
    }
}

s32 Destruction_GetTreeLength(Actor* actor) {
    if (!IsTree(actor) || ((actor->id == ACTOR_EN_WOOD02) && ((actor->params & 0xFF) > WOOD_TREE_KAKARIKO_ADULT))) {
        return 0; // Something else, or a bush
    }
    return GetTreeLength(actor);
}

static FallenTree* FellTree(PlayState* play, Actor* actor, s32 side, s32 endAngle, s32 isDown) {
    FallenTree* tree = GetTree(NULL);

    if (tree == NULL) {
        return NULL;
    }
    bzero(tree, sizeof(FallenTree));
    tree->actor = actor;
    tree->update = actor->update;
    tree->draw = actor->draw;
    tree->pos = actor->world.pos;
    tree->side = side;
    tree->endAngle = endAngle;
    tree->angle = isDown ? endAngle : 0x180;
    tree->length = GetTreeLength(actor);
    tree->isDown = tree->hasHit = isDown;
    tree->isThere = true;
    actor->update = Tree_Update;
    if (actor->id == ACTOR_OBJ_TREE) {
        actor->draw = Tree_Draw;
    }
    SetTreeCollision(play, actor, false);
    PoseTree(tree);
    return tree;
}

// Finds a way where nothing stands in the way, starting with the one it is pushed to.
static s32 FindTreeSide(PlayState* play, Actor* actor, Vec3f* from, s32* endAngle) {
    static s8 sOrder[4] = { 0, 1, 3, 2 };
    s32 first = ((u16)(s16)(Math_Atan2S(actor->world.pos.x - from->x, actor->world.pos.z - from->z) - actor->shape.rot.y +
                            0x2000) >> 14) & 3;
    f32 length = GetTreeLength(actor);
    f32 best = -1.0f;
    s32 bestSide = first;
    s32 i;

    for (i = 0; i < 4; i++) {
        s32 side = (first + sOrder[i]) & 3;
        s16 yaw = GetTreeYaw(actor, side);
        Vec3f start = actor->world.pos;
        Vec3f end;
        Vec3f hit;
        CollisionPoly* poly;
        s32 bgId;
        f32 dist = length;

        start.x += Math_SinS(yaw) * 20.0f;
        start.y += 50.0f;
        start.z += Math_CosS(yaw) * 20.0f;
        end = start;
        end.x += Math_SinS(yaw) * length;
        end.z += Math_CosS(yaw) * length;
        if (BgCheck_EntityLineTest1(&play->colCtx, &start, &end, &hit, &poly, true, false, false, true, &bgId)) {
            dist = Math_Vec3f_DistXZ(&start, &hit);
        }
        if (dist > (best + 1.0f)) {
            best = dist;
            bestSide = side;
        }
        if (dist >= length * 0.95f) {
            break;
        }
    }
    if (best < (length * 0.95f)) {
        // Leans against it
        *endAngle = Math_Atan2S(best + 20.0f, sqrtf(SQ(length) - SQ(MIN(best + 20.0f, length))));
        *endAngle = CLAMP(*endAngle, 0x800, 0x4000);
    } else {
        s16 yaw = GetTreeYaw(actor, bestSide);
        Vec3f tip = actor->world.pos;
        CollisionPoly* poly;
        s32 bgId;
        f32 floorY;

        // Along the slope
        tip.x += Math_SinS(yaw) * length * 0.7f;
        tip.y += 100.0f;
        tip.z += Math_CosS(yaw) * length * 0.7f;
        floorY = BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &tip);
        *endAngle = 0x4000 + CLAMP((s32)Math_Atan2S(actor->world.pos.y - floorY, length * 0.7f), -0x1000, 0x1200);
    }
    return bestSide;
}

static void BreakTree(PlayState* play, Actor* actor, Vec3f* from, GoneActor* gone) {
    s32 endAngle;
    s32 side = FindTreeSide(play, actor, from, &endAngle);
    FallenTree* tree;
    Vec3f pos = actor->world.pos;
    s32 count = (s32)(14.0f * sLevel->count);
    s32 i;

    gone->side = side;
    gone->endAngle = endAngle;
    AddStump(play, -1, pos.x, pos.y, pos.z, (actor->id == ACTOR_OBJ_YASI) ? 7.0f : 9.0f, 17.0f, MATERIAL_WOOD);
    for (i = 0; i < count; i++) {
        Vec3f at = pos;
        Vec3f velocity;

        at.x += Rand_CenteredFloat(18.0f);
        at.y += RandRange(6.0f, 36.0f);
        at.z += Rand_CenteredFloat(18.0f);
        velocity.x = ((pos.x - from->x) * 0.03f) + Rand_CenteredFloat(10.0f);
        velocity.y = RandRange(2.0f, 10.0f);
        velocity.z = ((pos.z - from->z) * 0.03f) + Rand_CenteredFloat(10.0f);
        velocity.x = CLAMP(velocity.x, -12.0f, 12.0f);
        velocity.z = CLAMP(velocity.z, -12.0f, 12.0f);
        AddDebris(&at, &velocity, MATERIAL_WOOD, RandRange(2.5f, 7.0f), 100 + (s32)(Rand_ZeroOne() * 100.0f), false);
    }
    Dust(play, &pos, 350, 20);
    SoundSource_PlaySfxAtFixedWorldPos(play, &pos, 40, NA_SE_EV_WOODBOX_BREAK);
    SoundSource_PlaySfxAtFixedWorldPos(play, &pos, 40, NA_SE_EV_TREE_SWING);
    tree = FellTree(play, actor, side, endAngle, false);
    if (tree != NULL) {
        ShakeLeaves(play, tree, 8 * sLevel->count, false);
    }
}

// Forgets the ones the game took away.
static void CheckTrees(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_TREES; i++) {
        sTrees[i].isThere = false;
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        if (actor->update == Tree_Update) {
            FallenTree* tree = GetTree(actor);

            if (tree != NULL) {
                tree->isThere = true;
            }
        }
    }
    for (i = 0; i < MAX_TREES; i++) {
        if (!sTrees[i].isThere) {
            sTrees[i].actor = NULL;
        }
    }
}

// Back to how it was, when the setting is turned off
static void RaiseTrees(PlayState* play) {
    s32 i;

    CheckTrees(play);
    for (i = 0; i < MAX_TREES; i++) {
        FallenTree* tree = &sTrees[i];
        Actor* actor = tree->actor;

        if (actor != NULL) {
            tree->angle = 0;
            PoseTree(tree);
            if (actor->id == ACTOR_OBJ_YASI) {
                actor->home.rot.y = 0;
            }
            actor->update = tree->update;
            actor->draw = tree->draw;
            SetTreeCollision(play, actor, true);
            tree->actor = NULL;
        }
    }
}

static s32 GetActorInfo(PlayState* play, Actor* actor) {
    s32 i;

    if (actor->update == Tree_Update) {
        return -1; // Lies there already
    }
    if (((actor->id == ACTOR_EN_WOOD02) || (actor->id == ACTOR_EN_SNOWWD) || (actor->id == ACTOR_OBJ_YASI)) &&
        (!Carve_IsEnabled() || ((actor->id == ACTOR_EN_WOOD02) && ((actor->params & 0xFF) > WOOD_TREE_KAKARIKO_ADULT)))) {
        return -1; // Bushes and leaves, and the one someone hangs in
    }

    // In temples torches are a part of puzzles. In the town they are only there to look at.
    if ((actor->id == ACTOR_OBJ_SYOKUDAI) &&
        (((play->sceneId != SCENE_CLOCKTOWER) && (play->sceneId != SCENE_ICHIBA) && (play->sceneId != SCENE_TOWN) &&
          (play->sceneId != SCENE_BACKTOWN)) ||
         ((actor->params & 0x7F) != 0x7F) || ((actor->params & 0x780) != 0))) {
        return -1;
    }

    for (i = 0; i < ARRAY_COUNT(sBreakableActors); i++) {
        if ((actor->id == sBreakableActors[i].id) && (actor->update != NULL) && (actor->draw != NULL) &&
            (actor->init == NULL)) {
            return i;
        }
    }
    return -1;
}

static void Gone_Update(Actor* thisx, PlayState* play) {
}

static void HideActor(PlayState* play, Actor* actor) {
    if (actor->id == ACTOR_OBJ_SYOKUDAI) {
        Actor_Kill(actor); // With its light
        return;
    }
    // Only hidden: the postman still wants to find his postbox.
    if (actor->id == ACTOR_OBJ_TREE) {
        SetTreeCollision(play, actor, false);
    }
    actor->update = Gone_Update;
    actor->draw = NULL;
    actor->flags &= ~(ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_TALK_OFFER_AUTO_ACCEPTED);
    actor->shape.shadowDraw = NULL;
}

static void HideGone(PlayState* play) {
    Actor* actor;
    s32 i;
    s32 canFall = Carve_IsEnabled();

    if (!canFall) {
        RaiseTrees(play);
    }
    CheckTrees(play);
    for (i = 0; i < MAX_GONE; i++) {
        if ((sGone[i].scene != play->sceneId) || ((sGone[i].side >= 0) && !canFall)) {
            continue;
        }
        for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
            if ((actor->id == sGone[i].id) && (GetActorInfo(play, actor) >= 0) &&
                (Math_Vec3f_DistXYZ(&actor->home.pos, &sGone[i].pos) < 5.0f)) {
                if (sGone[i].side >= 0) {
                    FellTree(play, actor, sGone[i].side, sGone[i].endAngle, true);
                } else {
                    HideActor(play, actor);
                }
            }
        }
    }
}

static void DamageActor(PlayState* play, Actor* actor, f32 damage, Vec3f* from, f32 force) {
    s32 info = GetActorInfo(play, actor);
    ActorDamage* entry = NULL;
    GoneActor* gone;
    Vec3f min;
    Vec3f max;
    s32 i;

    // Not in the middle of putting a letter in it
    if ((info < 0) || (GET_PLAYER(play)->talkActor == actor) || (Message_GetState(&play->msgCtx) != TEXT_STATE_NONE)) {
        return;
    }
    for (i = 0; i < MAX_ACTOR_DAMAGE; i++) {
        if (sActorDamage[i].actor == actor) {
            entry = &sActorDamage[i];
        }
    }
    if (entry == NULL) {
        entry = &sActorDamage[sNextActorDamage];
        sNextActorDamage = (sNextActorDamage + 1) % MAX_ACTOR_DAMAGE;
        entry->actor = actor;
        entry->damage = 0.0f;
    }
    entry->damage += damage;
    if (entry->damage < sBreakableActors[info].health) {
        return;
    }
    entry->actor = NULL;
    sGone[sNextGone].scene = play->sceneId;
    sGone[sNextGone].id = actor->id;
    sGone[sNextGone].time = Respawn_GetTime();
    sGone[sNextGone].pos = actor->home.pos;
    sGone[sNextGone].side = -1;
    sGone[sNextGone].known = Link_GetKnown();
    gone = &sGone[sNextGone];
    sNextGone = (sNextGone + 1) % MAX_GONE;
    if (IsTree(actor) && Carve_IsEnabled()) {
        BreakTree(play, actor, from, gone);
        return;
    }
    HideActor(play, actor);
    min.x = actor->world.pos.x - sBreakableActors[info].radius;
    min.y = actor->world.pos.y;
    min.z = actor->world.pos.z - sBreakableActors[info].radius;
    max.x = actor->world.pos.x + sBreakableActors[info].radius;
    max.y = actor->world.pos.y + sBreakableActors[info].height;
    max.z = actor->world.pos.z + sBreakableActors[info].radius;
    Shatter(play, &min, &max, sBreakableActors[info].material, from, force);
    if (actor->id == ACTOR_OBJ_TREE) {
        AddPile(play, -1, &min, &max, MATERIAL_PLANT, 12, 13.0f, 8.0f, from);
        min.y += 60.0f;
        Shatter(play, &min, &max, MATERIAL_PLANT, from, force);
        min.y -= 60.0f;
    }
    if (actor->id == ACTOR_EN_PST) {
        AddPile(play, -1, &min, &max, MATERIAL_METAL, 12, 15.0f, 8.0f, from);
        AddStump(play, -1, actor->world.pos.x, min.y, actor->world.pos.z, 4.0f, 16.0f, MATERIAL_WOOD);
    } else {
        AddRubble(play, -1, &min, &max, PIECE_POST, MATERIAL_WOOD, from);
    }
    SoundSource_PlaySfxAtFixedWorldPos(play, &actor->world.pos, 40, sMaterials[sBreakableActors[info].material].sfx);
}

// Where a line enters a box, or -1
#define SHELF_DEPTH 24.0f

static f32 HitBox(Vec3f* from, Vec3f* dir, Vec3f* min, Vec3f* max) {
    f32 near = 0.0f;
    f32 far = 100000.0f;
    s32 i;

    for (i = 0; i < 3; i++) {
        f32 start = (&from->x)[i];
        f32 step = (&dir->x)[i];
        f32 low = (&min->x)[i];
        f32 high = (&max->x)[i];

        if (fabsf(step) < 0.0001f) {
            if ((start < low) || (start > high)) {
                return -1.0f;
            }
        } else {
            f32 a = (low - start) / step;
            f32 b = (high - start) / step;

            near = MAX(near, MIN(a, b));
            far = MIN(far, MAX(a, b));
        }
    }
    return (near <= far) ? near : -1.0f;
}

// Returns whether something breakable stopped a bullet. dist is how far it got before that.
s32 Destruction_Trace(PlayState* play, Vec3f* from, Vec3f* dir, f32* dist, s32 isWall) {
    s32 best = -1;
    Actor* bestActor = NULL;
    Vec3f pos;
    f32 bestDist = *dist + (isWall ? 4.0f : 0.0f);
    Actor* actor;
    s32 i;
    s32 k;

    if (!Destruction_IsEnabled()) {
        return false;
    }
    pos.x = from->x + (dir->x * *dist);
    pos.y = from->y + (dir->y * *dist);
    pos.z = from->z + (dir->z * *dist);
    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        if (!IsHere(play, i)) {
            continue;
        }
        for (k = 0; k < sBreakables[i].count; k++) {
            Piece* piece = &sPieces[sBreakables[i].first + k];

            if (IsSolid(piece) || (piece->type == PIECE_TOWER)) {
                if (isWall && (best < 0) && IsInside(piece, pos.x, pos.y, pos.z, 11.0f, 0.0f)) {
                    best = i;
                }
            } else if ((piece->type == PIECE_LOOSE) || (piece->type == PIECE_SMALL)) {
                Vec3f min = { piece->min.x - 2.0f, piece->min.y, piece->min.z - 2.0f };
                Vec3f max = { piece->max.x + 2.0f, piece->max.y, piece->max.z + 2.0f };
                f32 hit = HitBox(from, dir, &min, &max);

                // Shelves are flat for bullets, with everything on them behind that.
                if ((hit >= 0.0f) &&
                    ((hit < bestDist) ||
                     (isWall && (best < 0) && (piece->type == PIECE_SMALL) && (hit < (*dist + SHELF_DEPTH))))) {
                    best = i;
                    bestDist = hit;
                }
            }
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        s32 info = GetActorInfo(play, actor);

        if (info >= 0) {
            f32 radius = sBreakableActors[info].radius * 0.75f;
            Vec3f min = { actor->world.pos.x - radius, actor->world.pos.y, actor->world.pos.z - radius };
            Vec3f max = { actor->world.pos.x + radius, actor->world.pos.y + sBreakableActors[info].height,
                          actor->world.pos.z + radius };
            f32 hit = HitBox(from, dir, &min, &max);

            if ((hit >= 0.0f) && (hit < bestDist)) {
                best = -1;
                bestActor = actor;
                bestDist = hit;
            }
        }
    }
    if ((best < 0) && (bestActor == NULL)) {
        return false;
    }
    *dist = MIN(*dist, bestDist);
    pos.x = from->x + (dir->x * *dist);
    pos.y = from->y + (dir->y * *dist);
    pos.z = from->z + (dir->z * *dist);
    if (bestActor != NULL) {
        DamageActor(play, bestActor, 1.0f, from, 5.0f);
    } else {
        Damage(play, best, 1.0f, &pos, from, 5.0f);
    }
    return true;
}

// A bullet hit something with a hurtbox of its own.
void Destruction_ShootActor(PlayState* play, Actor* actor, Vec3f* from) {
    if (Destruction_IsEnabled()) {
        DamageActor(play, actor, 1.0f, from, 5.0f);
    }
}

static f32 DistToBox(Vec3f* pos, Piece* piece) {
    f32 x = pos->x - CLAMP(pos->x, piece->min.x, piece->max.x);
    f32 y = pos->y - CLAMP(pos->y, piece->min.y, piece->max.y);
    f32 z = pos->z - CLAMP(pos->z, piece->min.z, piece->max.z);

    return sqrtf(SQ(x) + SQ(y) + SQ(z));
}

static void BreakNear(PlayState* play, Vec3f* pos, f32 radius, f32 damage, f32 force) {
    Actor* actor;
    s32 i;
    s32 k;

    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        if (!IsHere(play, i)) {
            continue;
        }
        for (k = 0; k < sBreakables[i].count; k++) {
            if ((sPieces[sBreakables[i].first + k].type != PIECE_TIED) &&
                (DistToBox(pos, &sPieces[sBreakables[i].first + k]) < radius)) {
                Damage(play, i, damage, pos, pos, force);
                break;
            }
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        s32 info = GetActorInfo(play, actor);

        if ((info >= 0) && (Math_Vec3f_DistXZ(pos, &actor->world.pos) < (radius + sBreakableActors[info].radius)) &&
            (fabsf(pos->y - actor->world.pos.y - 30.0f) < (radius + 40.0f))) {
            DamageActor(play, actor, damage, pos, force);
        }
    }
}

// Broken stones along the edge of the hole, more of them on the ground, and a lot of dust
static void ScatterWall(PlayState* play, Vec3f* pos, Vec3f* normal, s32 material, f32 radius) {
    Vec3f* rim;
    s32 rimCount = Carve_GetRim(&rim);
    Rubble* rubble;
    Vec3f from = *pos;
    Vec3f at = *pos;
    CollisionPoly* poly;
    f32 floorY;
    s32 count = (s32)(radius * 0.28f * sLevel->count) + 2;
    s32 bgId;
    s32 i;

    if (rimCount > 0) {
        rubble = NewRubble(play, -1, pos, 0.0f);
        for (i = 0; i < MIN(rimCount, CHUNKS); i++) {
            Vec3f size;

            size.x = RandRange(4.0f, 8.0f);
            size.y = RandRange(2.5f, 4.5f);
            size.z = RandRange(4.0f, 8.0f);
            if (material == MATERIAL_WOOD) {
                size.x *= 0.5f;
                size.y *= 0.5f;
                size.z *= 1.8f;
            }
            AddChunk(rubble, &rim[i], &size, (s16)Rand_CenteredFloat(65535.0f), (s16)Rand_CenteredFloat(0x2000),
                     (s16)Rand_CenteredFloat(0x2000), material, 0.4f);
            SetHeld(rubble);
        }
        if (material == MATERIAL_STONE) {
            // Broken beams stick out of the wall.
            s16 yaw = Math_Atan2S(normal->x, normal->z);

            rubble = NewRubble(play, -1, pos, 0.0f);
            for (i = 0; i < MIN(rimCount, 5); i++) {
                Vec3f* edge = &rim[(i * 5) % rimCount];
                Vec3f size;
                Vec3f at;

                size.x = RandRange(2.0f, 3.2f);
                size.y = RandRange(2.0f, 3.2f);
                size.z = RandRange(radius * 0.22f, radius * 0.42f);
                // Inward from the edge, and a bit deeper
                at.x = edge->x + ((pos->x - edge->x) * 0.12f) - (normal->x * size.z * 0.7f);
                at.y = edge->y + ((pos->y - edge->y) * 0.12f);
                at.z = edge->z + ((pos->z - edge->z) * 0.12f) - (normal->z * size.z * 0.7f);
                AddChunk(rubble, &at, &size, yaw + (s16)Rand_CenteredFloat(0x2800), (s16)Rand_CenteredFloat(0x1800),
                         (s16)Rand_CenteredFloat(0x4000), MATERIAL_WOOD, 0.2f);
                SetHeld(rubble);
            }
        }
    }
    from.x += normal->x * 60.0f;
    from.z += normal->z * 60.0f;
    at.x += normal->x * 26.0f;
    at.y += 10.0f;
    at.z += normal->z * 26.0f;
    floorY = BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &at);
    if ((floorY > BGCHECK_Y_MIN) && ((pos->y - floorY) < 400.0f)) {
        Vec3f min = { at.x - (radius * 0.7f), floorY, at.z - (radius * 0.7f) };
        Vec3f max = { at.x + (radius * 0.7f), floorY + 20.0f, at.z + (radius * 0.7f) };

        AddPile(play, -1, &min, &max, material, 12, 10.0f, 6.0f, &from);
    }
    for (i = 0; i < count; i++) {
        Vec3f start = *pos;
        Vec3f velocity;

        start.x += (normal->x * 8.0f) + Rand_CenteredFloat(radius);
        start.y += Rand_CenteredFloat(radius);
        start.z += (normal->z * 8.0f) + Rand_CenteredFloat(radius);
        velocity.x = (normal->x * RandRange(3.0f, 13.0f)) + Rand_CenteredFloat(8.0f);
        velocity.y = RandRange(1.0f, 11.0f);
        velocity.z = (normal->z * RandRange(3.0f, 13.0f)) + Rand_CenteredFloat(8.0f);
        AddDebris(&start, &velocity, material, RandRange(4.0f, 11.0f), 130 + (s32)(Rand_ZeroOne() * 120.0f), false);
        if ((i % 3) == 0) {
            Dust(play, &start, (s32)(radius * 5.0f), 22);
        }
    }
    SoundSource_PlaySfxAtFixedWorldPos(play, pos, 40, sMaterials[material].sfx);
}

// Marks can't stay where the wall was.
static s32 IsAroundHole(const Crater* crater, Vec3f* pos, f32 radius) {
    return (fabsf(crater->pos.x - pos->x) < (radius * 0.4f)) && (fabsf(crater->pos.z - pos->z) < (radius * 0.4f)) &&
           (fabsf(crater->pos.y - pos->y) < 62.0f);
}

// The part of older craters and soot that would hang over a new hole
void Destruction_ClearSoot(PlayState* play, Vec3f* pos, f32 radius) {
    s32 i;
    s32 k;

    for (i = 0; i < MAX_CRATERS; i++) {
        Crater* crater = &sCraters[i];
        u8 isGone[SPOKES] = { 0 };

        if ((crater->scene != play->sceneId) || IsAroundHole(crater, pos, radius) ||
            (Math_Vec3f_DistXYZ(&crater->pos, pos) > (radius + (crater->radius * 2.4f)))) {
            continue;
        }
        for (k = 0; k < CRATER_VERTS; k++) {
            Vtx* vtx = &crater->vtx[k];
            Vec3f at;

            at.x = crater->pos.x + (vtx->v.ob[0] / CRATER_SCALE);
            at.y = crater->pos.y + (vtx->v.ob[1] / CRATER_SCALE);
            at.z = crater->pos.z + (vtx->v.ob[2] / CRATER_SCALE);
            if (Math_Vec3f_DistXYZ(&at, pos) < radius) {
                if (k == 0) {
                    vtx->v.cn[3] = 0;
                } else {
                    isGone[(k - 1) % SPOKES] = true;
                }
            }
        }
        ClearSpokes(crater, isGone);
    }
}

// The same, but by looking at what is still there. Two holes close to each other can't be told apart by where they are.
static void ClearLooseSoot(PlayState* play, Vec3f* pos, f32 radius, s32 first, s32 end) {
    s32 i;
    s32 k;

    for (i = first; i < end; i++) {
        Crater* crater = &sCraters[i];
        u8 isGone[SPOKES] = { 0 };
        Vec3f a;
        Vec3f b;
        Vec3f normal;
        f32 length;

        if ((crater->scene != play->sceneId) || (Math_Vec3f_DistXYZ(&crater->pos, pos) > (radius * 1.3f + (crater->radius * 2.4f)))) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            (&a.x)[k] = crater->vtx[1 + (3 * SPOKES)].v.ob[k] - crater->vtx[1 + (3 * SPOKES) + (SPOKES / 2)].v.ob[k];
            (&b.x)[k] = crater->vtx[1 + (3 * SPOKES) + (SPOKES / 4)].v.ob[k] - crater->vtx[1 + (3 * SPOKES) + ((SPOKES * 3) / 4)].v.ob[k];
        }
        normal.x = (a.y * b.z) - (a.z * b.y);
        normal.y = (a.z * b.x) - (a.x * b.z);
        normal.z = (a.x * b.y) - (a.y * b.x);
        length = sqrtf(SQ(normal.x) + SQ(normal.y) + SQ(normal.z));
        if (length < 0.01f) {
            continue;
        }
        length = 4.0f / length; // It was made right on top of something.
        for (k = 1; k < CRATER_VERTS; k++) {
            Vtx* vtx = &crater->vtx[k];
            CollisionPoly* poly;
            Vec3f from;
            Vec3f to;
            Vec3f hit;
            s32 isDrawn;
            s32 bgId;
            s32 way;

            if ((vtx->v.cn[3] == 0) || isGone[(k - 1) % SPOKES]) {
                continue;
            }
            for (way = -1; way <= 1; way += 2) { // From both sides, because only the front of a wall is in the way
                from.x = crater->pos.x + (vtx->v.ob[0] / CRATER_SCALE) + (normal.x * length * way);
                from.y = crater->pos.y + (vtx->v.ob[1] / CRATER_SCALE) + (normal.y * length * way);
                from.z = crater->pos.z + (vtx->v.ob[2] / CRATER_SCALE) + (normal.z * length * way);
                to.x = from.x - (normal.x * length * way * 2.0f);
                to.y = from.y - (normal.y * length * way * 2.0f);
                to.z = from.z - (normal.z * length * way * 2.0f);
                if (Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn) && isDrawn) {
                    break;
                }
            }
            isGone[(k - 1) % SPOKES] = way > 1;
        }
        ClearSpokes(crater, isGone);
    }
}

// The hole it was around got filled up again.
void Destruction_DropSoot(s32 scene, Vec3f* pos, f32 radius) {
    s32 i;

    for (i = 0; i < MAX_CRATERS; i++) {
        Crater* crater = &sCraters[i];

        if ((crater->scene == scene) && IsAroundHole(crater, pos, radius)) {
            crater->scene = -1;
        }
    }
}

static void RemoveMarksNear(PlayState* play, Vec3f* pos, f32 radius) {
    Piece piece;

    piece.min.x = pos->x - radius;
    piece.min.y = pos->y - radius;
    piece.min.z = pos->z - radius;
    piece.max.x = pos->x + radius;
    piece.max.y = pos->y + radius;
    piece.max.z = pos->z + radius;
    piece.type = PIECE_SOLID;
    RemoveMarks(play, &piece, false);
}

// The nearest wall or ceiling
static s32 FindNearWall(PlayState* play, Vec3f* pos, f32 dist, Vec3f* hit, CollisionPoly* wall) {
    s32 isFound = false;
    s32 i;

    for (i = 0; i < 25; i++) {
        static f32 sUp[3] = { 0.0f, 0.45f, 1.2f };
        f32 up = (i == 24) ? 1.0f : sUp[i / 8];
        f32 flat = (i == 24) ? 0.0f : 1.0f;
        f32 length = sqrtf(SQ(up) + SQ(flat));
        Vec3f to = *pos;
        Vec3f at;
        CollisionPoly* poly;
        s32 isDrawn;
        s32 bgId;

        to.x += Math_SinS(i * 0x2000) * dist * flat / length;
        to.y += dist * up / length;
        to.z += Math_CosS(i * 0x2000) * dist * flat / length;
        if (Surface_LineTest(play, pos, &to, &at, &poly, &bgId, false, &isDrawn) && isDrawn && (bgId == BGCHECK_SCENE) &&
            (COLPOLY_GET_NORMAL(poly->normal.y) < 0.6f)) {
            *hit = at;
            *wall = *poly;
            dist = Math_Vec3f_DistXYZ(pos, &at);
            isFound = true;
        }
    }
    return isFound;
}

// Everything an explosion does to the area takes too long for one update. The rest follows in the next ones, behind the
// fire and the smoke.
#define MAX_JOBS 24
#define JOB_TIME (5 * 46875) // 5 ms

typedef enum { JOB_WALL, JOB_WALL_SOOT, JOB_GROUND, JOB_GROUND_SOOT, JOB_SOOT, JOB_DONE } JobStep;

typedef struct {
    Vec3f pos;
    u8 isBig;
    u8 step;
    u8 isCarved;
    u8 material;
    s32 bgId;
    f32 floorY;
    CollisionPoly ground;
    // For the soot around the last hole
    Vec3f hole;
    CollisionPoly holePoly;
    f32 holeRadius;
    s32 holeMaterial;
} Job;

static Job sJobs[MAX_JOBS];
static s32 sJobCount;

// Not random, or every player would get another hole.
static f32 GetSize(const Vec3f* pos) {
    u32 hash = ((u32)(s32)(pos->x * 0.25f) * 73856093U) ^ ((u32)(s32)(pos->z * 0.25f) * 83492791U);

    return 0.92f + ((((hash >> 7) ^ hash) % 100) * 0.0016f);
}

static s32 CarveNear(PlayState* play, Job* job) {
    CollisionPoly wall;
    Vec3f* pos = &job->pos;
    s32 isBig = job->isBig;
    Vec3f hit;
    Vec3f normal;
    s32 material;
    f32 radius = (isBig ? 74.0f : 46.0f) * GetSize(&job->pos);

    if (!Carve_IsEnabled() || !FindNearWall(play, pos, isBig ? 80.0f : 54.0f, &hit, &wall)) {
        return false;
    }
    CollisionPoly_GetNormalF(&wall, &normal.x, &normal.y, &normal.z);
    material = GetMaterial(play, &wall, BGCHECK_SCENE);
    if (material != MATERIAL_WOOD) {
        material = MATERIAL_STONE;
    }
    if (!Carve_Wall(play, &hit, &normal, material == MATERIAL_WOOD, radius)) {
        return false;
    }
    RemoveMarksNear(play, &hit, radius * 0.85f);
    ScatterWall(play, &hit, &normal, material, radius);
    job->hole = hit;
    job->holePoly = wall;
    job->holeRadius = radius;
    job->holeMaterial = material;
    return true;
}

static s32 CarveGround(PlayState* play, Vec3f* pos, Job* job) {
    CollisionPoly* poly = &job->ground;
    s32 material = job->material;
    s32 isBig = job->isBig;
    Vec3f normal;
    f32 radius = (isBig ? 72.0f : 48.0f) * GetSize(&job->pos);

    if (!Carve_IsEnabled()) {
        return false;
    }
    CollisionPoly_GetNormalF(poly, &normal.x, &normal.y, &normal.z);
    if (!Carve_Ground(play, pos, &normal, material == MATERIAL_WOOD, radius)) {
        return false;
    }
    RemoveMarksNear(play, pos, radius * 0.9f);
    job->hole = *pos;
    job->holePoly = *poly;
    job->holeRadius = radius;
    job->holeMaterial = material;
    return true;
}

// The ground below an explosion, and what it's made of
static void FindGround(PlayState* play, Job* job) {
    Vec3f above = job->pos;
    CollisionPoly* poly;

    job->material = MATERIAL_STONE;
    above.y += 12.0f;
    job->floorY = BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &job->bgId, &above);
    if (job->floorY <= BGCHECK_Y_MIN) {
        return;
    }
    job->ground = *poly;
    job->bgId = Carve_GetBgId(job->bgId);
    if ((job->pos.y - job->floorY) < 65.0f) {
        job->material = GetMaterial(play, &job->ground, job->bgId);
    }
}

static void DoGround(PlayState* play, Job* job) {
    Vec3f pos = job->pos;
    f32 waterY;

    if ((job->floorY <= BGCHECK_Y_MIN) || ((pos.y - job->floorY) >= 65.0f) || (job->bgId != BGCHECK_SCENE) ||
        (Carve_GetSceneWater(play, pos.x, pos.z, &waterY) && (waterY > job->floorY))) {
        job->step = JOB_SOOT;
        return;
    }
    pos.y = job->floorY;
    if (!CarveGround(play, &pos, job)) {
        AddCrater(play, &pos, &job->ground, job->material, job->isBig ? 54.0f : 38.0f, false);
        job->step = JOB_SOOT;
    }
}

// The nearest wall gets black.
static void DoSoot(PlayState* play, Job* job) {
    Vec3f* pos = &job->pos;
    Vec3f best;
    CollisionPoly* poly;
    CollisionPoly* bestPoly = NULL;
    CollisionPoly wall;
    f32 bestDist = job->isBig ? 75.0f : 50.0f;
    s32 bgId;
    s32 i;

    for (i = 0; i < 8; i++) {
        Vec3f to = *pos;
        Vec3f hit;
        s32 isDrawn;

        to.x += Math_SinS(i * 0x2000) * bestDist;
        to.z += Math_CosS(i * 0x2000) * bestDist;
        if (Surface_LineTest(play, pos, &to, &hit, &poly, &bgId, false, &isDrawn) && isDrawn &&
            (bgId == BGCHECK_SCENE) && (fabsf(COLPOLY_GET_NORMAL(poly->normal.y)) < 0.5f)) {
            best = hit;
            wall = *poly;
            bestPoly = &wall;
            bestDist = Math_Vec3f_DistXYZ(pos, &hit);
        }
    }
    if (bestPoly != NULL) {
        AddCrater(play, &best, bestPoly, MATERIAL_STONE, (job->isBig ? 54.0f : 38.0f) * 0.7f, true);
    }
}

// The way to another area is black, and drawn as nothing at all. Bricks, dirt and a hole would hang in there.
static s32 IsInWayOut(PlayState* play, Vec3f* pos) {
    s32 i;

    for (i = 0; i < 17; i++) {
        f32 dist = (i == 16) ? 0.0f : (i & 8) ? 130.0f : 70.0f;
        Vec3f at = *pos;
        CollisionPoly* poly;
        s32 bgId;
        f32 floorY;

        at.x += Math_SinS(i * 0x2000) * dist;
        at.y += 30.0f;
        at.z += Math_CosS(i * 0x2000) * dist;
        floorY = BgCheck_EntityRaycastFloor3(&play->colCtx, &poly, &bgId, &at);
        if ((floorY > (pos->y - 120.0f)) && (bgId == BGCHECK_SCENE) &&
            (SurfaceType_GetSceneExitIndex(&play->colCtx, poly, bgId) != 0)) {
            return true;
        }
    }
    return false;
}

static void DoStep(PlayState* play, Job* job) {
    switch (job->step++) {
        case JOB_WALL:
            FindGround(play, job); // Before the hole in the wall changes it
            job->isCarved = CarveNear(play, job);
            if (!job->isCarved) {
                job->step = JOB_GROUND;
            }
            break;

        case JOB_WALL_SOOT:
        case JOB_GROUND_SOOT:
            AddSoot(play, &job->hole, &job->holePoly, job->holeRadius);
            ClearLooseSoot(play, &job->hole, job->holeRadius, 0, MAX_CRATERS);
            break;

        case JOB_GROUND:
            DoGround(play, job);
            break;

        default:
            if (!job->isCarved) {
                DoSoot(play, job);
            }
            break;
    }
}

static void RunJobs(PlayState* play) {
    u32 start = osGetCount();
    s32 i;

    while (sJobCount > 0) {
        DoStep(play, &sJobs[0]);
        if (sJobs[0].step >= JOB_DONE) {
            AddSettle(&sJobs[0].pos, sJobs[0].isBig ? 170.0f : 115.0f, SETTLE_WAIT);
            sJobCount--;
            for (i = 0; i < sJobCount; i++) {
                sJobs[i] = sJobs[i + 1];
            }
        }
        if ((osGetCount() - start) > JOB_TIME) {
            break;
        }
    }
}

// Once more after a while, because holes and rubble of other players come later. Nothing can stay in the air.
#define SWEEP_WAIT 60
static s32 sSweep;

static void Sweep(PlayState* play) {
    Vec3f* pos = &GET_PLAYER(play)->actor.world.pos;

    if ((sSweep == 0) || (sJobCount > 0)) {
        return;
    }
    sSweep--;
    if (sSweep < MAX_CRATERS) {
        ClearLooseSoot(play, pos, EVERYWHERE, sSweep, sSweep + 1);
    }
    if (sSweep == 0) {
        AddSettle(pos, EVERYWHERE * 0.5f, 0);
    }
}

static void OnExplosion(PlayState* play, Vec3f* pos, s32 isBig) {
    static Job sJob;
    s32 count;
    s32 i;

    // First, or there would be a crater on something that isn't there anymore.
    BreakNear(play, pos, isBig ? 105.0f : 70.0f, 100.0f, 14.0f);
    if (IsInWayOut(play, pos)) {
        return;
    }

    bzero(&sJob, sizeof(sJob));
    sJob.pos = *pos;
    sJob.isBig = isBig;
    sJob.step = JOB_WALL;
    sSweep = SWEEP_WAIT;
    FindGround(play, &sJob);
    if (sJobCount < MAX_JOBS) {
        sJobs[sJobCount++] = sJob;
    }

    count = (isBig ? 22 : 12) * sLevel->count; // Rocks
    for (i = 0; i < count; i++) {
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
        f32 speed = RandRange(3.0f, isBig ? 13.0f : 9.0f);
        Vec3f at = *pos;
        Vec3f velocity;

        velocity.x = Math_SinS(angle) * speed;
        velocity.y = RandRange(7.0f, isBig ? 22.0f : 16.0f);
        velocity.z = Math_CosS(angle) * speed;
        at.y += 6.0f;
        AddDebris(&at, &velocity, sJob.material, RandRange(2.5f, isBig ? 9.0f : 6.5f), 110 + (s32)(Rand_ZeroOne() * 120.0f), false);
    }
}

// Someone hits the ground head first: a crater, but never a hole, because whoever did it lands in the same place. Returns
// false if there is nothing to break here.
s32 Destruction_Slam(PlayState* play, Vec3f* pos, f32 radius) {
    static Job sJob;
    WaterBox* waterBox;
    f32 waterY;
    s32 count;
    s32 i;

    if (!sIsReady || !Destruction_IsEnabled() || (sLevel->craters == 0)) {
        return false;
    }
    bzero(&sJob, sizeof(sJob));
    sJob.pos = *pos;
    FindGround(play, &sJob);
    if ((sJob.floorY <= BGCHECK_Y_MIN) || (fabsf(pos->y - sJob.floorY) > 30.0f) || (sJob.bgId != BGCHECK_SCENE) ||
        (WaterBox_GetSurface1(play, &play->colCtx, pos->x, pos->z, &waterY, &waterBox) && (waterY > sJob.floorY))) {
        return false;
    }
    sJob.pos.y = sJob.floorY;
    AddCrater(play, &sJob.pos, &sJob.ground, sJob.material, radius, false);
    for (i = 0; i < sLevel->craters; i++) {
        if ((sCraters[i].scene == play->sceneId) && (Math_Vec3f_DistXYZ(&sCraters[i].pos, &sJob.pos) < 1.0f)) {
            sCraters[i].known = 0; // Unlike an explosion, the other games don't make this one by themselves.
        }
    }
    count = 20 * sLevel->count;
    for (i = 0; i < count; i++) {
        s16 angle = (i * (0x10000 / count)) + (s16)Rand_CenteredFloat(0x1400);
        f32 speed = RandRange(3.0f, 9.0f);
        Vec3f at = sJob.pos;
        Vec3f velocity = { Math_SinS(angle) * speed, RandRange(6.0f, 16.0f), Math_CosS(angle) * speed };

        at.x += Math_SinS(angle) * radius * 0.6f;
        at.y += 4.0f;
        at.z += Math_CosS(angle) * radius * 0.6f;
        AddDebris(&at, &velocity, sJob.material, RandRange(2.5f, 8.0f), 110 + (s32)(Rand_ZeroOne() * 120.0f), false);
    }
    SoundSource_PlaySfxAtFixedWorldPos(play, &sJob.pos, 40, sMaterials[sJob.material].sfx);
    return true;
}

void Destruction_OnBreak(PlayState* play, u32* words) {
    Vec3f from;

    if ((words[0] >= ARRAY_COUNT(sBreakables)) || (sBreakables[words[0]].scene != play->sceneId) ||
        sStates[words[0]].isBroken || sStates[words[0]].isRemoved || (sLevel == NULL)) {
        return;
    }
    from.x = Link_Float(words[1]);
    from.y = Link_Float(words[2]);
    from.z = Link_Float(words[3]);
    Break(play, words[0], &from, CLAMP(Link_Float(words[4]), 0.0f, 40.0f));
}

// For those who are somewhere else, see link.h

typedef struct {
    s32 index;
    u32 time;
} BreakNews;

typedef struct {
    s16 pos[3];
    u8 color[4];
} CraterCorner;

typedef struct {
    s16 scene;
    u32 time;
    f32 radius;
    Vec3f pos;
    CraterCorner corners[CRATER_VERTS];
} CraterNews;

typedef struct {
    s16 pos[3];
    s16 texture[2];
    u8 color[4];
} RubbleCorner;

typedef struct {
    s16 scene;
    s16 owner;
    u8 count;
    u8 isStone;
    u32 time;
    f32 radius;
    Vec3f pos;
    RubbleCorner corners[CHUNKS * 8];
} RubbleNews;

static void TellCrater(Crater* crater) {
    static CraterNews sNews;
    s32 i;
    s32 k;

    sNews.scene = crater->scene;
    sNews.time = crater->time;
    sNews.radius = crater->radius;
    sNews.pos = crater->pos;
    for (i = 0; i < CRATER_VERTS; i++) {
        for (k = 0; k < 3; k++) {
            sNews.corners[i].pos[k] = crater->vtx[i].v.ob[k];
        }
        for (k = 0; k < 4; k++) {
            sNews.corners[i].color[k] = crater->vtx[i].v.cn[k];
        }
    }
    Link_Tell(MEM_CRATER, crater->time, &sNews, sizeof(sNews));
}

static void TellRubble(Rubble* rubble) {
    static RubbleNews sNews;
    s32 i;
    s32 k;

    sNews.scene = rubble->scene;
    sNews.owner = rubble->owner;
    sNews.count = rubble->count;
    sNews.isStone = rubble->isStone;
    sNews.time = rubble->time;
    sNews.radius = rubble->radius;
    sNews.pos = rubble->pos;
    for (i = 0; i < (rubble->count * 8); i++) {
        for (k = 0; k < 3; k++) {
            sNews.corners[i].pos[k] = rubble->vtx[i].v.ob[k];
        }
        for (k = 0; k < 2; k++) {
            sNews.corners[i].texture[k] = rubble->vtx[i].v.tc[k];
        }
        for (k = 0; k < 4; k++) {
            sNews.corners[i].color[k] = rubble->vtx[i].v.cn[k];
        }
    }
    Link_Tell(MEM_RUBBLE, rubble->time, &sNews,
              sizeof(sNews) - (((CHUNKS - rubble->count) * 8) * sizeof(RubbleCorner)));
}

void Destruction_Tell(void) {
    s32 i;
    s32 k;

    if (!sIsReady) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        if (sStates[i].isBroken && Link_CanTell(sStates[i].known)) {
            BreakNews news;

            news.index = i;
            news.time = sStates[i].time;
            sStates[i].known |= gLinkTell;
            Link_Tell(MEM_BREAK, news.time, &news, sizeof(news));
        }
    }
    for (i = 0; i < MAX_GONE; i++) {
        if ((sGone[i].scene >= 0) && Link_CanTell(sGone[i].known)) {
            sGone[i].known |= gLinkTell;
            Link_Tell(MEM_GONE, sGone[i].time, &sGone[i], sizeof(GoneActor));
        }
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        if ((sCraters[i].scene >= 0) && Link_CanTell(sCraters[i].known)) {
            sCraters[i].known |= gLinkTell;
            TellCrater(&sCraters[i]);
        }
    }
    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        for (k = 0; (sHoles[i].scene >= 0) && (k < sHoles[i].count); k++) {
            HoleNews* news = &sHoles[i].news[k];

            if ((sHoles[i].bottoms[k].size > 0.0f) && Link_CanTell(news->known)) {
                news->known |= gLinkTell;
                Link_Tell(MEM_HOLE, news->time, news, sizeof(HoleNews));
            }
        }
    }
    for (i = 0; i < MAX_RUBBLE; i++) {
        if ((sRubble[i].scene >= 0) && Link_CanTell(sRubble[i].known)) {
            sRubble[i].known |= gLinkTell;
            TellRubble(&sRubble[i]);
        }
    }
}

static void LearnCrater(CraterNews* news) {
    Crater* crater = NULL;
    s32 i;
    s32 k;

    if (sLevel->craters == 0) {
        return;
    }
    for (i = 0; i < sLevel->craters; i++) {
        if ((sCraters[i].scene == news->scene) && (Math_Vec3f_DistXYZ(&sCraters[i].pos, &news->pos) < (sCraters[i].radius * 0.45f))) {
            crater = &sCraters[i];
        }
    }
    if (crater == NULL) {
        sNextCrater %= sLevel->craters;
        crater = &sCraters[sNextCrater++];
    }
    crater->scene = news->scene;
    crater->time = news->time;
    crater->radius = news->radius;
    crater->pos = news->pos;
    crater->known = 0xFF;
    for (i = 0; i < CRATER_VERTS; i++) {
        crater->vtx[i].v.flag = 0;
        crater->vtx[i].v.tc[0] = crater->vtx[i].v.tc[1] = 0;
        for (k = 0; k < 3; k++) {
            crater->vtx[i].v.ob[k] = news->corners[i].pos[k];
        }
        for (k = 0; k < 4; k++) {
            crater->vtx[i].v.cn[k] = news->corners[i].color[k];
        }
    }
    if (!crater->hasDL) {
        MakeCraterDL(crater);
    }
}

static void LearnRubble(PlayState* play, RubbleNews* news, s32 bytes) {
    Rubble* rubble;
    s32 i;
    s32 k;

    if ((news->count > CHUNKS) ||
        (bytes < (s32)(sizeof(RubbleNews) - (((CHUNKS - news->count) * 8) * sizeof(RubbleCorner))))) {
        return;
    }
    rubble = NewRubble(play, news->owner, &news->pos, 0.0f);
    rubble->scene = news->scene;
    rubble->count = news->count;
    rubble->isStone = news->isStone;
    rubble->time = news->time;
    rubble->radius = news->radius;
    rubble->known = 0xFF;
    for (i = 0; i < (news->count * 8); i++) {
        for (k = 0; k < 3; k++) {
            rubble->vtx[i].v.ob[k] = news->corners[i].pos[k];
        }
        for (k = 0; k < 2; k++) {
            rubble->vtx[i].v.tc[k] = news->corners[i].texture[k];
        }
        for (k = 0; k < 4; k++) {
            rubble->vtx[i].v.cn[k] = news->corners[i].color[k];
        }
    }
}

static void LearnGone(GoneActor* news) {
    s32 i;

    for (i = 0; i < MAX_GONE; i++) {
        if ((sGone[i].scene == news->scene) && (sGone[i].id == news->id) &&
            (Math_Vec3f_DistXYZ(&sGone[i].pos, &news->pos) < 5.0f)) {
            return;
        }
    }
    sGone[sNextGone] = *news;
    sGone[sNextGone].known = 0xFF;
    sNextGone = (sNextGone + 1) % MAX_GONE;
}

void Destruction_Learn(PlayState* play, MemoryKind kind, void* data, s32 bytes) {
    if (!sIsReady) {
        ClearMarks();
    }
    sSweep = SWEEP_WAIT;
    if ((kind == MEM_BREAK) && MEM_IS(BreakNews, bytes)) {
        BreakNews* news = data;

        if ((news->index >= 0) && (news->index < ARRAY_COUNT(sBreakables)) && !sStates[news->index].isBroken) {
            sStates[news->index].isBroken = true;
            sStates[news->index].time = news->time;
            sStates[news->index].known = 0xFF;
        }
    } else if ((kind == MEM_GONE) && MEM_IS(GoneActor, bytes)) {
        LearnGone(data);
    } else if ((kind == MEM_HOLE) && MEM_IS(HoleNews, bytes)) {
        ((HoleNews*)data)->known = 0xFF;
        if (((HoleNews*)data)->material < ARRAY_COUNT(sMaterials)) {
            MakeHole(data);
        }
    } else if ((kind == MEM_CRATER) && MEM_IS(CraterNews, bytes)) {
        LearnCrater(data);
    } else if (kind == MEM_RUBBLE) {
        LearnRubble(play, data, bytes);
    }
}

void Destruction_MarkKnown(u8 set, u8 clear) {
    s32 i;
    s32 k;

    for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
        LINK_MARK(sStates[i].known, set, clear);
    }
    for (i = 0; i < MAX_GONE; i++) {
        LINK_MARK(sGone[i].known, set, clear);
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        LINK_MARK(sCraters[i].known, set, clear);
    }
    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        for (k = 0; k < HOLES_PER_GROUP; k++) {
            LINK_MARK(sHoles[i].news[k].known, set, clear);
        }
    }
    for (i = 0; i < MAX_RUBBLE; i++) {
        LINK_MARK(sRubble[i].known, set, clear);
    }
}

// We join someone else's game.
void Destruction_StartOver(void) {
    ClearMarks();
    Carve_StartOver();
}

// All explosions are bombs of the game itself, also those of grenades, tanks and the vest.
static void FindExplosions(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_BLASTS; i++) {
        s32 isThere = false;

        for (actor = play->actorCtx.actorLists[ACTORCAT_EXPLOSIVES].first; actor != NULL; actor = actor->next) {
            isThere |= (actor == sBlasts[i]) && (actor->params == BOMB_TYPE_EXPLOSION);
        }
        if (!isThere) {
            sBlasts[i] = NULL;
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_EXPLOSIVES].first; actor != NULL; actor = actor->next) {
        s32 empty = -1;

        if ((actor->id != ACTOR_EN_BOM) || (actor->update == NULL) || (actor->params != BOMB_TYPE_EXPLOSION)) {
            continue;
        }
        for (i = 0; i < MAX_BLASTS; i++) {
            if (sBlasts[i] == actor) {
                break;
            }
            if (sBlasts[i] == NULL) {
                empty = i;
            }
        }
        if ((i == MAX_BLASTS) && (empty >= 0)) {
            sBlasts[empty] = actor;
            OnExplosion(play, &actor->world.pos, ((EnBom*)actor)->isPowderKeg);
        }
    }
}

// Cars go right through things, and swords and the bat can break them too.
static void CheckContact(PlayState* play, Player* player) {
    static s32 sHasHit;

    if (Vehicle_IsDriving() && !Vehicle_IsPassenger()) {
        f32 speed = Vehicle_GetSpeed();

        if (speed > 11.0f) {
            s16 yaw = Vehicle_GetMoveYaw();
            Vec3f pos = player->actor.world.pos;

            pos.x += Math_SinS(yaw) * (35.0f + speed);
            pos.y += 20.0f;
            pos.z += Math_CosS(yaw) * (35.0f + speed);
            BreakNear(play, &pos, 34.0f, 100.0f, speed * 0.6f);
        }
        return;
    }
    if (player->meleeWeaponState <= 0) {
        sHasHit = false;
    } else if (!sHasHit) {
        Vec3f* tip = &player->meleeWeaponInfo[0].tip;
        s32 i;
        s32 k;

        for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
            if (!IsHere(play, i)) {
                continue;
            }
            for (k = 0; k < sBreakables[i].count; k++) {
                if ((sPieces[sBreakables[i].first + k].type != PIECE_TIED) &&
                    (DistToBox(tip, &sPieces[sBreakables[i].first + k]) < 8.0f)) {
                    Damage(play, i, 3.0f, tip, &player->actor.world.pos, 6.0f);
                    if (i < FIRST_SMALL) {
                        SoundSource_PlaySfxAtFixedWorldPos(play, tip, 20, NA_SE_EV_WOOD_HIT);
                    }
                    sHasHit = true;
                    break;
                }
            }
        }
    }
}

void Destruction_Update(PlayState* play) {
    static s32 sRoom = -1;
    Player* player = GET_PLAYER(play);
    s32 i;

    if (!sIsReady) {
        ClearMarks();
    }
    sLevel = &sLevels[CLAMP(GET_SETTING(u32, "destruction"), 0, 3)];
    if ((player == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL)) {
        return;
    }
    if (!Destruction_IsEnabled()) {
        sJobCount = 0;
        if ((play->roomCtx.status == 0) && (play->roomCtx.curRoom.segment != NULL)) {
            RaiseTrees(play);
            Carve_Update(play); // Puts everything back
        }
        return;
    }
    // What was broken before is still broken.
    if ((play->roomCtx.status == 0) && (play->roomCtx.curRoom.segment != NULL)) {
        if (sRoom != play->roomCtx.curRoom.num) {
            // Every room is loaded again, with everything in it.
            sRoom = play->roomCtx.curRoom.num;
            for (i = FIRST_SMALL; i < ARRAY_COUNT(sBreakables); i++) {
                sStates[i].isRemoved = false;
            }
        }
        UpdateTower(play);
        if (sIsNewVisit) {
            // What came from another game may have been told before something else blew up.
            AddSettle(&player->actor.world.pos, EVERYWHERE, 60);
        }
        sIsNewVisit = false;
        HideGone(play);
        for (i = 0; i < ARRAY_COUNT(sBreakables); i++) {
            if (sStates[i].isRemoved) {
                RemoveFlames(play, i); // They are lit again every evening.
            }
            if (sStates[i].isBroken && !sStates[i].isRemoved && (sBreakables[i].scene == play->sceneId) && IsInRoom(play, i)) {
                Remove(play, i);
            }
        }
        Carve_Update(play);
        Carve_HoldPlayer(play);
        FindExplosions(play);
        CheckContact(play, player);
        Carve_Update(play); // Something that broke may have put everything back.
        RunJobs(play);
        Sweep(play);
        if (sJobCount == 0) {
            RunSettles(play);
        }
    }
    UpdateDebris(play);
    UpdateRubble(play);
}

// Drawing

static Vtx sRockVtx[] = {
    VTX(10, 90, -5, 512, 512, 255, 255, 255, 255),     VTX(95, 10, 20, 1000, 420, 205, 205, 205, 255),
    VTX(15, -15, 100, 560, 1010, 175, 175, 175, 255),   VTX(-90, 20, 35, 20, 700, 225, 225, 225, 255),
    VTX(-30, 5, -95, 300, 10, 150, 150, 150, 255),    VTX(60, 0, -70, 850, 90, 185, 185, 185, 255),
    VTX(-5, -75, 5, 500, 540, 110, 110, 110, 255),
};
static Gfx sRockDL[] = {
    gsSPVertex(sRockVtx, 7, 0),
    gsSP2Triangles(0, 2, 1, 0, 0, 3, 2, 0),
    gsSP2Triangles(0, 4, 3, 0, 0, 5, 4, 0),
    gsSP2Triangles(0, 1, 5, 0, 6, 1, 2, 0),
    gsSP2Triangles(6, 2, 3, 0, 6, 3, 4, 0),
    gsSP2Triangles(6, 4, 5, 0, 6, 5, 1, 0),
    gsSPEndDisplayList(),
};
// One end is splintered.
static Vtx sPlankVtx[] = {
    VTX(-100, 100, 100, 0, 0, 255, 255, 255, 255),  VTX(100, 100, 100, 512, 0, 235, 235, 235, 255),
    VTX(100, 100, -100, 512, 1600, 225, 225, 225, 255),  VTX(-100, 100, -60, 0, 1300, 245, 245, 245, 255),
    VTX(-100, -100, 100, 256, 0, 140, 140, 140, 255), VTX(100, -100, 100, 768, 0, 125, 125, 125, 255),
    VTX(100, -100, -100, 768, 1600, 120, 120, 120, 255), VTX(-100, -100, -60, 256, 1300, 135, 135, 135, 255),
    VTX(20, 0, -150, 300, 2000, 200, 200, 200, 255),
};
static Gfx sPlankDL[] = {
    gsSPVertex(sPlankVtx, 9, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSP2Triangles(4, 6, 5, 0, 4, 7, 6, 0),
    gsSP2Triangles(0, 4, 5, 0, 0, 5, 1, 0),
    gsSP2Triangles(1, 5, 6, 0, 1, 6, 2, 0),
    gsSP2Triangles(3, 7, 4, 0, 3, 4, 0, 0),
    gsSP2Triangles(3, 2, 8, 0, 2, 6, 8, 0),
    gsSP2Triangles(6, 7, 8, 0, 7, 3, 8, 0),
    gsSPEndDisplayList(),
};
static Vtx sShredVtx[] = {
    VTX(-80, 0, 100, 0, 0, 255, 255, 255, 255), VTX(90, 0, 70, 0, 0, 215, 215, 215, 255),
    VTX(60, 0, -110, 0, 0, 235, 235, 235, 255), VTX(-100, 0, -50, 0, 0, 190, 190, 190, 255),
};
static Gfx sShredDL[] = {
    gsSPVertex(sShredVtx, 4, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSPEndDisplayList(),
};
// A part of something round, with sharp points
static Vtx sShardVtx[] = {
    VTX(-100, -35, 70, 0, 0, 215, 215, 215, 255), VTX(0, 15, 105, 0, 0, 255, 255, 255, 255),
    VTX(95, -30, 45, 0, 0, 195, 195, 195, 255),   VTX(60, -8, -60, 0, 0, 225, 225, 225, 255),
    VTX(-15, 14, -140, 0, 0, 255, 255, 255, 255), VTX(-75, -20, -40, 0, 0, 180, 180, 180, 255),
};
static Gfx sShardDL[] = {
    gsSPVertex(sShardVtx, 6, 0),
    gsSP2Triangles(0, 1, 5, 0, 1, 4, 5, 0),
    gsSP2Triangles(1, 3, 4, 0, 1, 2, 3, 0),
    gsSPEndDisplayList(),
};
static Gfx* sDebrisDLs[] = { sRockDL, sPlankDL, sShredDL, sShardDL };

// These aren't lit by the game's lights, so darken them at night and in caves.
static f32 GetBrightness(PlayState* play) {
    CurrentEnvLightSettings* light = &play->envCtx.lightSettings;
    f32 sum = light->ambientColor[0] + light->ambientColor[1] + light->ambientColor[2];

    sum += (light->light1Color[0] + light->light1Color[1] + light->light1Color[2]) * 0.6f;
    sum /= 3.0f * 255.0f;
    return CLAMP(sum, 0.3f, 1.0f);
}

// The light comes from above. A flat piece only catches it when it is turned the right way, for a moment.
static f32 GetGlint(PlayState* play, Debris* debris, f32 dx, f32 dy, f32 dz) {
    f32 length = MAX(sqrtf(SQ(dx) + SQ(dy) + SQ(dz)), 1.0f);
    Vec3f half = { 0.35f - (dx / length), 0.85f - (dy / length), 0.4f - (dz / length) };
    f32 sin = Math_SinS(debris->rot.x);
    f32 dot = (half.x * sin * Math_SinS(debris->rot.y)) + (half.y * Math_CosS(debris->rot.x)) +
              (half.z * sin * Math_CosS(debris->rot.y));

    dot = SQ(dot) / MAX(SQ(half.x) + SQ(half.y) + SQ(half.z), 0.01f);
    dot = SQ(SQ(dot));
    return SQ(dot) * (debris->gloss / 255.0f);
}

// Slightly smaller, seen from the camera: that looks just the same, but it is in front of the wall everywhere.
static s32 LoadNearerMatrix(PlayState* play, Vec3f* origin, f32 radius, f32 scale, f32 maxDist, f32 nearer) {
    Vec3f* eye = &play->view.eye;
    f32 dx = origin->x - eye->x;
    f32 dy = origin->y - eye->y;
    f32 dz = origin->z - eye->z;
    f32 lookX = play->view.at.x - eye->x;
    f32 lookY = play->view.at.y - eye->y;
    f32 lookZ = play->view.at.z - eye->z;
    f32 length = CLAMP_MIN(sqrtf(SQ(lookX) + SQ(lookY) + SQ(lookZ)), 0.01f);

    if (((SQ(dx) + SQ(dy) + SQ(dz)) > SQ(maxDist + radius)) ||
        (((dx * lookX) + (dy * lookY) + (dz * lookZ)) < (-radius * length))) {
        return false;
    }
    Matrix_Translate(eye->x + (dx * nearer), eye->y + (dy * nearer), eye->z + (dz * nearer), MTXMODE_NEW);
    Matrix_Scale(nearer / scale, nearer / scale, nearer / scale, MTXMODE_APPLY);

    OPEN_DISPS(play->state.gfxCtx);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    CLOSE_DISPS(play->state.gfxCtx);
    return true;
}

#define EYE_ROOM 16.0f

// Whether the camera touches one of the pieces. Up close it would cover the whole picture.
static s32 IsInEye(const Rubble* rubble, s32 chunk, const Vec3f* eye) {
    const Vtx* vtx = &rubble->vtx[chunk * 8];
    Vec3f ends[2] = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
    Vec3f along;
    f32 thick = 0.0f;
    f32 length;
    f32 t;
    s32 i;

    // They are longest from the near end to the far end.
    for (i = 0; i < 8; i++) {
        Vec3f* end = &ends[i >> 2];

        end->x += vtx[i].v.ob[0] * (0.25f / RUBBLE_SCALE);
        end->y += vtx[i].v.ob[1] * (0.25f / RUBBLE_SCALE);
        end->z += vtx[i].v.ob[2] * (0.25f / RUBBLE_SCALE);
    }
    for (i = 0; i < 8; i++) {
        Vec3f corner = { vtx[i].v.ob[0] / RUBBLE_SCALE, vtx[i].v.ob[1] / RUBBLE_SCALE, vtx[i].v.ob[2] / RUBBLE_SCALE };

        thick = MAX(thick, Math_Vec3f_DistXYZ(&corner, &ends[i >> 2]));
    }
    Math_Vec3f_Diff(&ends[1], &ends[0], &along);
    length = SQ(along.x) + SQ(along.y) + SQ(along.z);
    t = ((eye->x - ends[0].x) * along.x) + ((eye->y - ends[0].y) * along.y) + ((eye->z - ends[0].z) * along.z);
    t = (length > 0.01f) ? CLAMP(t / length, 0.0f, 1.0f) : 0.0f;
    ends[0].x += along.x * t;
    ends[0].y += along.y * t;
    ends[0].z += along.z * t;
    return Math_Vec3f_DistXYZ(&ends[0], (Vec3f*)eye) < (thick + EYE_ROOM);
}

static void DrawPieces(PlayState* play, Rubble* rubble, const Vec3f* pos) {
    Vec3f eye;
    u32 hidden = 0;
    s32 i;
    s32 k;

    Math_Vec3f_Diff(&play->view.eye, (Vec3f*)pos, &eye);
    if ((SQ(eye.x) + SQ(eye.y) + SQ(eye.z)) < SQ(rubble->radius + 40.0f)) {
        for (i = 0; i < rubble->count; i++) {
            if (IsInEye(rubble, i, &eye)) {
                hidden |= 1 << i;
            }
        }
    }
    OPEN_DISPS(play->state.gfxCtx);
    if (hidden == 0) {
        gSPDisplayList(POLY_OPA_DISP++, rubble->dl);
    } else {
        for (i = 0; i < rubble->count; i++) {
            if (hidden & (1 << i)) {
                continue;
            }
            gSPVertex(POLY_OPA_DISP++, &rubble->vtx[i * 8], 8, 0);
            for (k = 0; k < 6; k++) {
                gSP2Triangles(POLY_OPA_DISP++, sFaces[k][0], sFaces[k][1], sFaces[k][2], 0, sFaces[k][0], sFaces[k][2],
                              sFaces[k][3], 0);
            }
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawRemains(PlayState* play, u8 light) {
    u32 id;
    s32 isStone;
    s32 k;
    s32 i;

    if (sGrainTex[1] == 0) {
        MakeGrain();
    }
    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_25);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_LIGHTING);
    gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPLoadTextureBlock(POLY_OPA_DISP++, sGrainTex, G_IM_FMT_I, G_IM_SIZ_8b, GRAIN_SIZE, GRAIN_SIZE, 0, G_TX_WRAP, G_TX_WRAP, 5, 5,
                        G_TX_NOLOD, G_TX_NOLOD);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, SHADE, 0, 0, 0, 0, 1, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, light, light, light, 255);
    gEXMatrixGroupNoInterpolate(POLY_OPA_DISP++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    for (isStone = 0; isStone < 2; isStone++) {
        for (i = 0; i < MAX_RUBBLE; i++) {
            Rubble* rubble = &sRubble[i];
            Vec3f pos = rubble->pos;

            if ((rubble->scene != play->sceneId) || (rubble->isStone != isStone)) {
                continue;
            }
            pos.y += rubble->drop;
            id = GetPlaceId(RUBBLE_MTX_ID, i, &rubble->pos);
            if ((rubble->falling != 0) || (rubble->drop != 0.0f)) {
                StartSmooth(play, id);
                if (LoadNearerMatrix(play, &pos, rubble->radius, RUBBLE_SCALE, 2600.0f, 1.0f)) {
                    DrawPieces(play, rubble, &pos);
                }
                EndSmooth(play);
            } else {
                POLY_OPA_DISP = FocusView_Still(POLY_OPA_DISP, id);
                if (LoadNearerMatrix(play, &pos, rubble->radius, RUBBLE_SCALE, 2600.0f, 1.0f)) {
                    DrawPieces(play, rubble, &pos);
                }
            }
        }
        if (!isStone) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPLoadTextureBlock(POLY_OPA_DISP++, sStoneTex, G_IM_FMT_I, G_IM_SIZ_8b, GRAIN_SIZE, GRAIN_SIZE, 0, G_TX_WRAP, G_TX_WRAP,
                                5, 5, G_TX_NOLOD, G_TX_NOLOD);
        }
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    // Stones first, because that texture is still there. Then planks, and then leaves, cloth and shards, without one.
    for (k = 0; k < (DEBRIS_SHAPES * MAX_DEBRIS); k++) {
        Debris* debris = &sDebris[k % MAX_DEBRIS];
        s32 shape = k / MAX_DEBRIS;
        f32 dx = debris->pos.x - play->view.eye.x;
        f32 dy = debris->pos.y - play->view.eye.y;
        f32 dz = debris->pos.z - play->view.eye.z;
        f32 scale = 0.01f * MIN(debris->life / 15.0f, 1.0f);
        f32 glint;

        if (k == (DEBRIS_PLANK * MAX_DEBRIS)) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPLoadTextureBlock(POLY_OPA_DISP++, sGrainTex, G_IM_FMT_I, G_IM_SIZ_8b, GRAIN_SIZE, GRAIN_SIZE, 0, G_TX_WRAP, G_TX_WRAP,
                                5, 5, G_TX_NOLOD, G_TX_NOLOD);
        } else if (k == (DEBRIS_SHRED * MAX_DEBRIS)) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetCombineLERP(POLY_OPA_DISP++, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
        }
        if ((debris->life == 0) || (debris->shape != shape) || ((SQ(dx) + SQ(dy) + SQ(dz)) > SQ(1500.0f)) ||
            (((dx * (play->view.at.x - play->view.eye.x)) + (dy * (play->view.at.y - play->view.eye.y)) +
              (dz * (play->view.at.z - play->view.eye.z))) < 0.0f)) {
            continue;
        }
        Matrix_Translate(debris->pos.x, debris->pos.y, debris->pos.z, MTXMODE_NEW);
        Matrix_RotateYS(debris->rot.y, MTXMODE_APPLY);
        Matrix_RotateXS(debris->rot.x, MTXMODE_APPLY);
        Matrix_Scale(debris->size.x * scale, debris->size.y * scale, debris->size.z * scale, MTXMODE_APPLY);
        glint = (debris->gloss != 0) ? GetGlint(play, debris, dx, dy, dz) : 0.0f;
        id = DEBRIS_MTX_ID + ((debris - sDebris) * 2) + (debris->generation & 1);
        if (debris->isResting && (debris->life > 15)) {
            POLY_OPA_DISP = FocusView_Still(POLY_OPA_DISP, id);
        } else {
            gEXMatrixGroupDecomposed(POLY_OPA_DISP++, id, G_EX_NOPUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE,
                                     G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP,
                                     G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR,
                                     G_EX_EDIT_NONE);
        }
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, LERPIMP((debris->color.r * light) >> 8, 255, glint),
                        LERPIMP((debris->color.g * light) >> 8, 255, glint), LERPIMP((debris->color.b * light) >> 8, 255, glint), 255);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, sDebrisDLs[debris->shape]);
    }
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    CLOSE_DISPS(play->state.gfxCtx);
}

// Blood is painted over the craters, which would make them look flat. This puts their dark middle and broken rim back, but
// lets some of the blood through, as if it has soaked in. Without blood it changes almost nothing.
void Destruction_DrawOverBlood(PlayState* play) {
    u8 light = 255.0f * GetBrightness(play);
    s32 isReady = false;
    s32 i;

    if (!sIsReady || !Destruction_IsEnabled()) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_CRATERS; i++) {
        Crater* crater = &sCraters[i];

        // The middle of soot is see-through. That is flat anyway.
        if ((crater->scene != play->sceneId) || (crater->vtx[0].v.cn[3] != 255)) {
            continue;
        }
        if (!isReady) {
            gDPPipeSync(POLY_OPA_DISP++);
            gSPClearGeometryMode(POLY_OPA_DISP++, G_LIGHTING | G_FOG | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
            gSPSetGeometryMode(POLY_OPA_DISP++, G_SHADE | G_SHADING_SMOOTH | G_ZBUFFER | G_CULL_BACK);
            gDPSetCombineLERP(POLY_OPA_DISP++, SHADE, 0, PRIMITIVE, 0, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0,
                              COMBINED);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, light, light, light, 165);
            gDPSetRenderMode(POLY_OPA_DISP++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
            isReady = true;
        }
        StartSmooth(play, GetPlaceId(CRATER_MTX_ID, MAX_CRATERS + i, &crater->pos));
        if (LoadNearerMatrix(play, &crater->pos, crater->radius * 2.0f, CRATER_SCALE, 2600.0f, 0.995f)) {
            gSPDisplayList(POLY_OPA_DISP++, crater->dl[sHoleSide]);
        }
        EndSmooth(play);
    }
    if (isReady) {
        gDPPipeSync(POLY_OPA_DISP++);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_FOG);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void Destruction_Draw(PlayState* play) {
    u8 light = 255.0f * GetBrightness(play);
    s32 hasMarks = false;
    s32 hasRemains = false;
    s32 i;

    if (!sIsReady || !Destruction_IsEnabled() || (gSaveContext.gameMode != GAMEMODE_NORMAL)) {
        return;
    }
    for (i = 0; i < MAX_HOLE_GROUPS; i++) {
        hasMarks |= sHoles[i].scene == play->sceneId;
    }
    for (i = 0; i < MAX_CRATERS; i++) {
        hasMarks |= sCraters[i].scene == play->sceneId;
    }

    for (i = 0; (i < MAX_RUBBLE) && !hasRemains; i++) {
        hasRemains = sRubble[i].scene == play->sceneId;
    }
    for (i = 0; (i < MAX_DEBRIS) && !hasRemains; i++) {
        hasRemains = sDebris[i].life != 0;
    }
    Carve_Draw(play, light);
    if (!hasMarks && !hasRemains) {
        return;
    }

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    if (hasMarks) {
        POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
        // Without fog, which would use the transparency of the corners for itself
        gSPClearGeometryMode(POLY_OPA_DISP++, G_LIGHTING | G_FOG | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_SHADE | G_SHADING_SMOOTH | G_ZBUFFER | G_CULL_BACK);
        gDPSetCombineLERP(POLY_OPA_DISP++, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, light, light, light, 255);
        gDPSetRenderMode(POLY_OPA_DISP++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
        gEXMatrixGroupNoInterpolate(POLY_OPA_DISP++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
        sHoleSide ^= 1;
        for (i = 0; i < MAX_CRATERS; i++) {
            Crater* crater = &sCraters[i];

            if (crater->scene != play->sceneId) {
                continue;
            }
            StartSmooth(play, GetPlaceId(CRATER_MTX_ID, i, &crater->pos));
            if (LoadNearerMatrix(play, &crater->pos, crater->radius * 2.0f, CRATER_SCALE, 2600.0f, 0.995f)) {
                DeepenCrater(play, crater, sHoleSide);
                gSPDisplayList(POLY_OPA_DISP++, crater->dl[sHoleSide]);
            }
            EndSmooth(play);
        }
        gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
        for (i = 0; i < MAX_HOLE_GROUPS; i++) {
            HoleGroup* group = &sHoles[i];

            if (group->scene != play->sceneId) {
                continue;
            }
            StartSmooth(play, GetPlaceId(HOLE_MTX_ID, i, &group->origin));
            if (LoadNearerMatrix(play, &group->origin, group->radius, HOLE_SCALE, 1500.0f, 0.995f)) {
                MoveBottoms(play, group, sHoleSide);
                gSPDisplayList(POLY_OPA_DISP++, group->dl[sHoleSide]);
            }
            EndSmooth(play);
        }
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
        gDPPipeSync(POLY_OPA_DISP++);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    }

    if (hasRemains) {
        DrawRemains(play, light);
    }
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}
