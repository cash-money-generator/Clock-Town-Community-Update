#include "base.h"
#include "link.h"
#include "texture_noise.h"
#include "recompconfig.h"
#include "rt64_extended_gbi.h"
#include "carve.h"
#include "ground_grid.h"

// Real holes in the area itself. An explosion takes a jagged ball out of everything that is drawn, and out of everything
// that can be bumped into. Where there was something solid, the inside of the ball becomes the broken wall. A wall that is
// thin enough opens up completely.
//
// The area stays in its own memory. A command that draws a triangle that was hit is replaced by one that draws what is
// left of it instead, so that all of its textures and colors stay the way they were. What is left of the invisible walls
// is a moving object (one that never moves), because those are the only ones that can be added later on.

#define MAX_VERTS 42
#define MAX_EDGES 120
#define MAX_FACES 80
#define MAX_POINTS 18
#define MAX_NEAR 2500
#define MAX_WAS 1500
#define MAX_OLD 40
#define MAX_PARTS 96
#define MAX_TRIS 16000
#define MAX_PATCHES 2000
#define MAX_RUNS 6
#define POOL_SIZE 0x120000
#define MAX_MADE 96
#define MAX_BLASTS (MAX_MADE + 16) // With some room for those of other players
#define MAX_COL_POLYS 9000
#define MAX_CHUNKS 16
#define KEPT_FREE 12 // Of the moving things that can be bumped into. The game has room for 50.
#define CHUNK_POLYS 1100
#define CHUNK_VERTS 1200
#define BLAST_POLYS 620 // More than one explosion ever needs
#define DYNA_POLYS (GAME_POLYS + MAX_COL_POLYS)
#define DYNA_VERTS 8191 // The game can't count further
#define GAME_POLYS 640 // For the game's own moving things
#define GAME_VERTS 640
#define BOX_SIZE 1.38f // Compared to the ball
#define EPSILON 0.01f
#define TEXTURE_SIZE 64

#ifndef CARVE_CMD
#define CARVE_CMD Gfx
#endif

typedef struct {
    s32 numVerts;
    s32 numEdges;
    s32 numFaces;
    Vec3f dirs[MAX_VERTS];
    u8 edges[MAX_EDGES][2];
    u8 faces[MAX_FACES][3];
    s16 faceEdges[MAX_FACES][3]; // Starts at 1, and is negative if it goes the other way
} Ball;

// Everything is relative to the center from here on.
typedef struct {
    Ball* ball;
    Vec3f center;
    Vec3f min;
    Vec3f max;
    Vec3f verts[MAX_VERTS];
    Vec3f edges[MAX_EDGES]; // Planes through the center
    Vec3f normals[MAX_FACES];
    f32 dists[MAX_FACES];
    f32 inside; // A round ball that fits in it
    f32 outside; // And one that it fits in
} Cutter;

typedef struct {
    Vec3f pos;
    f32 tc[2];
    f32 color[4];
} Point;

typedef struct {
    s32 count;
    Point points[MAX_POINTS];
} Shape;

// A triangle that is close enough, the way it was before this explosion
typedef struct {
    Vec3f pos[3];
    Vec3f normal;
    Vec3f min;
    Vec3f max;
    f32 dist;
    u8 isSolid;
    u8 isCut;
    u8 isKept; // The edge of the area, which can't be broken
    u8 isInside; // Of an older hole
} Near;

typedef struct {
    Vec3f pos[3];
    s16 tc[3][2];
    u8 color[3][4];
    s16 next;
    u8 isSolid;
    u8 isLit; // The color is the direction it faces instead
} LeftTri;

typedef struct {
    CARVE_CMD* cmd; // What it replaces. NULL for the inside of a hole
    u32 words[2];   // What was there
    u32 addrs[MAX_RUNS];
    u8 firsts[MAX_RUNS];
    u8 counts[MAX_RUNS];
    u8 numRuns;
    u8 isUsed;
    u8 isDirty;
    u8 isClear;
    u8 isSolid;
    u8 isWater; // See flood.h
    u8 material;
    s16 first;
    s16 nextFound; // See FindPatch
    Vec3f center;
    f32 radius;
    Gfx* dl;
    s16 was[2][3][3]; // The triangles that were there before the first explosion
    u8 numWas;
    // Those that aren't solid are only there to know what they were part of.
} Patch;

#define BURIED_UNKNOWN 0
#define BURIED 1
#define NOT_BURIED 2

typedef struct {
    s16 scene; // -1 if it's empty
    s8 room;
    u8 material;
    u8 isGround;
    u8 isDrawn;
    u8 isSolid; // Whether the collision was done. That stays the same in other rooms of the area.
    u8 isFine;
    u8 isBuried; // The center is in an older hole, where it was solid before that. BURIED_UNKNOWN until it was made once
    u32 seed;
    u32 time;
    Vec3f center;
    Vec3f normal;
    f32 radius;
    f32 floorY;
    u8 known; // See link.h
    u8 wait;  // Before it's told
} Blast;

typedef struct {
    Vec3f pos[3]; // Only rounded for the game itself. Doing that after every cut left gaps to fall through.
    u16 type;
    u16 flagsA;
    u16 flagsB;
    s16 next;
} ColPoly;

typedef struct {
    s16 first;
    s16 count;
    u8 isUsed;
    u8 isDirty;
    Vec3f center;
    DynaPolyActor actor;
    CollisionHeader header;
    CollisionPoly polys[CHUNK_POLYS];
    Vec3s verts[CHUNK_VERTS];
} Chunk;

#define MAX_TAKEN 1200
#define NUM_FOUND 1024

// Everything that was broken
typedef struct {
    LeftTri tris[MAX_TRIS];
    s16 freeTri;
    s32 trisLeft;
    Patch patches[MAX_PATCHES];
    s32 patchCount;
    s16 found[NUM_FOUND];
    ColPoly colPolys[MAX_COL_POLYS];
    s16 freeColPoly;
    s32 colPolysLeft;
    Chunk chunks[MAX_CHUNKS];
    s16 taken[MAX_TAKEN]; // From the area itself, with the flags they had
    u16 takenFlags[MAX_TAKEN];
    s32 takenCount;
} World;

// There are two: the one that is there now, and one to make the next in. When old holes have to be filled up again, all
// others have to be made once more, and that is too much to do at once. So it's done bit by bit where nobody sees it.
static World sWorlds[2];
static World* sWorld = &sWorlds[0];
static s32 sIsNext; // Working on the next one

#define sTris (sWorld->tris)
#define sFreeTri (sWorld->freeTri)
#define sTrisLeft (sWorld->trisLeft)
#define sPatches (sWorld->patches)
#define sPatchCount (sWorld->patchCount)
#define sColPolys (sWorld->colPolys)
#define sFreeColPoly (sWorld->freeColPoly)
#define sColPolysLeft (sWorld->colPolysLeft)
#define sChunks (sWorld->chunks)
#define sTaken (sWorld->taken)
#define sTakenFlags (sWorld->takenFlags)
#define sTakenCount (sWorld->takenCount)

static Ball sBalls[2]; // A simple one for collision, and the one that is seen
static Cutter sCutter;
static Near sNear[MAX_NEAR];
static s32 sNearCount;
static u64 sPools[2][POOL_SIZE / 8];
static s32 sPool;
static u32 sPoolUsed;
static u32 sFlipFrame;
static Blast sBlasts[MAX_BLASTS];
static s32 sBlastCount;
static CollisionPoly sDynaPolys[DYNA_POLYS];
static Vec3s sDynaVerts[DYNA_VERTS];
static SSNode sDynaNodes[DYNA_POLYS + 500];
static u8 sTextures[3][TEXTURE_SIZE * TEXTURE_SIZE] __attribute__((aligned(8)));

static s32 sIsReady;
static s32 sIsBlank = true; // Nothing in this area has been changed
static s32 sIsOn;
static void* sRoom;
static s32 sRoomNum;
static u32 sSeed;
static Vec3f sRim[24]; // Where the last hole meets the surface
static s32 sRimCount;
static u32 sCutId;
static s32 sIsFindingWater; // Instead of cutting anything

// For the test, which has no way of seeing it otherwise
s32 gCarveStats[8];

void Carve_Update(PlayState* play);

s32 Carve_IsEnabled(void) {
    return (GET_SETTING(u32, "terrain") != 0) && Destruction_IsEnabled();
}

static f32 Random(f32 min, f32 max) {
    sSeed = (sSeed * 1664525) + 1013904223;
    return min + (((sSeed >> 8) & 0xFFFF) * (max - min) / 65535.0f);
}

static f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static void Cross(const Vec3f* a, const Vec3f* b, Vec3f* out) {
    Vec3f result;

    result.x = (a->y * b->z) - (a->z * b->y);
    result.y = (a->z * b->x) - (a->x * b->z);
    result.z = (a->x * b->y) - (a->y * b->x);
    *out = result;
}

static void Sub(const Vec3f* a, const Vec3f* b, Vec3f* out) {
    out->x = a->x - b->x;
    out->y = a->y - b->y;
    out->z = a->z - b->z;
}

static f32 Normalize(Vec3f* v) {
    f32 length = sqrtf(Dot(v, v));

    if (length > 0.0001f) {
        v->x /= length;
        v->y /= length;
        v->z /= length;
    }
    return length;
}

// Making the ball

static s32 FindEdge(Ball* ball, s32 a, s32 b) {
    s32 low = MIN(a, b);
    s32 high = MAX(a, b);
    s32 i;

    for (i = 0; i < ball->numEdges; i++) {
        if ((ball->edges[i][0] == low) && (ball->edges[i][1] == high)) {
            break;
        }
    }
    if (i == ball->numEdges) {
        ball->edges[i][0] = low;
        ball->edges[i][1] = high;
        ball->numEdges++;
    }
    return (a < b) ? (i + 1) : -(i + 1);
}

static void FindEdges(Ball* ball) {
    s32 i;
    s32 k;

    ball->numEdges = 0;
    for (i = 0; i < ball->numFaces; i++) {
        for (k = 0; k < 3; k++) {
            ball->faceEdges[i][k] = FindEdge(ball, ball->faces[i][k], ball->faces[i][(k + 1) % 3]);
        }
    }
}

static void MakeBalls(void) {
    static const s8 sVerts[12][3] = { { -1, 2, 0 }, { 1, 2, 0 }, { -1, -2, 0 }, { 1, -2, 0 }, { 0, -1, 2 }, { 0, 1, 2 },
                                      { 0, -1, -2 }, { 0, 1, -2 }, { 2, 0, -1 }, { 2, 0, 1 }, { -2, 0, -1 }, { -2, 0, 1 } };
    static const u8 sFaces[20][3] = { { 0, 11, 5 }, { 0, 5, 1 },  { 0, 1, 7 },   { 0, 7, 10 }, { 0, 10, 11 },
                                      { 1, 5, 9 },  { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
                                      { 3, 9, 4 },  { 3, 4, 2 },  { 3, 2, 6 },   { 3, 6, 8 },  { 3, 8, 9 },
                                      { 4, 9, 5 },  { 2, 4, 11 }, { 6, 2, 10 },  { 8, 6, 7 },  { 9, 8, 1 } };
    Ball* coarse = &sBalls[0];
    Ball* fine = &sBalls[1];
    s32 i;
    s32 k;

    coarse->numVerts = 12;
    coarse->numFaces = 20;
    for (i = 0; i < 12; i++) {
        // 2 stands for the golden ratio.
        coarse->dirs[i].x = (ABS_ALT(sVerts[i][0]) == 2) ? (sVerts[i][0] * 0.809017f) : sVerts[i][0];
        coarse->dirs[i].y = (ABS_ALT(sVerts[i][1]) == 2) ? (sVerts[i][1] * 0.809017f) : sVerts[i][1];
        coarse->dirs[i].z = (ABS_ALT(sVerts[i][2]) == 2) ? (sVerts[i][2] * 0.809017f) : sVerts[i][2];
        Normalize(&coarse->dirs[i]);
        fine->dirs[i] = coarse->dirs[i];
    }
    for (i = 0; i < 20; i++) {
        for (k = 0; k < 3; k++) {
            coarse->faces[i][k] = sFaces[i][k];
        }
    }
    FindEdges(coarse);

    // Every edge gets another corner in its middle, and every face becomes four.
    fine->numVerts = 12 + coarse->numEdges;
    fine->numFaces = 0;
    for (i = 0; i < coarse->numEdges; i++) {
        Vec3f* a = &coarse->dirs[coarse->edges[i][0]];
        Vec3f* b = &coarse->dirs[coarse->edges[i][1]];
        Vec3f* dir = &fine->dirs[12 + i];

        dir->x = a->x + b->x;
        dir->y = a->y + b->y;
        dir->z = a->z + b->z;
        Normalize(dir);
    }
    for (i = 0; i < 20; i++) {
        u8 middle[3];

        for (k = 0; k < 3; k++) {
            middle[k] = 11 + ABS_ALT(coarse->faceEdges[i][k]);
        }
        for (k = 0; k < 3; k++) {
            fine->faces[fine->numFaces][0] = sFaces[i][k];
            fine->faces[fine->numFaces][1] = middle[k];
            fine->faces[fine->numFaces][2] = middle[(k + 2) % 3];
            fine->numFaces++;
        }
        for (k = 0; k < 3; k++) {
            fine->faces[fine->numFaces][k] = middle[k];
        }
        fine->numFaces++;
    }
    FindEdges(fine);
}

// The same explosion always makes the same ball. The simple one has some of the corners of the other.
static void MakeCutter(const Blast* blast, s32 isFine) {
    Cutter* cutter = &sCutter;
    Ball* ball = &sBalls[isFine ? 1 : 0];
    f32 height = blast->isGround ? 0.42f : 1.0f;
    f32 size = blast->radius * BOX_SIZE;
    f32 bottom = MIN(blast->floorY + 1.5f - blast->center.y, -3.0f);
    f32 sinY;
    f32 cosY;
    f32 sinP;
    f32 cosP;
    s16 yaw;
    s16 pitch;
    s32 i;

    sCutId++;
    sSeed = blast->seed;
    cutter->ball = ball;
    cutter->center = blast->center;
    // Turned at random, and never exactly level with something else. That would be impossible to cut properly.
    yaw = Random(-32768.0f, 32767.0f);
    pitch = Random(-32768.0f, 32767.0f);
    bottom += Random(-0.4f, 0.4f);
    cutter->center.x += Random(-0.4f, 0.4f);
    cutter->center.y += Random(-0.4f, 0.4f);
    cutter->center.z += Random(-0.4f, 0.4f);
    sinY = Math_SinS(yaw);
    cosY = Math_CosS(yaw);
    sinP = Math_SinS(pitch);
    cosP = Math_CosS(pitch);
    for (i = 0; i < ball->numVerts; i++) {
        Vec3f dir = ball->dirs[i];
        f32 turned = (dir.y * cosP) - (dir.z * sinP);

        f32 radius = blast->radius * (blast->isGround ? Random(0.86f, 1.12f) : Random(0.74f, 1.17f));
        Vec3f* vert = &cutter->verts[i];

        dir.z = (dir.y * sinP) + (dir.z * cosP);
        dir.y = turned;
        vert->x = ((dir.x * cosY) + (dir.z * sinY)) * radius;
        vert->y = dir.y * radius * height;
        vert->z = ((dir.z * cosY) - (dir.x * sinY)) * radius;
        if (!blast->isGround) {
            // A hole in a wall doesn't go into the ground.
            vert->y = MAX(vert->y, bottom);
        }
    }
    for (i = 0; i < ball->numEdges; i++) {
        Cross(&cutter->verts[ball->edges[i][0]], &cutter->verts[ball->edges[i][1]], &cutter->edges[i]);
        Normalize(&cutter->edges[i]);
    }
    cutter->outside = 0.0f;
    for (i = 0; i < ball->numVerts; i++) {
        cutter->outside = MAX(cutter->outside, sqrtf(Dot(&cutter->verts[i], &cutter->verts[i])));
    }
    cutter->inside = blast->radius;
    for (i = 0; i < ball->numFaces; i++) {
        Vec3f* a = &cutter->verts[ball->faces[i][0]];
        Vec3f ab;
        Vec3f ac;

        Sub(&cutter->verts[ball->faces[i][1]], a, &ab);
        Sub(&cutter->verts[ball->faces[i][2]], a, &ac);
        Cross(&ab, &ac, &cutter->normals[i]);
        Normalize(&cutter->normals[i]);
        cutter->dists[i] = Dot(&cutter->normals[i], a);
        cutter->inside = MAX(MIN(cutter->inside, cutter->dists[i]), 0.0f);
        if (cutter->dists[i] < 0.05f) {
            gCarveStats[0]++; // Inside out
        }
    }
    cutter->max.x = cutter->max.z = size;
    cutter->min.x = cutter->min.z = -size;
    cutter->max.y = size * height;
    cutter->min.y = blast->isGround ? (-size * height) : MAX(-size, bottom - 0.5f);
}

// Cutting

// A lot faster than copying all of the empty places too
static void Copy(Shape* out, const Shape* in) {
    s32 i;

    out->count = in->count;
    for (i = 0; i < in->count; i++) {
        out->points[i] = in->points[i];
    }
}

// Points on the line go to both sides.
static void Split(const Shape* shape, const f32* dists, Shape* over, Shape* under) {
    s32 i;

    over->count = under->count = 0;
    for (i = 0; i < shape->count; i++) {
        s32 next = (i + 1) % shape->count;
        const Point* from = &shape->points[i];

        if ((dists[i] > -EPSILON) && (over->count < MAX_POINTS)) {
            over->points[over->count++] = *from;
        }
        if ((dists[i] < EPSILON) && (under->count < MAX_POINTS)) {
            under->points[under->count++] = *from;
        }
        if (((dists[i] >= EPSILON) && (dists[next] <= -EPSILON)) || ((dists[i] <= -EPSILON) && (dists[next] >= EPSILON))) {
            const Point* to = &shape->points[next];
            const f32* a = &from->pos.x;
            const f32* b = &to->pos.x;
            f32 t = dists[i] / (dists[i] - dists[next]);
            Point middle;
            f32* out = &middle.pos.x;
            s32 k;

            for (k = 0; k < (s32)(sizeof(Point) / sizeof(f32)); k++) {
                out[k] = a[k] + ((b[k] - a[k]) * t);
            }
            if (over->count < MAX_POINTS) {
                over->points[over->count++] = middle;
            }
            if (under->count < MAX_POINTS) {
                under->points[under->count++] = middle;
            }
        }
    }
}

// The same if only one side is needed. Returns false if all of it is on that side, and out stays empty.
static s32 SplitOver(const Shape* shape, const f32* dists, Shape* over) {
    s32 i;

    for (i = 0; i < shape->count; i++) {
        if (dists[i] <= -EPSILON) {
            break;
        }
    }
    if (i == shape->count) {
        return false;
    }
    over->count = 0;
    for (i = 0; i < shape->count; i++) {
        s32 next = ((i + 1) == shape->count) ? 0 : (i + 1);
        const Point* from = &shape->points[i];

        if ((dists[i] > -EPSILON) && (over->count < MAX_POINTS)) {
            over->points[over->count++] = *from;
        }
        if ((((dists[i] >= EPSILON) && (dists[next] <= -EPSILON)) || ((dists[i] <= -EPSILON) && (dists[next] >= EPSILON))) &&
            (over->count < MAX_POINTS)) {
            const f32* a = &from->pos.x;
            const f32* b = &shape->points[next].pos.x;
            f32 t = dists[i] / (dists[i] - dists[next]);
            f32* out = &over->points[over->count++].pos.x;
            s32 k;

            for (k = 0; k < (s32)(sizeof(Point) / sizeof(f32)); k++) {
                out[k] = a[k] + ((b[k] - a[k]) * t);
            }
        }
    }
    return true;
}

// Whether a triangle doesn't come closer to the center than this
static s32 IsOutside(const Vec3f* a, const Vec3f* b, const Vec3f* c, f32 radius) {
    const Vec3f* corners[3];
    Vec3f ab;
    Vec3f ac;
    Vec3f normal;
    f32 radiusSq = SQ(radius);
    f32 dist;
    s32 isInside = true;
    s32 i;

    corners[0] = a;
    corners[1] = b;
    corners[2] = c;
    Sub(b, a, &ab);
    Sub(c, a, &ac);
    Cross(&ab, &ac, &normal);
    dist = Dot(&normal, a);
    if (SQ(dist) >= (radiusSq * Dot(&normal, &normal))) {
        return true; // So is its whole plane.
    }
    for (i = 0; i < 3; i++) {
        const Vec3f* from = corners[i];
        const Vec3f* to = corners[(i == 2) ? 0 : (i + 1)];
        Vec3f edge;
        Vec3f cross;
        f32 along;
        f32 length;

        if (Dot(from, from) < radiusSq) {
            return false;
        }
        Sub(to, from, &edge);
        along = -Dot(from, &edge);
        length = Dot(&edge, &edge);
        if ((along > 0.0f) && (along < length) && (((Dot(from, from) * length) - SQ(along)) < (radiusSq * length))) {
            return false; // Somewhere halfway this side
        }
        Cross(from, &edge, &cross);
        isInside &= (Dot(&cross, &normal) >= 0.0f);
    }
    return !isInside; // It could still go around the center.
}

static f32 GetArea(const Shape* shape) {
    Vec3f sum = { 0.0f, 0.0f, 0.0f };
    s32 i;

    for (i = 2; i < shape->count; i++) {
        Vec3f a;
        Vec3f b;
        Vec3f cross;

        Sub(&shape->points[i - 1].pos, &shape->points[0].pos, &a);
        Sub(&shape->points[i].pos, &shape->points[0].pos, &b);
        Cross(&a, &b, &cross);
        sum.x += cross.x;
        sum.y += cross.y;
        sum.z += cross.z;
    }
    return 0.5f * sqrtf(Dot(&sum, &sum));
}

#define MAX_KEPT 96
static Shape sKept[MAX_KEPT];
static s32 sKeptCount;

static void Keep(const Shape* shape) {
    if ((shape->count >= 3) && (sKeptCount < MAX_KEPT) && (GetArea(shape) > 0.05f)) {
        Copy(&sKept[sKeptCount++], shape);
    }
}

static s32 IsSamePoint(const Point* a, const Point* b) {
    return (fabsf(a->pos.x - b->pos.x) < 0.03f) && (fabsf(a->pos.y - b->pos.y) < 0.03f) &&
           (fabsf(a->pos.z - b->pos.z) < 0.03f);
}

// Whether it turns the right way at the middle point
static s32 IsBentOut(const Point* a, const Point* b, const Point* c, const Vec3f* normal) {
    Vec3f from;
    Vec3f to;
    Vec3f cross;

    Sub(&b->pos, &a->pos, &from);
    Sub(&c->pos, &b->pos, &to);
    Cross(&from, &to, &cross);
    return Dot(&cross, normal) > -0.02f * (sqrtf(Dot(&from, &from)) + sqrtf(Dot(&to, &to)));
}

// Puts two pieces that lie next to each other together, if that makes a shape without dents.
static s32 Join(Shape* a, const Shape* b, const Vec3f* normal) {
    static Shape sJoined;
    s32 i;
    s32 k;

    if ((a->count + b->count - 2) > MAX_POINTS) {
        return false;
    }
    for (i = 0; i < a->count; i++) {
        s32 iNext = (i + 1) % a->count;

        for (k = 0; k < b->count; k++) {
            s32 kNext = (k + 1) % b->count;
            s32 n;

            if (!IsSamePoint(&a->points[i], &b->points[kNext]) || !IsSamePoint(&a->points[iNext], &b->points[k])) {
                continue;
            }
            if (!IsBentOut(&a->points[(i + a->count - 1) % a->count], &a->points[i], &b->points[(kNext + 1) % b->count],
                           normal) ||
                !IsBentOut(&b->points[(k + b->count - 1) % b->count], &a->points[iNext],
                           &a->points[(iNext + 1) % a->count], normal)) {
                return false;
            }
            sJoined.count = 0;
            for (n = 0; n < a->count; n++) {
                sJoined.points[sJoined.count++] = a->points[(iNext + n) % a->count];
            }
            for (n = 1; n < (b->count - 1); n++) {
                sJoined.points[sJoined.count++] = b->points[(kNext + n) % b->count];
            }
            Copy(a, &sJoined);
            return true;
        }
    }
    return false;
}

static void JoinKept(const Vec3f* normal) {
    s32 i;
    s32 k;

    for (i = 0; i < sKeptCount; i++) {
        for (k = i + 1; k < sKeptCount; k++) {
            if (Join(&sKept[i], &sKept[k], normal)) {
                Copy(&sKept[k], &sKept[--sKeptCount]);
                k = i; // It may fit to the ones before it now
            }
        }
    }
}

// Starts in the corner that gives the least thin triangles.
static s32 FindFanStart(const Shape* shape) {
    s32 best = 0;
    f32 bestSize = -1.0f;
    s32 i;
    s32 k;

    if (shape->count == 3) {
        return 0;
    }
    for (i = 0; i < shape->count; i++) {
        f32 smallest = 100000000.0f;

        for (k = 2; k < shape->count; k++) {
            Vec3f a;
            Vec3f b;
            Vec3f cross;
            f32 size;

            Sub(&shape->points[(i + k - 1) % shape->count].pos, &shape->points[i].pos, &a);
            Sub(&shape->points[(i + k) % shape->count].pos, &shape->points[i].pos, &b);
            Cross(&a, &b, &cross);
            size = Dot(&cross, &cross);
            smallest = MIN(smallest, size);
        }
        if (smallest > bestSize) {
            bestSize = smallest;
            best = i;
        }
    }
    return best;
}

// What is left of a triangle ends up in sKept. Returns false if the ball doesn't touch it.
static s32 sIsInner; // Keeps what is in the ball instead of what is around it

static s32 Cut(const Shape* triangle, f32 dist) {
    static Shape sInside;
    static Shape sOver;
    static Shape sUnder;
    static f32 sSides[MAX_EDGES][MAX_POINTS];
    Cutter* cutter = &sCutter;
    Ball* ball = cutter->ball;
    f32 dists[MAX_POINTS];
    f32 removed = 0.0f;
    s32 axis;
    s32 i;
    s32 k;
    s32 n;

    sKeptCount = 0;
    if (fabsf(dist) > (cutter->max.x * (1.21f / BOX_SIZE))) {
        return false; // The box around it is hit, but not the ball itself.
    }
    for (i = 0; i < triangle->count; i++) {
        const Vec3f* pos = &triangle->points[i].pos;

        if (Dot(pos, pos) > SQ(cutter->inside)) {
            break;
        }
    }
    if (i == triangle->count) {
        if (sIsInner) {
            Keep(triangle);
        }
        return true; // All of it is gone.
    }
    // With a bit of room, so that this never makes a difference
    if ((triangle->count == 3) &&
        IsOutside(&triangle->points[0].pos, &triangle->points[1].pos, &triangle->points[2].pos, cutter->outside + 0.5f)) {
        return false;
    }
    Copy(&sInside, triangle);
    // Far away from the ball it stays in one piece.
    for (axis = 0; axis < 6; axis++) {
        s32 at = axis / 2;
        f32 limit = (axis & 1) ? -(&cutter->min.x)[at] : (&cutter->max.x)[at];
        f32 sign = (axis & 1) ? -1.0f : 1.0f;

        for (i = 0; i < sInside.count; i++) {
            dists[i] = ((&sInside.points[i].pos.x)[at] * sign) - limit;
        }
        Split(&sInside, dists, &sOver, &sUnder);
        if (!sIsInner) {
            Keep(&sOver);
        }
        Copy(&sInside, &sUnder);
        if (sInside.count < 3) {
            return false;
        }
    }

    for (i = 0; i < ball->numEdges; i++) {
        for (k = 0; k < sInside.count; k++) {
            sSides[i][k] = Dot(&cutter->edges[i], &sInside.points[k].pos);
        }
    }
    for (i = 0; i < ball->numFaces; i++) {
        static Shape sParts[2];
        const Shape* part = &sInside;

        // The part of it that is seen through this face from the center
        for (k = 0; k < 3; k++) {
            s32 edge = ball->faceEdges[i][k];
            f32 sign = (edge > 0) ? 1.0f : -1.0f;
            f32* sides = sSides[ABS_ALT(edge) - 1];

            for (n = 0; n < sInside.count; n++) {
                if ((sides[n] * sign) > EPSILON) {
                    break;
                }
            }
            if (n == sInside.count) {
                break;
            }
        }
        if (k < 3) {
            continue;
        }
        for (k = 0; (k < 3) && (part->count >= 3); k++) {
            s32 edge = ball->faceEdges[i][k];
            f32 sign = (edge > 0) ? 1.0f : -1.0f;
            Shape* over = (part == &sParts[0]) ? &sParts[1] : &sParts[0];

            for (n = 0; n < part->count; n++) {
                dists[n] = Dot(&cutter->edges[ABS_ALT(edge) - 1], &part->points[n].pos) * sign;
            }
            if (SplitOver(part, dists, over)) {
                part = over;
            }
        }
        if ((part->count < 3) || (GetArea(part) < 0.05f)) {
            continue;
        }
        for (n = 0; n < part->count; n++) {
            dists[n] = Dot(&cutter->normals[i], &part->points[n].pos) - cutter->dists[i];
        }
        Split(part, dists, &sOver, &sUnder);
        Keep(sIsInner ? &sUnder : &sOver);
        if (sUnder.count >= 3) {
            removed += GetArea(&sUnder);
        }
    }
    if (sKeptCount == MAX_KEPT) {
        return false; // Too many pieces to remember, so better leave it alone
    }
    if (removed <= 0.5f) {
        return false;
    }
    {
        Vec3f a;
        Vec3f b;
        Vec3f normal;

        Sub(&triangle->points[1].pos, &triangle->points[0].pos, &a);
        Sub(&triangle->points[2].pos, &triangle->points[0].pos, &b);
        Cross(&a, &b, &normal);
        Normalize(&normal);
        JoinKept(&normal);
    }
    return true;
}

static s32 IsClose(const Vec3f* min, const Vec3f* max) {
    Cutter* cutter = &sCutter;

    return (min->x < cutter->max.x) && (max->x > cutter->min.x) && (min->y < cutter->max.y) && (max->y > cutter->min.y) &&
           (min->z < cutter->max.z) && (max->z > cutter->min.z);
}

// A wall seen from its back, on the far side of what is being broken. Going through is only fine if there is a floor
// there. Without one it's the edge of the area.
static s32 IsWayOut(PlayState* play, const Near* near) {
    static Vec3f sLastNormal;
    static f32 sLastDist;
    static s32 sLastResult;
    static u32 sLastCut;
    CollisionPoly* poly;
    Vec3f pos;
    f32 floorY;
    f32 reach = near->dist + 24.0f;

    if ((sLastCut == sCutId) && (Dot(&sLastNormal, &near->normal) > 0.98f) &&
        (fabsf(sLastDist - near->dist) < 4.0f)) {
        return sLastResult;
    }
    pos.x = sCutter.center.x + (near->normal.x * reach);
    pos.y = sCutter.center.y + (near->normal.y * reach) + 5.0f;
    pos.z = sCutter.center.z + (near->normal.z * reach);
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
    sLastNormal = near->normal;
    sLastDist = near->dist;
    sLastCut = sCutId;
    sLastResult = (floorY > BGCHECK_Y_MIN) && (floorY > (pos.y - 600.0f));
    return sLastResult;
}

// Most of an area is too far away from an explosion, and one coordinate is usually enough to tell.
static s32 IsApart(f32 a, f32 b, f32 c, f32 min, f32 max) {
    return ((a >= max) && (b >= max) && (c >= max)) || ((a <= min) && (b <= min) && (c <= min));
}

static s32 IsFar(const Vec3f* a, const Vec3f* b, const Vec3f* c) {
    const Vec3f* center = &sCutter.center;

    return IsApart(a->x - center->x, b->x - center->x, c->x - center->x, sCutter.min.x, sCutter.max.x) ||
           IsApart(a->z - center->z, b->z - center->z, c->z - center->z, sCutter.min.z, sCutter.max.z) ||
           IsApart(a->y - center->y, b->y - center->y, c->y - center->y, sCutter.min.y, sCutter.max.y);
}

// Returns NULL if it's too far away, or if it can't be broken.
static Near* AddNear(PlayState* play, const Vec3f pos[3], s32 isSolid) {
    Near* near = &sNear[sNearCount];
    Vec3f ab;
    Vec3f ac;
    s32 i;
    s32 k;

    if ((sNearCount >= MAX_NEAR) || IsFar(&pos[0], &pos[1], &pos[2])) {
        return NULL;
    }
    for (i = 0; i < 3; i++) {
        Sub(&pos[i], &sCutter.center, &near->pos[i]);
    }
    near->min = near->max = near->pos[0];
    for (i = 1; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            f32 value = (&near->pos[i].x)[k];

            (&near->min.x)[k] = MIN((&near->min.x)[k], value);
            (&near->max.x)[k] = MAX((&near->max.x)[k], value);
        }
    }
    if (!IsClose(&near->min, &near->max)) {
        return NULL;
    }
    Sub(&near->pos[1], &near->pos[0], &ab);
    Sub(&near->pos[2], &near->pos[0], &ac);
    Cross(&ab, &ac, &near->normal);
    if (Normalize(&near->normal) < 0.05f) {
        return NULL;
    }
    near->dist = Dot(&near->normal, &near->pos[0]);
    near->isSolid = isSolid;
    near->isCut = false;
    near->isInside = false;
    near->isKept = isSolid && (near->dist > 0.5f) && !IsWayOut(play, near);
    sNearCount++;
    return near->isKept ? NULL : near;
}

static s16 sBetween[MAX_NEAR]; // Everything solid between the center and one face of the ball
static s32 sBetweenCount;

// Whether something is solid can't be seen from what is left after a lot of explosions: one mistake would lead to the
// next. So that is decided with the area the way it was before the first one, and with the shapes of all older holes.
static Near sWas[MAX_WAS];
static s32 sWasCount;
static s16 sWasBetween[MAX_WAS];
static s32 sWasBetweenCount;
static Vec3f sWasMin;
static Vec3f sWasMax;
static Cutter sOld[MAX_OLD];
static s32 sOldCount;
static s32 sIsBuried;

// The same for those from before, where a bit more is needed
static s32 IsWasFar(const Vec3f* a, const Vec3f* b, const Vec3f* c) {
    s32 k;

    for (k = 0; k < 3; k++) {
        f32 center = (&sCutter.center.x)[k];
        f32 min = (&sWasMin.x)[k];
        f32 max = (&sWasMax.x)[k];
        f32 x = (&a->x)[k] - center;
        f32 y = (&b->x)[k] - center;
        f32 z = (&c->x)[k] - center;

        if (((x > max) && (y > max) && (z > max)) || ((x < min) && (y < min) && (z < min))) {
            return true;
        }
    }
    return false;
}

static void AddWas(const Vec3f pos[3]) {
    Near* was = &sWas[sWasCount];
    Vec3f ab;
    Vec3f ac;
    s32 i;
    s32 k;

    if ((sWasCount >= MAX_WAS) || IsWasFar(&pos[0], &pos[1], &pos[2])) {
        return;
    }
    for (i = 0; i < 3; i++) {
        Sub(&pos[i], &sCutter.center, &was->pos[i]);
    }
    for (k = 0; k < 3; k++) {
        f32 a = (&was->pos[0].x)[k];
        f32 b = (&was->pos[1].x)[k];
        f32 c = (&was->pos[2].x)[k];

        (&was->min.x)[k] = MIN(MIN(a, b), c);
        (&was->max.x)[k] = MAX(MAX(a, b), c);
    }
    Sub(&was->pos[1], &was->pos[0], &ab);
    Sub(&was->pos[2], &was->pos[0], &ac);
    Cross(&ab, &ac, &was->normal);
    if (Normalize(&was->normal) < 0.05f) {
        return;
    }
    was->dist = Dot(&was->normal, &was->pos[0]);
    was->isSolid = true;
    sWasCount++;
}

static s32 IsOlder(const Blast* old, const Blast* blast, s32 isDrawn) {
    return (old->scene == blast->scene) && (isDrawn ? (old->isDrawn && (old->room == blast->room)) : old->isSolid);
}

// Has to come before the ball of this explosion, because it uses the same place to make the others.
static void FindOld(const Blast* blast, s32 isDrawn) {
    const Blast* old;

    sOldCount = 0;
    for (old = sBlasts; (old < blast) && (sOldCount < MAX_OLD); old++) {
        Vec3f away;

        Sub(&old->center, &blast->center, &away);
        if (!IsOlder(old, blast, isDrawn) || (Dot(&away, &away) > SQ((old->radius + blast->radius) * 1.2f))) {
            continue;
        }
        MakeCutter(old, isDrawn ? old->isFine : old->isGround);
        sOld[sOldCount++] = sCutter;
    }
}

// Whether an older explosion already took this away
static s32 IsInOld(const Vec3f* pos) {
    s32 i;

    for (i = 0; i < sOldCount; i++) {
        Cutter* old = &sOld[i];
        Vec3f at;
        f32 dist;
        s32 face;
        s32 k;

        at.x = pos->x + (sCutter.center.x - old->center.x);
        at.y = pos->y + (sCutter.center.y - old->center.y);
        at.z = pos->z + (sCutter.center.z - old->center.z);
        dist = Dot(&at, &at);
        if (dist >= SQ(old->outside)) {
            continue;
        }
        if (dist < SQ(old->inside)) {
            return true;
        }
        for (face = 0; face < old->ball->numFaces; face++) {
            for (k = 0; k < 3; k++) {
                s32 edge = old->ball->faceEdges[face][k];
                f32 side = Dot(&old->edges[ABS_ALT(edge) - 1], &at);

                if (((edge > 0) ? side : -side) < 0.0f) {
                    break;
                }
            }
            if (k == 3) {
                // A bit too much is better than a gap.
                if (Dot(&old->normals[face], &at) < (old->dists[face] - 0.1f)) {
                    return true;
                }
                break;
            }
        }
    }
    return false;
}

// The older hole that this one starts in, if there is one
static const Blast* FindParent(const Blast* blast) {
    const Blast* parent = NULL;
    const Blast* old;
    f32 best = 1.2f;

    for (old = sBlasts; old < blast; old++) {
        Vec3f away;
        f32 dist;

        if (!IsOlder(old, blast, true)) {
            continue;
        }
        Sub(&old->center, &blast->center, &away);
        dist = sqrtf(Dot(&away, &away)) / old->radius;
        if (dist < best) {
            best = dist;
            parent = old;
        }
    }
    return parent;
}

static void FindBetween(const Vec3f* min, const Vec3f* max) {
    // Including the center
    f32 lowX = MIN(min->x, 0.0f);
    f32 lowY = MIN(min->y, 0.0f);
    f32 lowZ = MIN(min->z, 0.0f);
    f32 highX = MAX(max->x, 0.0f);
    f32 highY = MAX(max->y, 0.0f);
    f32 highZ = MAX(max->z, 0.0f);
    s32 i;

    sBetweenCount = 0;
    for (i = 0; i < sNearCount; i++) {
        Near* near = &sNear[i];

        if (near->isSolid && (near->min.x <= highX) && (near->max.x >= lowX) && (near->min.y <= highY) && (near->max.y >= lowY) &&
            (near->min.z <= highZ) && (near->max.z >= lowZ)) {
            sBetween[sBetweenCount++] = i;
        }
    }
    sWasBetweenCount = 0;
    for (i = 0; i < sWasCount; i++) {
        Near* was = &sWas[i];

        if ((was->min.x <= highX) && (was->max.x >= lowX) && (was->min.y <= highY) && (was->max.y >= lowY) &&
            (was->min.z <= highZ) && (was->max.z >= lowZ)) {
            sWasBetween[sWasBetweenCount++] = i;
        }
    }
}

// Whether a point on the ball is in something solid: the last surface on the way there is seen from the front.
static s32 IsInSolid(const Vec3f* pos) {
    f32 last = 0.0f;
    s32 isSolid = sIsBuried;
    s32 i;

    for (i = 0; i < sWasBetweenCount; i++) {
        Near* near = &sWas[sWasBetween[i]];
        f32 toward;
        f32 t;
        Vec3f hit;
        s32 k;

        toward = Dot(&near->normal, pos);
        if (fabsf(toward) < 0.0001f) {
            continue;
        }
        t = near->dist / toward;
        if ((t <= last) || (t >= 0.9995f)) {
            continue;
        }
        hit.x = pos->x * t;
        hit.y = pos->y * t;
        hit.z = pos->z * t;
        for (k = 0; k < 3; k++) {
            Vec3f* from = &near->pos[k];
            Vec3f edge;
            Vec3f to;
            Vec3f cross;

            Sub(&near->pos[(k + 1) % 3], from, &edge);
            Sub(&hit, from, &to);
            Cross(&edge, &to, &cross);
            // A bit of room, or it could slip through between two of them.
            if (Dot(&cross, &near->normal) < -0.15f * (fabsf(edge.x) + fabsf(edge.y) + fabsf(edge.z))) {
                break;
            }
        }
        if (k == 3) {
            last = t;
            isSolid = toward < 0.0f;
        }
    }
    return isSolid;
}

// Looks around from a point on the ball. More than 0 if it mostly sees the backs of what is there, so it's in something.
static s32 LookAround(const Vec3f* pos) {
    s32 votes = 0;
    s32 side;

    for (side = 0; side < 6; side++) {
        s32 axis = side / 2;
        s32 u = (axis + 1) % 3;
        s32 v = (axis + 2) % 3;
        f32 sign = (side & 1) ? -1.0f : 1.0f;
        f32 best = 10000.0f;
        s32 vote = 0;
        s32 i;

        for (i = 0; i < sWasCount; i++) {
            Near* near = &sWas[i];
            f32 along;
            f32 t;
            f32 a;
            f32 b;
            Vec3f hit;
            s32 k;

            a = (&pos->x)[u];
            b = (&pos->x)[v];
            if ((a < (&near->min.x)[u]) || (a > (&near->max.x)[u]) || (b < (&near->min.x)[v]) || (b > (&near->max.x)[v])) {
                continue;
            }
            along = (&near->normal.x)[axis] * sign;
            if (fabsf(along) < 0.02f) {
                continue;
            }
            t = (near->dist - Dot(&near->normal, pos)) / along;
            if ((t < 0.05f) || (t >= best)) {
                continue;
            }
            hit = *pos;
            (&hit.x)[axis] += t * sign;
            for (k = 0; k < 3; k++) {
                Vec3f edge;
                Vec3f to;
                Vec3f cross;

                Sub(&near->pos[(k + 1) % 3], &near->pos[k], &edge);
                Sub(&hit, &near->pos[k], &to);
                Cross(&edge, &to, &cross);
                if (Dot(&cross, &near->normal) < -0.15f * (fabsf(edge.x) + fabsf(edge.y) + fabsf(edge.z))) {
                    break;
                }
            }
            if (k == 3) {
                best = t;
                vote = (along > 0.0f) ? 1 : -1;
            }
        }
        votes += vote;
    }
    return votes;
}

// Whether anything between the center and this face of the ball has its back to a point
static s32 IsBehind(const Vec3f* pos) {
    s32 i;

    for (i = 0; i < sWasBetweenCount; i++) {
        Near* near = &sWas[sWasBetween[i]];

        if ((near->dist < 0.0f) && (Dot(&near->normal, pos) < (near->dist - 0.05f))) {
            return true;
        }
    }
    return false;
}

// Whether the first thing straight above a point is the top side of the ground, the way it was before all explosions
static s32 IsUnderGround(const Vec3f* pos) {
    f32 best = 10000.0f;
    s32 isUnder = false;
    s32 i;

    for (i = 0; i < sWasCount; i++) {
        Near* was = &sWas[i];
        f32 height;
        Vec3f hit;
        s32 k;

        if ((pos->x < was->min.x) || (pos->x > was->max.x) || (pos->z < was->min.z) || (pos->z > was->max.z) ||
            (pos->y > was->max.y) || (fabsf(was->normal.y) < 0.02f)) {
            continue;
        }
        height = (was->dist - Dot(&was->normal, pos)) / was->normal.y;
        if ((height < 0.05f) || (height >= best)) {
            continue;
        }
        hit = *pos;
        hit.y += height;
        for (k = 0; k < 3; k++) {
            Vec3f edge;
            Vec3f to;
            Vec3f cross;

            Sub(&was->pos[(k + 1) % 3], &was->pos[k], &edge);
            Sub(&hit, &was->pos[k], &to);
            Cross(&edge, &to, &cross);
            if (Dot(&cross, &was->normal) < -0.15f * (fabsf(edge.x) + fabsf(edge.y) + fabsf(edge.z))) {
                break;
            }
        }
        if (k == 3) {
            best = height;
            isUnder = was->normal.y > 0.0f;
        }
    }
    return isUnder;
}

typedef void (*AddInside)(const Shape* shape, void* arg);

// The edge of the area stays, but it can only be seen from the outside. This is its other side, for in the hole.
static void AddBacks(AddInside add, void* arg) {
    static Shape sShape;
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < sNearCount; i++) {
        Near* near = &sNear[i];

        if (!near->isKept) {
            continue;
        }
        bzero(&sShape, sizeof(Shape));
        sShape.count = 3;
        for (k = 0; k < 3; k++) {
            sShape.points[k].pos = near->pos[k];
        }
        sIsInner = true;
        k = Cut(&sShape, near->dist);
        sIsInner = false;
        if (!k) {
            continue;
        }
        for (n = 0; n < sKeptCount; n++) {
            Shape* shape = &sKept[n];

            for (k = 0; k < shape->count; k++) {
                sShape.points[k] = shape->points[shape->count - 1 - k];
            }
            sShape.count = shape->count;
            if (sShape.count >= 3) {
                add(&sShape, arg);
            }
        }
    }
}

// Where a triangle goes through a flat face, a bit longer at both ends. Returns false if it doesn't.
static s32 FindCrossing(const Near* near, const Vec3f* normal, f32 dist, Vec3f ends[2]) {
    f32 heights[3];
    Vec3f along;
    s32 count = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        heights[i] = Dot(normal, &near->pos[i]) - dist;
    }
    if ((MIN(MIN(heights[0], heights[1]), heights[2]) > -0.01f) || (MAX(MAX(heights[0], heights[1]), heights[2]) < 0.01f)) {
        return false;
    }
    for (i = 0; (i < 3) && (count < 2); i++) {
        s32 next = (i + 1) % 3;

        if ((heights[i] >= 0.0f) != (heights[next] >= 0.0f)) {
            f32 t = heights[i] / (heights[i] - heights[next]);

            Sub(&near->pos[next], &near->pos[i], &along);
            ends[count].x = near->pos[i].x + (along.x * t);
            ends[count].y = near->pos[i].y + (along.y * t);
            ends[count++].z = near->pos[i].z + (along.z * t);
        }
    }
    if (count < 2) {
        return false;
    }
    Sub(&ends[1], &ends[0], &along);
    if (Normalize(&along) < 0.01f) {
        return false;
    }
    for (i = 0; i < 3; i++) {
        (&ends[0].x)[i] -= (&along.x)[i] * 0.25f;
        (&ends[1].x)[i] += (&along.x)[i] * 0.25f;
    }
    return true;
}

// Whether that line goes over a part of the face
static s32 IsCrossed(const Shape* part, const Vec3f* normal, const Vec3f ends[2]) {
    f32 start = 0.0f;
    f32 end = 1.0f;
    s32 i;

    for (i = 0; i < part->count; i++) {
        const Vec3f* pos = &part->points[i].pos;
        Vec3f edge;
        Vec3f in;
        Vec3f to;
        f32 a;
        f32 b;

        Sub(&part->points[(i + 1) % part->count].pos, pos, &edge);
        Cross(normal, &edge, &in);
        Sub(&ends[0], pos, &to);
        a = Dot(&in, &to);
        Sub(&ends[1], pos, &to);
        b = Dot(&in, &to);
        if ((a <= 0.0f) && (b <= 0.0f)) {
            return false;
        }
        if (a < 0.0f) {
            start = MAX(start, a / (a - b));
        } else if (b < 0.0f) {
            end = MIN(end, a / (a - b));
        }
    }
    return start < end;
}

static s32 IsLeft(const Vec3f* pos) {
    // The line to the center can slip past the edge of something.
    return !IsInOld(pos) && (IsInSolid(pos) || IsUnderGround(pos) || (LookAround(pos) > (IsBehind(pos) ? 0 : 1)));
}

// What was taken away before has no edges anymore to split a piece at. So one that is only partly in something is cut in
// half, until that is a small difference. Then a bit too much is better than a gap.
#define MAX_HALVES 4
static void KeepLeft(const Shape* part, s32 depth) {
    static Shape sHalves[MAX_HALVES][2];
    Vec3f middle = { 0.0f, 0.0f, 0.0f };
    Vec3f along = { 0.0f, 0.0f, 0.0f };
    f32 dists[MAX_POINTS];
    f32 longest = 0.0f;
    s32 votes;
    s32 i;
    s32 k;

    if ((part->count < 3) || (GetArea(part) < 0.05f)) {
        return;
    }
    for (i = 0; i < part->count; i++) {
        for (k = 0; k < 3; k++) {
            (&middle.x)[k] += (&part->points[i].pos.x)[k] / part->count;
        }
    }
    votes = IsLeft(&middle);
    for (i = 0; i < part->count; i++) {
        Vec3f away;
        Vec3f pos;
        f32 length;

        Sub(&part->points[i].pos, &middle, &away);
        length = Dot(&away, &away);
        if (length > longest) {
            longest = length;
            along = away;
        }
        pos.x = middle.x + (away.x * 0.8f);
        pos.y = middle.y + (away.y * 0.8f);
        pos.z = middle.z + (away.z * 0.8f);
        votes += IsLeft(&pos);
    }
    if (votes == 0) {
        return;
    }
    if ((votes == (part->count + 1)) || (depth == MAX_HALVES) || (longest < SQ(5.0f))) {
        Keep(part);
        return;
    }
    for (i = 0; i < part->count; i++) {
        Vec3f away;

        Sub(&part->points[i].pos, &middle, &away);
        dists[i] = Dot(&away, &along) / sqrtf(longest);
    }
    Split(part, dists, &sHalves[depth][0], &sHalves[depth][1]);
    KeepLeft(&sHalves[depth][0], depth + 1);
    KeepLeft(&sHalves[depth][1], depth + 1);
}

// The faces of the ball that are in something solid
static void FindInside(AddInside add, void* arg) {
    static Shape sParts[MAX_PARTS];
    static Shape sOver;
    static Shape sUnder;
    Cutter* cutter = &sCutter;
    s32 face;

    for (face = 0; face < cutter->ball->numFaces; face++) {
        s32 count = 1;
        Vec3f normal;
        Vec3f min;
        Vec3f max;
        s32 i;
        s32 k;
        s32 n;

        sKeptCount = 0;
        bzero(&sParts[0], sizeof(Shape));
        sParts[0].count = 3;
        for (i = 0; i < 3; i++) {
            // The other way around, because it's seen from the inside.
            Vec3f* vert = &cutter->verts[cutter->ball->faces[face][2 - i]];

            sParts[0].points[i].pos = *vert;
            if (i == 0) {
                min = max = *vert;
            }
            for (k = 0; k < 3; k++) {
                (&min.x)[k] = MIN((&min.x)[k], (&vert->x)[k]);
                (&max.x)[k] = MAX((&max.x)[k], (&vert->x)[k]);
            }
        }
        normal.x = -cutter->normals[face].x;
        normal.y = -cutter->normals[face].y;
        normal.z = -cutter->normals[face].z;
        FindBetween(&min, &max);
        for (i = 0; i < sBetweenCount; i++) {
            Near* near = &sNear[sBetween[i]];
            s32 before = count;
            Vec3f ends[2];

            if ((near->min.x > max.x) || (near->max.x < min.x) || (near->min.y > max.y) ||
                (near->max.y < min.y) || (near->min.z > max.z) || (near->max.z < min.z) ||
                !FindCrossing(near, &cutter->normals[face], cutter->dists[face], ends)) {
                continue;
            }
            for (n = 0; n < before; n++) {
                f32 dists[MAX_POINTS];
                f32 low = 0.0f;
                f32 high = 0.0f;

                if (!IsCrossed(&sParts[n], &normal, ends)) {
                    continue;
                }
                for (k = 0; k < sParts[n].count; k++) {
                    dists[k] = Dot(&near->normal, &sParts[n].points[k].pos) - near->dist;
                    low = MIN(low, dists[k]);
                    high = MAX(high, dists[k]);
                }
                if ((low > -0.05f) || (high < 0.05f) || (count >= ARRAY_COUNT(sParts))) {
                    continue;
                }
                Split(&sParts[n], dists, &sOver, &sUnder);
                if ((sOver.count < 3) || (sUnder.count < 3)) {
                    continue;
                }
                Copy(&sParts[n], &sOver);
                Copy(&sParts[count++], &sUnder);
            }
        }
        for (n = 0; n < count; n++) {
            KeepLeft(&sParts[n], 0);
        }
        JoinKept(&normal);
        for (n = 0; n < sKeptCount; n++) {
            add(&sKept[n], arg);
        }
    }
    AddBacks(add, arg);
}

// What is drawn

static s32 AddTri(Patch* patch, const Shape* shape, s32 a, s32 b, s32 c, s32 isSolid, s32 isLit) {
    s32 corners[3];
    LeftTri* tri;
    s32 i;
    s32 k;

    if (sFreeTri < 0) {
        return false;
    }
    tri = &sTris[sFreeTri];
    corners[0] = a;
    corners[1] = b;
    corners[2] = c;
    for (i = 0; i < 3; i++) {
        const Point* point = &shape->points[corners[i]];

        tri->pos[i].x = point->pos.x + sCutter.center.x;
        tri->pos[i].y = point->pos.y + sCutter.center.y;
        tri->pos[i].z = point->pos.z + sCutter.center.z;
        for (k = 0; k < 2; k++) {
            tri->tc[i][k] = CLAMP(point->tc[k], -32768.0f, 32767.0f);
        }
        for (k = 0; k < 4; k++) {
            tri->color[i][k] = isLit && (k < 3) ? (u8)(s8)CLAMP(point->color[k], -127.0f, 127.0f)
                                                : (u8)CLAMP(point->color[k], 0.0f, 255.0f);
        }
    }
    tri->isSolid = isSolid;
    tri->isLit = isLit;
    {
        s16 next = tri->next;

        tri->next = patch->first;
        patch->first = sFreeTri;
        sFreeTri = next;
    }
    sTrisLeft--;
    patch->isDirty = true;
    return true;
}

static s16* GetFound(World* world, const CARVE_CMD* cmd) {
    return &world->found[((u32)cmd / sizeof(Gfx)) % NUM_FOUND];
}

static Patch* FindPatch(World* world, const CARVE_CMD* cmd) {
    s32 i;

    for (i = *GetFound(world, cmd); i >= 0; i = world->patches[i].nextFound) {
        if (world->patches[i].cmd == cmd) {
            return &world->patches[i];
        }
    }
    return NULL;
}

// What the area would say there. While the next one is being made, the pictures still need the commands of this one.
static void ReadCommand(const CARVE_CMD* cmd, u32 words[2]) {
    u32 id = cmd->words.w0 >> 24;

    words[0] = cmd->words.w0;
    words[1] = cmd->words.w1;
    if (sIsFindingWater) {
        Patch* patch = FindPatch(sWorld, cmd);

        if (patch != NULL) {
            words[0] = patch->words[0];
            words[1] = patch->words[1];
        }
        return;
    }
    if (sIsNext && ((id == G_DL) || (id == G_SPNOOP) || (id == G_TRI1) || (id == G_TRI2) || (id == G_QUAD))) {
        Patch* patch;

        if (FindPatch(sWorld, cmd) != NULL) {
            words[0] = (u32)G_SPNOOP << 24;
            return;
        }
        patch = FindPatch(&sWorlds[sWorld == &sWorlds[0]], cmd);
        if (patch != NULL) {
            words[0] = patch->words[0];
            words[1] = patch->words[1];
        }
    }
}

static Patch* NewPatch(CARVE_CMD* cmd) {
    Patch* patch;

    if (sPatchCount >= MAX_PATCHES) {
        return NULL;
    }
    patch = &sPatches[sPatchCount++];
    bzero(patch, sizeof(Patch));
    patch->cmd = cmd;
    patch->first = -1;
    patch->isUsed = true;
    if (cmd != NULL) {
        s16* found = GetFound(sWorld, cmd);

        ReadCommand(cmd, patch->words);
        patch->nextFound = *found;
        *found = sPatchCount - 1;
        if (!sIsNext) {
            *(volatile u32*)&cmd->words.w0 = (u32)G_SPNOOP << 24; // Or it could be taken twice before it's replaced
        }
    }
    return patch;
}

// The pieces of the last cut, a bit darker where the explosion was. These colors go on to the other corners, which can be
// far away, so more than that turns into large black stripes.
static void KeepPieces(Patch* patch, const Blast* blast, s32 isSolid, s32 isLit) {
    f32 height = blast->isGround ? 0.42f : 1.0f;
    s32 start;
    s32 i;
    s32 k;

    for (i = 0; i < sKeptCount; i++) {
        Shape* shape = &sKept[i];

        if (!isLit) {
            for (k = 0; k < shape->count; k++) {
                Point* point = &shape->points[k];
                f32 y = point->pos.y / height;
                f32 dist = sqrtf(SQ(point->pos.x) + SQ(y) + SQ(point->pos.z)) / blast->radius;
                f32 light = CLAMP(0.8f + ((dist - 0.95f) * 0.6f), 0.8f, 1.0f);

                point->color[0] *= light;
                point->color[1] *= light;
                point->color[2] *= light;
            }
        }
        start = FindFanStart(shape);
        for (k = 2; k < shape->count; k++) {
            AddTri(patch, shape, start, (start + k - 1) % shape->count, (start + k) % shape->count, isSolid, isLit);
        }
    }
}

static void ToShape(const Near* near, const s16 tc[3][2], const u8 color[3][4], s32 isLit, Shape* shape) {
    s32 i;
    s32 k;

    shape->count = 3;
    for (i = 0; i < 3; i++) {
        shape->points[i].pos = near->pos[i];
        for (k = 0; k < 2; k++) {
            shape->points[i].tc[k] = tc[i][k];
        }
        for (k = 0; k < 4; k++) {
            shape->points[i].color[k] = (isLit && (k < 3)) ? (f32)(s8)color[i][k] : (f32)color[i][k];
        }
    }
}

// What was cut before can be cut again.
static void CutPatches(PlayState* play, const Blast* blast) {
    static Shape sShape;
    s32 count = sPatchCount;
    s32 i;

    for (i = 0; i < count; i++) {
        Patch* patch = &sPatches[i];
        s16* link = &patch->first;
        s16 index = patch->first;
        Vec3f away;

        Sub(&patch->center, &blast->center, &away);
        if (!patch->isUsed || patch->isWater ||
            (!patch->isDirty && (sqrtf(Dot(&away, &away)) > (patch->radius + (blast->radius * 2.4f))))) {
            continue;
        }
        patch->first = -1; // The ones that are left get back in
        link = &index;
        while (*link >= 0) {
            s16 current = *link;
            LeftTri* tri = &sTris[current];
            s16 next = tri->next;
            Near* near = AddNear(play, tri->pos, tri->isSolid);
            s32 isCut = false;

            if (near != NULL) {
                ToShape(near, (const s16(*)[2])tri->tc, (const u8(*)[4])tri->color, tri->isLit, &sShape);
                isCut = Cut(&sShape, near->dist) && (sTrisLeft > 400);
            }
            if (isCut) {
                near->isCut = true;
                near->isInside = patch->cmd == NULL;
                tri->next = sFreeTri;
                sFreeTri = current;
                sTrisLeft++;
                patch->isDirty = true;
                // The free one can be used again right away, because everything in it was copied.
                KeepPieces(patch, blast, tri->isSolid, tri->isLit);
            } else {
                tri->next = patch->first;
                patch->first = current;
            }
            index = next;
        }
    }
}

typedef struct {
    u32 addr;
    Vtx* vtx;
} Loaded;

static Loaded sLoaded[32];
static u32 sMode;
static s32 sIsCutout; // With see-through parts, or lying on top of something else
static s32 sIsEdge; // Drawn like leaves and fences, which can have holes in them
static s32 sHasMtx;
static s32 sIsClear;
static u8* sSegments[4];

static void AddWater(PlayState* play, CARVE_CMD* cmd, const u32 words[2], s32 numTris);
s32 Carve_GetSceneWater(PlayState* play, f32 x, f32 z, f32* y);

static void* ToPtr(u32 addr) {
    u32 segment = addr >> 24;

    return ((segment < 4) && (sSegments[segment] != NULL)) ? (sSegments[segment] + (addr & 0xFFFFFF)) : NULL;
}

// Which of the loaded corners are used by the commands after this one, before something else is loaded in their place
static u32 FindUsedLater(const CARVE_CMD* cmd) {
    u32 used = 0;
    u32 replaced = 0;
    s32 i;
    s32 k;

    for (i = 0; i < 6000; i++) {
        u32 words[2];
        u32 w0;
        u32 w1;
        u32 id;

        ReadCommand(++cmd, words);
        w0 = words[0];
        w1 = words[1];
        id = w0 >> 24;

        if ((id == G_ENDDL) || ((id == G_DL) && ((w0 >> 16) & 1))) {
            break;
        }
        if (id == G_VTX) {
            s32 end = (w0 >> 1) & 0x7F;

            for (k = MAX(end - (s32)((w0 >> 12) & 0xFF), 0); (k < end) && (k < 32); k++) {
                replaced |= 1u << k;
            }
        } else if ((id == G_TRI1) || (id == G_TRI2) || (id == G_QUAD)) {
            for (k = 0; k < 3; k++) {
                used |= (1u << ((((w0 >> (k * 8)) & 0xFF) / 2) % 32)) & ~replaced;
                if (id != G_TRI1) {
                    used |= (1u << ((((w1 >> (k * 8)) & 0xFF) / 2) % 32)) & ~replaced;
                }
            }
        }
        if (replaced == 0xFFFFFFFF) {
            break;
        }
    }
    return used;
}

// The corners that were loaded have to be loaded again afterwards.
static s32 RememberLoaded(Patch* patch, u32 used) {
    s32 i;

    patch->numRuns = 0;
    for (i = 0; i < 32; i++) {
        s32 last = patch->numRuns - 1;

        if ((sLoaded[i].vtx == NULL) || !(used & (1u << i))) {
            continue;
        }
        if ((last >= 0) && ((patch->firsts[last] + patch->counts[last]) == i) &&
            ((patch->addrs[last] + (patch->counts[last] * sizeof(Vtx))) == sLoaded[i].addr)) {
            patch->counts[last]++;
            continue;
        }
        if (patch->numRuns == MAX_RUNS) {
            return false;
        }
        patch->addrs[patch->numRuns] = sLoaded[i].addr;
        patch->firsts[patch->numRuns] = i;
        patch->counts[patch->numRuns] = 1;
        patch->numRuns++;
    }
    return true;
}

// Whether none of its triangles are close enough to matter
static s32 IsCommandFar(const u32 words[2], s32 numTris) {
    s32 i;
    s32 k;

    for (i = 0; i < numTris; i++) {
        u32 corners = words[i];
        Vec3f pos[3];

        for (k = 0; k < 3; k++) {
            const Vtx* vtx = sLoaded[(((corners >> (16 - (k * 8))) & 0xFF) / 2) % 32].vtx;

            if (vtx == NULL) {
                return false;
            }
            pos[k].x = vtx->v.ob[0];
            pos[k].y = vtx->v.ob[1];
            pos[k].z = vtx->v.ob[2];
        }
        if (!IsWasFar(&pos[0], &pos[1], &pos[2])) {
            return false;
        }
    }
    return true;
}

// Some paths are drawn like leaves and fences, even though they don't have any holes. But those are where the floor is.
// This only looks at the floor as it was originally, so that the answer never changes.
static s32 IsFloor(PlayState* play, const u32 words[2], s32 numTris) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 i;
    s32 k;

    if (header == NULL) {
        return false;
    }
    for (i = 0; i < numTris; i++) {
        u32 corners = words[i];
        const Vtx* vtx[3];
        Vec3f middle = { 0.0f, 0.0f, 0.0f };
        Vec3f ab;
        Vec3f ac;
        Vec3f normal;

        for (k = 0; k < 3; k++) {
            vtx[k] = sLoaded[(((corners >> (16 - (k * 8))) & 0xFF) / 2) % 32].vtx;
            if (vtx[k] == NULL) {
                return false;
            }
            middle.x += vtx[k]->v.ob[0] / 3.0f;
            middle.y += vtx[k]->v.ob[1] / 3.0f;
            middle.z += vtx[k]->v.ob[2] / 3.0f;
        }
        ab.x = vtx[1]->v.ob[0] - vtx[0]->v.ob[0];
        ab.y = vtx[1]->v.ob[1] - vtx[0]->v.ob[1];
        ab.z = vtx[1]->v.ob[2] - vtx[0]->v.ob[2];
        ac.x = vtx[2]->v.ob[0] - vtx[0]->v.ob[0];
        ac.y = vtx[2]->v.ob[1] - vtx[0]->v.ob[1];
        ac.z = vtx[2]->v.ob[2] - vtx[0]->v.ob[2];
        Cross(&ab, &ac, &normal);
        if (normal.y <= (0.5f * sqrtf(Dot(&normal, &normal)))) {
            return false;
        }
        for (k = 0; k < header->numPolygons; k++) {
            const CollisionPoly* poly = &header->polyList[k];
            s32 indexes[3];
            s32 n;

            if (poly->normal.y < 0x4000) {
                continue;
            }
            if (fabsf((((middle.x * poly->normal.x) + (middle.y * poly->normal.y) + (middle.z * poly->normal.z)) *
                       (1.0f / 32767.0f)) + poly->dist) > 5.0f) {
                continue;
            }
            indexes[0] = COLPOLY_VTX_INDEX(poly->flags_vIA);
            indexes[1] = COLPOLY_VTX_INDEX(poly->flags_vIB);
            indexes[2] = poly->vIC;
            for (n = 0; n < 3; n++) {
                const Vec3s* a = &header->vtxList[indexes[n]];
                const Vec3s* b = &header->vtxList[indexes[(n + 1) % 3]];

                // Seen from above
                if ((((f32)(b->z - a->z) * (middle.x - a->x)) - ((f32)(b->x - a->x) * (middle.z - a->z))) < -1.0f) {
                    break;
                }
            }
            if (n == 3) {
                break;
            }
        }
        if (k == header->numPolygons) {
            return false;
        }
    }
    return true;
}

// The top of water closes again after an explosion.
static s32 IsWater(PlayState* play, const Vec3f pos[3]) {
    f32 low = MIN(MIN(pos[0].y, pos[1].y), pos[2].y);
    f32 high = MAX(MAX(pos[0].y, pos[1].y), pos[2].y);
    f32 x = (pos[0].x + pos[1].x + pos[2].x) / 3.0f;
    f32 z = (pos[0].z + pos[1].z + pos[2].z) / 3.0f;
    f32 surface;
    s32 i;

    if ((high - low) > 12.0f) {
        return false;
    }
    for (i = 0; i < 4; i++) {
        // It can reach further than where anyone can swim.
        if (Carve_GetSceneWater(play, (i == 3) ? x : (pos[i].x + ((x - pos[i].x) * 0.1f)),
                                (i == 3) ? z : (pos[i].z + ((z - pos[i].z) * 0.1f)), &surface) &&
            (surface > (low - 8.0f)) && (surface < (high + 8.0f))) {
            return true;
        }
    }
    return false;
}

static void CutCommand(PlayState* play, const Blast* blast, CARVE_CMD* cmd, const u32 words[2], s32 numTris) {
    static Shape sShapes[2];
    Near* near[2];
    Patch* patch = NULL;
    s32 isSolid = !sIsClear && !sIsCutout && ((sMode & G_CULL_BACK) != 0);
    s32 isLit = (sMode & G_LIGHTING) != 0;
    s32 isThere[2] = { false, false };
    s32 i;
    s32 k;

    for (i = 0; i < numTris; i++) {
        u32 corners = words[i];
        Vtx* vtx[3];
        Vec3f pos[3];
        s16 tc[3][2];
        u8 color[3][4];
        s32 isMissing = false;

        near[i] = NULL;
        for (k = 0; k < 3; k++) {
            vtx[k] = sLoaded[(((corners >> (16 - (k * 8))) & 0xFF) / 2) % 32].vtx;
            isMissing |= vtx[k] == NULL;
        }
        if (isMissing || (vtx[0] == vtx[1]) || (vtx[1] == vtx[2]) || (vtx[0] == vtx[2])) {
            continue; // Broken some other way
        }
        isThere[i] = true;
        if ((i == 0) && IsCommandFar(words, numTris)) {
            return;
        }
        if ((i == 0) && sIsEdge && !sIsClear && ((sMode & G_CULL_BACK) != 0)) {
            isSolid = IsFloor(play, words, numTris);
        }
        for (k = 0; k < 3; k++) {
            pos[k].x = vtx[k]->v.ob[0];
            pos[k].y = vtx[k]->v.ob[1];
            pos[k].z = vtx[k]->v.ob[2];
            tc[k][0] = vtx[k]->v.tc[0];
            tc[k][1] = vtx[k]->v.tc[1];
            color[k][0] = vtx[k]->v.cn[0];
            color[k][1] = vtx[k]->v.cn[1];
            color[k][2] = vtx[k]->v.cn[2];
            color[k][3] = vtx[k]->v.cn[3];
        }
        if ((sIsClear || sIsCutout) && !isSolid && !IsFar(&pos[0], &pos[1], &pos[2]) && IsWater(play, pos)) {
            return;
        }
        if (isSolid) {
            AddWas(pos);
        }
        near[i] = AddNear(play, pos, isSolid);
        if (near[i] != NULL) {
            ToShape(near[i], (const s16(*)[2])tc, (const u8(*)[4])color, isLit, &sShapes[i]);
        } else {
            // Only needed if the other half is cut
            Near whole;

            for (k = 0; k < 3; k++) {
                Sub(&pos[k], &sCutter.center, &whole.pos[k]);
            }
            ToShape(&whole, (const s16(*)[2])tc, (const u8(*)[4])color, isLit, &sShapes[i]);
        }
    }

    for (i = 0; i < numTris; i++) {
        if ((near[i] == NULL) || (sTrisLeft < 400) || !Cut(&sShapes[i], near[i]->dist)) {
            continue;
        }
        near[i]->isCut = true;
        if (patch == NULL) {
            patch = NewPatch(cmd);
            if (patch == NULL) {
                return;
            }
            // Leftovers from long before can be all over the place, but nothing needs those anymore.
            if (!RememberLoaded(patch, 0xFFFFFFFF) && !RememberLoaded(patch, FindUsedLater(cmd))) {
                if (!sIsNext) {
                    *(volatile u32*)&cmd->words.w0 = patch->words[0];
                }
                *GetFound(sWorld, cmd) = patch->nextFound;
                sPatchCount--;
                return;
            }
            patch->isClear = sIsClear || sIsCutout;
            patch->isSolid = isSolid;
            for (k = 0; k < numTris; k++) {
                s32 n;

                for (n = 0; isThere[k] && (n < 9); n++) {
                    // They are whole numbers.
                    f32 value = (&sShapes[k].points[n / 3].pos.x)[n % 3] + (&sCutter.center.x)[n % 3];

                    patch->was[patch->numWas][n / 3][n % 3] = (s32)((value < 0.0f) ? (value - 0.5f) : (value + 0.5f));
                }
                patch->numWas += isThere[k];
            }
        }
        KeepPieces(patch, blast, isSolid, isLit);
    }
    if (patch != NULL) {
        for (i = 0; i < numTris; i++) {
            if (isThere[i] && ((near[i] == NULL) || !near[i]->isCut)) {
                AddTri(patch, &sShapes[i], 0, 1, 2, isSolid, isLit);
            }
        }
    }
}

static void SetRenderMode(u32 mode) {
    sIsCutout = ((mode & CVG_X_ALPHA) != 0) || ((mode & ZMODE_DEC) == ZMODE_DEC) || ((mode & ZMODE_DEC) == ZMODE_XLU);
    sIsEdge = ((mode & CVG_X_ALPHA) != 0) && ((mode & ZMODE_DEC) == ZMODE_OPA);
}

static void CutDL(PlayState* play, const Blast* blast, CARVE_CMD* gfx, s32 depth) {
    u32 half = 0;
    s32 i;

    if ((gfx == NULL) || (depth > 8)) {
        return;
    }
    for (i = 0; i < 6000; i++, gfx++) {
        u32 words[2];
        u32 w0;
        u32 w1;

        ReadCommand(gfx, words);
        w0 = words[0];
        w1 = words[1];

        switch (w0 >> 24) {
            case G_ENDDL:
                return;
            case G_DL:
                if ((w1 >> 24) == 0x03) { // Others are for more than this room, or not from the game at all.
                    CutDL(play, blast, ToPtr(w1), depth + 1);
                }
                if ((w0 >> 16) & 1) {
                    return;
                }
                break;
            case G_RDPHALF_1:
                half = w1;
                break;
            case G_BRANCH_Z:
                CutDL(play, blast, ToPtr(half), depth + 1);
                break;
            case G_MTX:
                sHasMtx |= (w1 >> 24) == 0x03;
                break;
            case G_POPMTX:
                sHasMtx = false;
                break;
            case G_GEOMETRYMODE:
                sMode = (sMode & (w0 & 0xFFFFFF)) | w1;
                break;
            case G_SETOTHERMODE_L:
                if ((w0 & 0xFFFF) == 28) {
                    SetRenderMode(w1);
                }
                break;
            case G_RDPSETOTHERMODE:
                SetRenderMode(w1);
                break;
            case G_VTX: {
                Vtx* vtx = ToPtr(w1);
                s32 count = (w0 >> 12) & 0xFF;
                s32 first = ((w0 >> 1) & 0x7F) - count;
                s32 k;

                for (k = 0; k < count; k++) {
                    if (((first + k) >= 0) && ((first + k) < 32)) {
                        sLoaded[first + k].vtx = (vtx != NULL) ? (vtx + k) : NULL;
                        sLoaded[first + k].addr = w1 + (k * sizeof(Vtx));
                    }
                }
                break;
            }
            case G_TRI1:
                if (!sHasMtx) {
                    (sIsFindingWater ? AddWater(play, gfx, words, 1) : CutCommand(play, blast, gfx, words, 1));
                }
                break;
            case G_TRI2:
            case G_QUAD:
                if (!sHasMtx) {
                    (sIsFindingWater ? AddWater(play, gfx, words, 2) : CutCommand(play, blast, gfx, words, 2));
                }
                break;
            default:
                break;
        }
    }
}

static void CutEntry(PlayState* play, const Blast* blast, Gfx* opa, Gfx* xlu) {
    s32 i;

    for (i = 0; i < 2; i++) {
        bzero(sLoaded, sizeof(sLoaded));
        sMode = G_CULL_BACK | G_LIGHTING;
        sIsCutout = sIsEdge = false;
        sHasMtx = false;
        sIsClear = i == 1;
        CutDL(play, blast, ToPtr((u32)((i == 0) ? opa : xlu)), 0);
    }
}

// Everything that is drawn here
static void CutRoom(PlayState* play, const Blast* blast) {
    RoomShape* shape = play->roomCtx.curRoom.roomShape;
    s32 i;

    if (shape == NULL) {
        return;
    }
    sSegments[2] = play->sceneSegment;
    sSegments[3] = play->roomCtx.curRoom.segment;
    if (shape->base.type == ROOM_SHAPE_TYPE_CULLABLE) {
        RoomShapeCullableEntry* entries = Lib_SegmentedToVirtual(shape->cullable.entries);

        for (i = 0; i < shape->cullable.numEntries; i++) {
            CutEntry(play, blast, entries[i].opa, entries[i].xlu);
        }
    } else if (shape->base.type == ROOM_SHAPE_TYPE_NORMAL) {
        RoomShapeDListsEntry* entries = Lib_SegmentedToVirtual(shape->normal.entries);

        for (i = 0; i < shape->normal.numEntries; i++) {
            CutEntry(play, blast, entries[i].opa, entries[i].xlu);
        }
    }
}

typedef struct {
    Patch* patch;
    const Blast* blast;
} InsideArg;

static void AddDrawnInside(const Shape* shape, void* arg) {
    static Shape sShape;
    static const Color_RGB8 sColors[3][2] = {
        { { 196, 128, 94 }, { 168, 156, 138 } }, // Bricks
        { { 176, 128, 78 }, { 132, 88, 50 } },   // Wood
        { { 214, 164, 112 }, { 158, 132, 104 } }, // Ground
    };
    InsideArg* inside = arg;
    const Blast* blast = inside->blast;
    const Color_RGB8* colors = sColors[inside->patch->material];
    f32 light = Random(0.93f, 1.03f);
    Vec3f a;
    Vec3f b;
    Vec3f normal;
    s32 start;
    s32 i;

    sShape = *shape;
    Sub(&sShape.points[1].pos, &sShape.points[0].pos, &a);
    Sub(&sShape.points[2].pos, &sShape.points[0].pos, &b);
    Cross(&a, &b, &normal);
    Normalize(&normal);
    // As if the light comes from above
    light *= 0.86f + (normal.y * 0.14f);
    for (i = 0; i < sShape.count; i++) {
        Point* point = &sShape.points[i];
        f32 depth = -Dot(&point->pos, &blast->normal) / (blast->radius * (blast->isGround ? 0.42f : 1.0f));
        f32 shade = light * CLAMP(1.0f - (depth * (blast->isGround ? 0.42f : 0.62f)), 0.3f, 1.0f);
        f32 x = point->pos.x + (blast->center.x - (s32)blast->center.x);
        f32 y = point->pos.y;
        f32 z = point->pos.z;
        f32 u;
        f32 v;
        f32 mix;
        s32 k;

        // Larger spots of another color, which go on across the edges between the faces
        mix = Texture_Noise((point->pos.x + point->pos.y + blast->center.x + 20000.0f) * 0.045f,
                            (point->pos.z - point->pos.y + blast->center.z + 20000.0f) * 0.045f, 256, 256, 5);
        shade *= 0.84f + (mix * 0.3f);
        mix = CLAMP((mix * 2.0f) - 0.6f, 0.0f, 1.0f);
        if (fabsf(normal.y) > 0.75f) {
            u = x;
            v = z;
        } else {
            u = (fabsf(normal.x) > fabsf(normal.z)) ? z : x;
            v = y;
        }
        point->tc[0] = u * 80.0f;
        point->tc[1] = v * 80.0f;
        for (k = 0; k < 3; k++) {
            f32 first = (k == 0) ? colors[0].r : (k == 1) ? colors[0].g : colors[0].b;
            f32 second = (k == 0) ? colors[1].r : (k == 1) ? colors[1].g : colors[1].b;

            point->color[k] = MIN(LERPIMP(first, second, mix) * shade, 255.0f);
        }
        point->color[3] = 255.0f;
        // Where the lumps along the edge go
        if ((depth < 0.12f) && (sRimCount < ARRAY_COUNT(sRim)) && (Random(0.0f, 1.0f) < 0.3f)) {
            sRim[sRimCount].x = point->pos.x + blast->center.x;
            sRim[sRimCount].y = point->pos.y + blast->center.y;
            sRim[sRimCount].z = point->pos.z + blast->center.z;
            sRimCount++;
        }
    }
    start = FindFanStart(&sShape);
    for (i = 2; i < sShape.count; i++) {
        AddTri(inside->patch, &sShape, start, (start + i - 1) % sShape.count, (start + i) % sShape.count, true, false);
    }
}

// How many pieces there already are where it will be
static s32 CountPieces(const Blast* blast) {
    f32 reach = blast->radius * 1.3f;
    s32 count = 0;
    s32 i;
    s32 k;

    for (i = 0; i < sPatchCount; i++) {
        Patch* patch = &sPatches[i];
        s16 index;
        Vec3f away;

        Sub(&patch->center, &blast->center, &away);
        if (!patch->isUsed || patch->isWater ||
            (!patch->isDirty && (sqrtf(Dot(&away, &away)) > (patch->radius + (blast->radius * 2.4f))))) {
            continue;
        }
        for (index = patch->first; index >= 0; index = sTris[index].next) {
            LeftTri* tri = &sTris[index];

            for (k = 0; k < 3; k++) {
                f32 a = (&tri->pos[0].x)[k];
                f32 b = (&tri->pos[1].x)[k];
                f32 c = (&tri->pos[2].x)[k];
                f32 center = (&blast->center.x)[k];

                if ((MIN(MIN(a, b), c) > (center + reach)) || (MAX(MAX(a, b), c) < (center - reach))) {
                    break;
                }
            }
            count += k == 3;
        }
    }
    return count;
}

// The first surface on the way to the other center tells what this one is in. Without one, it's the same as there.
static s32 IsBuried(const Vec3f* toParent, s32 isParentBuried) {
    f32 first = 1.0f;
    s32 isBuried = isParentBuried;
    s32 i;

    for (i = 0; i < sWasBetweenCount; i++) {
        Near* was = &sWas[sWasBetween[i]];
        f32 toward = Dot(&was->normal, toParent);
        f32 t;
        Vec3f hit;
        s32 k;

        if (fabsf(toward) < 0.0001f) {
            continue;
        }
        t = was->dist / toward;
        if ((t <= 0.0f) || (t >= first)) {
            continue;
        }
        hit.x = toParent->x * t;
        hit.y = toParent->y * t;
        hit.z = toParent->z * t;
        for (k = 0; k < 3; k++) {
            Vec3f edge;
            Vec3f to;
            Vec3f cross;

            Sub(&was->pos[(k + 1) % 3], &was->pos[k], &edge);
            Sub(&hit, &was->pos[k], &to);
            Cross(&edge, &to, &cross);
            if (Dot(&cross, &was->normal) < -0.15f * (fabsf(edge.x) + fabsf(edge.y) + fabsf(edge.z))) {
                break;
            }
        }
        if (k == 3) {
            first = t;
            isBuried = toward > 0.0f; // Seen from its back
        }
    }
    return isBuried;
}

static s32 CutDrawn(PlayState* play, Blast* blast) {
    RoomShape* shape = play->roomCtx.curRoom.roomShape;
    InsideArg arg;
    const Blast* parent;
    Vec3f toParent;
    s32 i;
    s32 isCut = false;

    if ((shape == NULL) || (sTrisLeft < 1200) || (sPatchCount > (MAX_PATCHES - 80))) {
        return false;
    }
    // Between that many small pieces a simpler shape looks the same, and is a lot less work.
    blast->isFine = CountPieces(blast) < 120;
    FindOld(blast, true);
    MakeCutter(blast, blast->isFine);
    sNearCount = 0;
    sWasCount = 0;
    sRimCount = 0;
    sWasMin = sCutter.min;
    sWasMax = sCutter.max;
    parent = FindParent(blast);
    if (parent != NULL) {
        Sub(&parent->center, &sCutter.center, &toParent);
        for (i = 0; i < 3; i++) {
            (&sWasMin.x)[i] = MIN((&sWasMin.x)[i], (&toParent.x)[i]);
            (&sWasMax.x)[i] = MAX((&sWasMax.x)[i], (&toParent.x)[i]);
        }
    }
    for (i = 0; i < sPatchCount; i++) {
        Patch* patch = &sPatches[i];
        s32 k;
        s32 n;

        for (k = 0; patch->isSolid && (k < patch->numWas); k++) {
            Vec3f pos[3];

            for (n = 0; n < 9; n++) {
                (&pos[n / 3].x)[n % 3] = patch->was[k][n / 3][n % 3];
            }
            AddWas(pos);
        }
    }
    CutPatches(play, blast);
    CutRoom(play, blast);
    for (i = 0; i < sNearCount; i++) {
        isCut |= sNear[i].isCut;
    }
    gCarveStats[1] = sNearCount;
    if (!isCut) {
        return false;
    }
    arg.patch = NewPatch(NULL);
    arg.blast = blast;
    // Only the first time: the older hole it was made in can be filled up later, and then there's nothing to tell it by.
    if ((blast->isBuried == BURIED_UNKNOWN) && (parent != NULL)) {
        // The other way around: from here to there. In between, everything turns around at every surface.
        sIsBuried = false;
        FindBetween(&toParent, &toParent);
        blast->isBuried = IsBuried(&toParent, parent->isBuried == BURIED) ? BURIED : NOT_BURIED;
    }
    if (blast->isBuried == BURIED_UNKNOWN) {
        blast->isBuried = NOT_BURIED;
    }
    sIsBuried = blast->isBuried == BURIED;
    if (arg.patch != NULL) {
        arg.patch->material = blast->material;
        FindInside(AddDrawnInside, &arg);
    }
    return true;
}

// Making what the game draws out of it

static void* Allocate(u32 size) {
    void* result;

    size = (size + 7) & ~7;
    if ((sPoolUsed + size) > POOL_SIZE) {
        return NULL;
    }
    result = (u8*)sPools[sPool] + sPoolUsed;
    sPoolUsed += size;
    return result;
}

static void SetMtx(Mtx* mtx, const Vec3f* origin, s32 shift) {
    s32 i;

    bzero(mtx, sizeof(Mtx));
    for (i = 0; i < 3; i++) {
        if (shift == 0) {
            mtx->intPart[i][i] = 1;
        } else {
            mtx->fracPart[i][i] = 0x10000 >> shift; // The game only needs a part of the largest size.
        }
        mtx->intPart[3][i] = (s16)(s32)(&origin->x)[i];
    }
    mtx->intPart[3][3] = 1;
}

static s32 IsSameVtx(const Vtx* a, const Vtx* b) {
    return (a->v.ob[0] == b->v.ob[0]) && (a->v.ob[1] == b->v.ob[1]) && (a->v.ob[2] == b->v.ob[2]) &&
           (a->v.tc[0] == b->v.tc[0]) && (a->v.tc[1] == b->v.tc[1]) && (a->v.cn[0] == b->v.cn[0]) &&
           (a->v.cn[1] == b->v.cn[1]) && (a->v.cn[2] == b->v.cn[2]) && (a->v.cn[3] == b->v.cn[3]);
}

// Usually both sides of a wall are drawn around a hole. But the game's camera can end up behind a wall, and has to see
// through it then.
static Gfx sSidesDL[] = {
    gsSPClearGeometryMode(G_CULL_BACK),
    gsSPEndDisplayList(),
};
static s32 sIsOneSided;

static s32 BuildPatch(Patch* patch) {
    Vec3f min = { 32000.0f, 32000.0f, 32000.0f };
    Vec3f max = { -32000.0f, -32000.0f, -32000.0f };
    Vec3f origin;
    Mtx* mtx;
    Vtx* vtx;
    Gfx* gfx;
    Gfx* start;
    Gfx* load = NULL;
    f32 reach = 3.0f; // Every game made it by itself, so it can be a little different.
    f32 scale;
    s32 count = 0;
    s32 numVtx = 0;
    s32 batch = 0;
    s32 shift = 5;
    s32 i;
    s32 k;

    for (i = patch->first; i >= 0; i = sTris[i].next) {
        count++;
        for (k = 0; k < 9; k++) {
            f32 value = (&sTris[i].pos[k / 3].x)[k % 3];

            (&min.x)[k % 3] = MIN((&min.x)[k % 3], value);
            (&max.x)[k % 3] = MAX((&max.x)[k % 3], value);
        }
    }
    if (count == 0) {
        start = gfx = Allocate(sizeof(Gfx));
        if (start == NULL) {
            return false;
        }
        gSPEndDisplayList(gfx++);
        patch->dl = start;
        return true;
    }
    for (k = 0; k < 3; k++) {
        (&origin.x)[k] = (s32)(((&min.x)[k] + (&max.x)[k]) * 0.5f);
        reach = MAX(reach, ((&max.x)[k] - (&min.x)[k]) * 0.5f + 2.0f);
    }
    while ((shift > 0) && ((reach * (1 << shift)) > 32000.0f)) {
        shift--;
    }
    scale = 1 << shift;
    patch->center = origin;
    patch->radius = reach * 1.74f;

    mtx = Allocate(sizeof(Mtx));
    if (mtx == NULL) {
        return false;
    }
    // Every triangle can take a command of its own, and every tenth also has to load its corners.
    start = gfx = Allocate((count + (count / 10) + 14 + MAX_RUNS) * sizeof(Gfx));
    vtx = Allocate(count * 3 * sizeof(Vtx));
    if ((start == NULL) || (vtx == NULL)) {
        return false;
    }
    SetMtx(mtx, &origin, shift);
    gEXMatrixGroupNoInterpolate(gfx++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    gSPMatrix(gfx++, mtx, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    if (patch->isSolid) {
        gSPDisplayList(gfx++, sSidesDL); // The other side can be seen through the hole now.
    }

    for (i = patch->first; i >= 0; i = sTris[i].next) {
        LeftTri* tri = &sTris[i];
        s32 index[3];
        s32 n;

        if ((load == NULL) || (batch > 29)) {
            if (load != NULL) {
                gSPVertex(load, &vtx[numVtx], batch, 0);
                numVtx += batch;
            }
            load = gfx++;
            batch = 0;
        }
        for (k = 0; k < 3; k++) {
            Vtx* corner = &vtx[numVtx + batch];

            for (n = 0; n < 3; n++) {
                f32 value = ((&tri->pos[k].x)[n] - (&origin.x)[n]) * scale;

                corner->v.ob[n] = (s32)((value < 0.0f) ? (value - 0.5f) : (value + 0.5f));
            }
            corner->v.flag = 0;
            corner->v.tc[0] = tri->tc[k][0];
            corner->v.tc[1] = tri->tc[k][1];
            for (n = 0; n < 4; n++) {
                corner->v.cn[n] = tri->color[k][n];
            }
            for (n = 0; n < batch; n++) {
                if (IsSameVtx(&vtx[numVtx + n], corner)) {
                    break;
                }
            }
            index[k] = n;
            if (n == batch) {
                batch++;
            }
        }
        gSP1Triangle(gfx++, index[0], index[1], index[2], 0);
    }
    gSPVertex(load, &vtx[numVtx], batch, 0);
    numVtx += batch;
    if (patch->isSolid) {
        gSPSetGeometryMode(gfx++, G_CULL_BACK);
    }
    gSPPopMatrix(gfx++, G_MTX_MODELVIEW);
    gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    for (i = 0; i < patch->numRuns; i++) {
        gfx->words.w0 = (G_VTX << 24) | (patch->counts[i] << 12) | ((patch->firsts[i] + patch->counts[i]) << 1);
        gfx->words.w1 = patch->addrs[i];
        gfx++;
    }
    gSPEndDisplayList(gfx++);
    patch->dl = start;
    // Many corners turn out to be the same.
    sPoolUsed -= ((count * 3) - numVtx) * sizeof(Vtx);
    return true;
}

static void Redirect(Patch* patch) {
    volatile u32* words = (volatile u32*)&patch->cmd->words;

    if ((words[0] >> 24) == G_DL) {
        words[1] = (u32)patch->dl;
        return;
    }
    // The previous picture may still be busy with it, so at every moment it has to be something that makes sense.
    words[0] = (u32)G_SPNOOP << 24;
    words[1] = (u32)patch->dl;
    words[0] = (u32)G_DL << 24;
}

static void BuildAll(PlayState* play) {
    s32 i;

    for (i = 0; i < sPatchCount; i++) {
        Patch* patch = &sPatches[i];

        if (patch->isUsed && patch->isDirty && BuildPatch(patch)) {
            patch->isDirty = false;
            if (patch->cmd != NULL) {
                Redirect(patch);
            }
        }
    }
}

// The old ones can't be overwritten while the previous picture is still being drawn. So there are two places, and
// everything moves to the other one when the first is full. Returns false if that has to wait.
static s32 MakeRoom(PlayState* play) {
    s32 i;

    if (sPoolUsed < (POOL_SIZE - 0x20000)) {
        return true;
    }
    if ((play->gameplayFrames - sFlipFrame) < 5) {
        return false;
    }
    sFlipFrame = play->gameplayFrames;
    sPool ^= 1;
    sPoolUsed = 0;
    for (i = 0; i < sPatchCount; i++) {
        sPatches[i].isDirty = true;
    }
    BuildAll(play);
    return true;
}

// What people, bullets and vehicles bump into

static s32 GetScenePolyCount(PlayState* play) {
    return (play->colCtx.colHeader != NULL) ? play->colCtx.colHeader->numPolygons : 0;
}

#define IGNORE_ALL ((COLPOLY_IGNORE_CAMERA | COLPOLY_IGNORE_ENTITY | COLPOLY_IGNORE_PROJECTILES) << 13)
static s32 AddColPoly(Chunk* chunk, const Shape* shape, s32 a, s32 b, s32 c, u16 type, u16 flagsA, u16 flagsB) {
    s32 corners[3];
    ColPoly* poly;
    Vec3f ab;
    Vec3f ac;
    Vec3f cross;
    Vec3f pos[3];
    s32 i;
    s32 k;

    corners[0] = a;
    corners[1] = b;
    corners[2] = c;
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            (&pos[i].x)[k] = (&shape->points[corners[i]].pos.x)[k] + (&sCutter.center.x)[k];
        }
    }
    Sub(&pos[1], &pos[0], &ab);
    Sub(&pos[2], &pos[0], &ac);
    Cross(&ab, &ac, &cross);
    if (Dot(&cross, &cross) < SQ(1.5f)) {
        return true; // Too small to bump into
    }
    if ((sFreeColPoly < 0) || (chunk->count >= CHUNK_POLYS)) {
        return false;
    }
    poly = &sColPolys[sFreeColPoly];
    for (i = 0; i < 3; i++) {
        poly->pos[i] = pos[i];
    }
    poly->type = type;
    poly->flagsA = flagsA;
    poly->flagsB = flagsB;
    {
        s16 next = poly->next;

        poly->next = chunk->first;
        chunk->first = sFreeColPoly;
        sFreeColPoly = next;
    }
    sColPolysLeft--;
    chunk->count++;
    chunk->isDirty = true;
    return true;
}

static s32 HasRoom(Chunk* chunk) {
    s32 needed = 4;
    s32 i;

    for (i = 0; i < sKeptCount; i++) {
        needed += sKept[i].count - 2;
    }
    return ((chunk->count + needed) < CHUNK_POLYS) && (sColPolysLeft > needed);
}

static void KeepColPieces(Chunk* chunk, u16 type, u16 flagsA, u16 flagsB) {
    s32 i;
    s32 k;

    for (i = 0; i < sKeptCount; i++) {
        s32 count = sKept[i].count;
        s32 start = FindFanStart(&sKept[i]);

        for (k = 2; k < count; k++) {
            AddColPoly(chunk, &sKept[i], start, (start + k - 1) % count, (start + k) % count, type, flagsA, flagsB);
        }
    }
}

static void Chunk_Update(UNUSED Actor* thisx, UNUSED PlayState* play) {
}

static s32 PlaceChunk(PlayState* play, Chunk* chunk) {
    chunk->actor.bgId = DynaPoly_SetBgActor(play, &play->colCtx.dyna, &chunk->actor.actor, &chunk->header);
    return chunk->actor.bgId < BG_ACTOR_MAX;
}

static Chunk* FindChunk(PlayState* play, const Vec3f* center) {
    Chunk* best = NULL;
    f32 bestDist = 500.0f;
    s32 free = 0;
    s32 i;

    for (i = 0; i < MAX_CHUNKS; i++) {
        Chunk* chunk = &sChunks[i];

        if (chunk->isUsed && (chunk->count < (CHUNK_POLYS - BLAST_POLYS))) {
            Vec3f away;
            f32 dist;

            Sub(&chunk->center, center, &away);
            dist = sqrtf(Dot(&away, &away));
            if (dist < bestDist) {
                best = chunk;
                bestDist = dist;
            }
        }
    }
    if (best != NULL) {
        return best;
    }
    for (i = 0; i < BG_ACTOR_MAX; i++) {
        free += !(play->colCtx.dyna.bgActorFlags[i] & BGACTOR_IN_USE);
    }
    for (i = 0; sIsNext && (i < MAX_CHUNKS); i++) {
        // These take the places of the ones that are there now.
        free += sWorlds[sWorld == &sWorlds[0]].chunks[i].isUsed - sChunks[i].isUsed;
    }
    if (free <= KEPT_FREE) {
        return NULL; // The game needs them for its own doors and platforms.
    }
    for (i = 0; i < MAX_CHUNKS; i++) {
        Chunk* chunk = &sChunks[i];

        if (!chunk->isUsed) {
            Actor* actor = &chunk->actor.actor;

            bzero(&chunk->actor, sizeof(chunk->actor));
            actor->id = ACTOR_EN_A_OBJ;
            actor->category = ACTORCAT_BG;
            actor->room = -1;
            actor->update = Chunk_Update;
            actor->scale.x = actor->scale.y = actor->scale.z = 1.0f;
            chunk->first = -1;
            chunk->count = 0;
            chunk->center = *center;
            bzero(&chunk->header, sizeof(chunk->header));
            chunk->header.vtxList = chunk->verts;
            chunk->header.polyList = chunk->polys;
            // With the same kinds of ground as the area itself
            chunk->header.surfaceTypeList = play->colCtx.colHeader->surfaceTypeList;
            chunk->header.bgCamList = play->colCtx.colHeader->bgCamList;
            chunk->actor.bgId = BG_ACTOR_MAX;
            if (!sIsNext && !PlaceChunk(play, chunk)) {
                return NULL;
            }
            chunk->isUsed = true;
            return chunk;
        }
    }
    return NULL;
}

// There is room for more moving things than the game ever needs.
static void MakeDynaRoom(PlayState* play) {
    DynaCollisionContext* dyna = &play->colCtx.dyna;
    s32 i;

    if (dyna->polyList == sDynaPolys) {
        return;
    }
    for (i = 0; i < MIN(dyna->polyListMax, GAME_POLYS); i++) {
        sDynaPolys[i] = dyna->polyList[i];
    }
    for (i = 0; i < MIN(dyna->vtxListMax, GAME_VERTS); i++) {
        sDynaVerts[i] = dyna->vtxList[i];
    }
    dyna->polyList = sDynaPolys;
    dyna->polyListMax = ARRAY_COUNT(sDynaPolys);
    dyna->vtxList = sDynaVerts;
    dyna->vtxListMax = ARRAY_COUNT(sDynaVerts);
    dyna->polyNodes.tbl = sDynaNodes;
    dyna->polyNodes.maxNodes = ARRAY_COUNT(sDynaNodes);
    dyna->polyNodesMax = ARRAY_COUNT(sDynaNodes);
    dyna->bitFlag |= DYNAPOLY_INVALIDATE_LOOKUP;
}

static void BuildChunk(Chunk* chunk) {
    static s16 heads[512]; // To find a point again without comparing it with all others
    static s16 nexts[CHUNK_VERTS];
    s32 numVerts = 0;
    s32 numPolys = 0;
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < ARRAY_COUNT(heads); i++) {
        heads[i] = -1;
    }
    for (i = chunk->first; i >= 0; i = sColPolys[i].next) {
        ColPoly* from = &sColPolys[i];
        CollisionPoly* poly = &chunk->polys[numPolys];
        Vec3f ab;
        Vec3f ac;
        Vec3f cross;
        s16 pos[3][3];
        s32 index[3];

        if (numVerts > (CHUNK_VERTS - 3)) {
            break;
        }
        for (k = 0; k < 9; k++) {
            f32 value = (&from->pos[k / 3].x)[k % 3];

            pos[k / 3][k % 3] = (s32)((value < 0.0f) ? (value - 0.5f) : (value + 0.5f));
        }
        for (k = 0; k < 3; k++) {
            (&ab.x)[k] = pos[1][k] - pos[0][k];
            (&ac.x)[k] = pos[2][k] - pos[0][k];
        }
        Cross(&ab, &ac, &cross);
        if (Dot(&cross, &cross) < SQ(2.0f)) {
            continue; // Nothing is left of it after that
        }
        for (k = 0; k < 3; k++) {
            s16* head = &heads[(((u32)pos[k][0] * 73) ^ ((u32)pos[k][1] * 151) ^ ((u32)pos[k][2] * 283)) % ARRAY_COUNT(heads)];

            for (n = *head; n >= 0; n = nexts[n]) {
                if ((chunk->verts[n].x == pos[k][0]) && (chunk->verts[n].y == pos[k][1]) &&
                    (chunk->verts[n].z == pos[k][2])) {
                    break;
                }
            }
            if (n < 0) {
                n = numVerts;
                nexts[n] = *head;
                *head = n;
                chunk->verts[n].x = pos[k][0];
                chunk->verts[n].y = pos[k][1];
                chunk->verts[n].z = pos[k][2];
                numVerts++;
            }
            index[k] = n;
        }
        poly->type = from->type;
        poly->flags_vIA = from->flagsA | index[0];
        poly->flags_vIB = from->flagsB | index[1];
        poly->vIC = index[2];
        numPolys++;
    }
    chunk->header.numVertices = numVerts;
    chunk->header.numPolygons = numPolys;
    chunk->isDirty = false;
}

typedef struct {
    Chunk* chunk;
    u16 wallType;
    u16 floorType;
} ColInsideArg;

static void AddColInside(const Shape* shape, void* arg) {
    ColInsideArg* inside = arg;
    Vec3f a;
    Vec3f b;
    Vec3f normal;
    s32 start;
    s32 i;

    Sub(&shape->points[1].pos, &shape->points[0].pos, &a);
    Sub(&shape->points[2].pos, &shape->points[0].pos, &b);
    Cross(&a, &b, &normal);
    Normalize(&normal);
    start = FindFanStart(shape);
    for (i = 2; i < shape->count; i++) {
        AddColPoly(inside->chunk, shape, start, (start + i - 1) % shape->count, (start + i) % shape->count, (normal.y > 0.5f) ? inside->floorType : inside->wallType, 0, 0);
    }
}

// Only what can be seen can be broken, or people could get out of the area. Expects the ones that were drawn in sNear.
#define MAX_PLANES 128
static Vec3f sPlaneNormals[MAX_PLANES];
static f32 sPlaneDists[MAX_PLANES];
static u8 sIsPlaneKept[MAX_PLANES];
static s32 sPlaneCount;

static void RememberPlanes(void) {
    s32 i;
    s32 k;

    sPlaneCount = 0;
    for (i = 0; (i < sNearCount) && (sPlaneCount < MAX_PLANES); i++) {
        if ((!sNear[i].isCut && !sNear[i].isKept) || sNear[i].isInside) {
            continue;
        }
        for (k = 0; k < sPlaneCount; k++) {
            if ((sIsPlaneKept[k] == sNear[i].isKept) && (Dot(&sPlaneNormals[k], &sNear[i].normal) > 0.97f) && (fabsf(sPlaneDists[k] - sNear[i].dist) < 4.0f)) {
                break;
            }
        }
        if (k == sPlaneCount) {
            sPlaneNormals[k] = sNear[i].normal;
            sPlaneDists[k] = sNear[i].dist;
            sIsPlaneKept[k] = sNear[i].isKept;
            sPlaneCount++;
        }
    }
}

static s32 IsPlaneBroken(const Near* near) {
    s32 i;

    for (i = 0; i < sPlaneCount; i++) {
        if ((sIsPlaneKept[i] == near->isKept) && (fabsf(Dot(&sPlaneNormals[i], &near->normal)) > 0.7f) && (fabsf(fabsf(sPlaneDists[i]) - fabsf(near->dist)) < 24.0f)) {
            return true;
        }
    }
    return false;
}

static s32 CountVerts(void) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < MAX_CHUNKS; i++) {
        if (sChunks[i].isUsed) {
            // They are only counted when it's built, but there are almost as many of them.
            count += sChunks[i].isDirty ? MAX(sChunks[i].count, sChunks[i].header.numVertices) : sChunks[i].header.numVertices;
        }
    }
    return count;
}

// The inside always has to fit, or there would be a hole into nothing.
static s32 HasRoomFor(Chunk* chunk) {
    return HasRoom(chunk) && (sColPolysLeft > 300) && (chunk->count < (CHUNK_POLYS - 260));
}

static void CutCollision(PlayState* play, const Blast* blast) {
    static Shape sShape;
    CollisionContext* colCtx = &play->colCtx;
    CollisionHeader* header = colCtx->colHeader;
    ColInsideArg arg;
    Chunk* chunk;
    CollisionPoly* floorPoly;
    Vec3f above = blast->center;
    f32 floorY;
    s32 count = GetScenePolyCount(play);
    s32 isCut = false;
    s32 floorBgId;
    s32 i;
    s32 k;
    s32 n;

    chunk = FindChunk(play, &blast->center);
    if (chunk == NULL) {
        return;
    }
    above.y += 5.0f;
    floorY = BgCheck_EntityRaycastFloor3(colCtx, &floorPoly, &floorBgId, &above);
    arg.chunk = chunk;
    arg.wallType = 0;
    arg.floorType = 0;
    if ((floorY > BGCHECK_Y_MIN) && (Carve_GetBgId(floorBgId) == BGCHECK_SCENE) &&
        (SurfaceType_GetSceneExitIndex(colCtx, floorPoly, floorBgId) == 0)) {
        arg.floorType = arg.wallType = floorPoly->type;
    }
    FindOld(blast, false);
    MakeCutter(blast, blast->isGround);
    sNearCount = 0;
    sWasCount = 0;
    sWasMin = sCutter.min;
    sWasMax = sCutter.max;
    sIsBuried = blast->isBuried == BURIED;
    for (i = 0; i < sTakenCount; i++) {
        CollisionPoly* poly = &header->polyList[sTaken[i]];
        Vec3f pos[3];

        Math_Vec3s_ToVec3f(&pos[0], &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)]);
        Math_Vec3s_ToVec3f(&pos[1], &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)]);
        Math_Vec3s_ToVec3f(&pos[2], &header->vtxList[COLPOLY_VTX_INDEX(poly->vIC)]);
        AddWas(pos);
    }

    for (n = 0; n < MAX_CHUNKS; n++) {
        Chunk* old = &sChunks[n];
        s16 index = old->first;

        if (!old->isUsed) {
            continue;
        }
        old->first = -1;
        while (index >= 0) {
            ColPoly* poly = &sColPolys[index];
            s16 next = poly->next;
            Near* near = AddNear(play, poly->pos, true);


            if (near != NULL) {
                sShape.count = 3;
                for (i = 0; i < 3; i++) {
                    sShape.points[i].pos = near->pos[i];
                }
            }
            if ((near != NULL) && Cut(&sShape, near->dist) && HasRoomFor(old)) {
                u16 type = poly->type;
                u16 flagsA = poly->flagsA;
                u16 flagsB = poly->flagsB;

                poly->next = sFreeColPoly;
                sFreeColPoly = index;
                sColPolysLeft++;
                old->count--;
                KeepColPieces(old, type, flagsA, flagsB);
                old->isDirty = true;
                isCut = true;
            } else {
                poly->next = old->first;
                old->first = index;
            }
            index = next;
        }
    }

    for (i = 0; i < count; i++) {
        CollisionPoly* poly = &header->polyList[i];
        Vec3s* vtx[3];
        Vec3f pos[3];
        Near* near;

        if ((poly->flags_vIA & IGNORE_ALL) == IGNORE_ALL) {
            continue;
        }
        vtx[0] = &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)];
        vtx[1] = &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)];
        vtx[2] = &header->vtxList[COLPOLY_VTX_INDEX(poly->vIC)];
        for (k = 0; k < 3; k++) {
            Math_Vec3s_ToVec3f(&pos[k], vtx[k]);
        }
        n = sNearCount;
        near = AddNear(play, pos, true);
        if (near == NULL) {
            if ((sNearCount > n) && !IsPlaneBroken(&sNear[n])) {
                sNearCount = n;
            } else if (sNearCount > n) {
                AddWas(pos);
            }
            continue;
        }
        if (!IsPlaneBroken(near) || (SurfaceType_GetSceneExitIndex(colCtx, poly, BGCHECK_SCENE) != 0)) {
            sNearCount--; // As if it isn't there
            continue;
        }
        AddWas(pos);
        sShape.count = 3;
        for (k = 0; k < 3; k++) {
            sShape.points[k].pos = near->pos[k];
        }
        if (Cut(&sShape, near->dist) && HasRoomFor(chunk) && (sTakenCount < MAX_TAKEN)) {
            KeepColPieces(chunk, poly->type, poly->flags_vIA & 0xE000, poly->flags_vIB & 0xE000);
            if (COLPOLY_GET_NORMAL(poly->normal.y) < 0.5f) {
                arg.wallType = poly->type;
            }
            sTaken[sTakenCount] = i;
            sTakenFlags[sTakenCount++] = poly->flags_vIA;
            poly->flags_vIA |= IGNORE_ALL;
            isCut = true;
        }
    }
    if (isCut) {
        FindInside(AddColInside, &arg);
    }
}

static void UpdateCollision(PlayState* play) {
    s32 isDirty = false;
    s32 i;

    for (i = 0; i < MAX_CHUNKS; i++) {
        if (sChunks[i].isUsed && sChunks[i].isDirty) {
            BuildChunk(&sChunks[i]);
            GroundGrid_Set(sChunks[i].actor.bgId, &sChunks[i].header);
            isDirty = true;
        }
    }
    if (isDirty) {
        // Right now, or everyone would fall through the ground for a moment.
        play->colCtx.dyna.bitFlag |= DYNAPOLY_INVALIDATE_LOOKUP;
        DynaPoly_UpdateContext(play, &play->colCtx.dyna);
    }
}

// The game goes through a list of triangles one by one. The others are left out of it for a moment, and those that stay
// keep their order, so that it finds exactly the same.
typedef struct {
    u16 node;
    u16 next;
} NearNode;

static NearNode sNearNodes[MAX_CHUNKS * CHUNK_POLYS];
static s32 sNearNodeCount;
static u16 sNearHeads[MAX_CHUNKS][3];
static s16 sNearBgIds[MAX_CHUNKS]; // -1 if it was left alone
static s32 sIsNearOnly;

static void KeepNear(DynaCollisionContext* dyna, SSList* list, f32 minX, f32 maxX, f32 minZ, f32 maxZ) {
    u16* link = &list->head;
    u16 index = list->head;

    while (index != SS_NULL) {
        SSNode* node = &dyna->polyNodes.tbl[index];
        CollisionPoly* poly = &dyna->polyList[node->polyId];
        Vec3s* a = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)];
        Vec3s* b = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)];
        Vec3s* c = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->vIC)];
        u16 next = node->next;

        if (!(((a->x < minX) && (b->x < minX) && (c->x < minX)) || ((a->x > maxX) && (b->x > maxX) && (c->x > maxX)) ||
              ((a->z < minZ) && (b->z < minZ) && (c->z < minZ)) || ((a->z > maxZ) && (b->z > maxZ) && (c->z > maxZ)))) {
            if (sNearNodeCount >= ARRAY_COUNT(sNearNodes)) {
                *link = index; // The rest just stays.
                return;
            }
            sNearNodes[sNearNodeCount].node = index;
            sNearNodes[sNearNodeCount].next = next;
            sNearNodeCount++;
            *link = index;
            link = &node->next;
        }
        index = next;
    }
    *link = SS_NULL;
}

void Carve_BeginNear(PlayState* play, const Vec3f* pos, f32 range) {
    DynaCollisionContext* dyna = &play->colCtx.dyna;
    s32 i;

    if (sIsNearOnly || !sIsOn || sIsBlank || (dyna->polyList != sDynaPolys)) {
        return;
    }
    sIsNearOnly = true;
    sNearNodeCount = 0;
    for (i = 0; i < MAX_CHUNKS; i++) {
        s32 bgId = sChunks[i].actor.bgId;
        DynaLookup* lookup;

        sNearBgIds[i] = -1;
        if (!sChunks[i].isUsed || (bgId < 0) || (bgId >= BG_ACTOR_MAX)) {
            continue;
        }
        lookup = &dyna->bgActors[bgId].dynaLookup;
        sNearBgIds[i] = bgId;
        sNearHeads[i][0] = lookup->floor.head;
        sNearHeads[i][1] = lookup->wall.head;
        sNearHeads[i][2] = lookup->ceiling.head;
        KeepNear(dyna, &lookup->floor, pos->x - range, pos->x + range, pos->z - range, pos->z + range);
        KeepNear(dyna, &lookup->wall, pos->x - range, pos->x + range, pos->z - range, pos->z + range);
        KeepNear(dyna, &lookup->ceiling, pos->x - range, pos->x + range, pos->z - range, pos->z + range);
    }
}

void Carve_EndNear(PlayState* play) {
    DynaCollisionContext* dyna = &play->colCtx.dyna;
    s32 i;

    if (!sIsNearOnly) {
        return;
    }
    sIsNearOnly = false;
    for (i = 0; i < sNearNodeCount; i++) {
        dyna->polyNodes.tbl[sNearNodes[i].node].next = sNearNodes[i].next;
    }
    for (i = 0; i < MAX_CHUNKS; i++) {
        if (sNearBgIds[i] >= 0) {
            DynaLookup* lookup = &dyna->bgActors[sNearBgIds[i]].dynaLookup;

            lookup->floor.head = sNearHeads[i][0];
            lookup->wall.head = sNearHeads[i][1];
            lookup->ceiling.head = sNearHeads[i][2];
        }
    }
}

s32 Carve_GetBgId(s32 bgId) {
    s32 i;

    if (bgId == BGCHECK_SCENE) {
        return bgId;
    }
    for (i = 0; i < MAX_CHUNKS; i++) {
        const Chunk* chunk = &(sIsNext ? &sWorlds[sWorld == &sWorlds[0]] : sWorld)->chunks[i]; // The one that is there

        if (chunk->isUsed && (chunk->actor.bgId == bgId)) {
            return BGCHECK_SCENE; // What's left of the area itself
        }
    }
    return bgId;
}

// Whether it is something that this made
s32 Carve_IsPart(s32 bgId) {
    return (bgId != BGCHECK_SCENE) && (Carve_GetBgId(bgId) == BGCHECK_SCENE);
}

extern s32 D_801ED8B4; // What the last ceiling was part of

// The game takes a floor that is too far up below a ceiling for two things that crush him, and then he starts over at the
// entrance. What is left of a wall never moves, so it can't do that.
RECOMP_HOOK("func_80834600") void Carve_OnCrushed(Player* this, UNUSED PlayState* play) {
    Actor* actor = &this->actor;

    if ((actor->bgCheckFlags & BGCHECKFLAG_CRUSHED) && (Carve_IsPart(actor->floorBgId) || Carve_IsPart(D_801ED8B4))) {
        actor->bgCheckFlags &= ~BGCHECKFLAG_CRUSHED;
    }
}

// Explosions

static void ClearTris(void) {
    s32 i;

    for (i = 0; i < MAX_TRIS; i++) {
        sTris[i].next = i + 1;
    }
    sTris[MAX_TRIS - 1].next = -1;
    sFreeTri = 0;
    sTrisLeft = MAX_TRIS;
    sPatchCount = 0;
    for (i = 0; i < NUM_FOUND; i++) {
        sWorld->found[i] = -1;
    }
}

static void ClearDrawn(void) {
    s32 i;

    ClearTris();
    // The other one, because the previous picture can still be busy with this one.
    sPool ^= 1;
    sPoolUsed = 0;
    for (i = 0; i < MAX_BLASTS; i++) {
        sBlasts[i].isDrawn = false;
    }
}

static void ClearColPolys(void) {
    s32 i;

    for (i = 0; i < MAX_COL_POLYS; i++) {
        sColPolys[i].next = i + 1;
    }
    sColPolys[MAX_COL_POLYS - 1].next = -1;
    sFreeColPoly = 0;
    sColPolysLeft = MAX_COL_POLYS;
    for (i = 0; i < MAX_CHUNKS; i++) {
        sChunks[i].isUsed = false;
    }
    sTakenCount = 0;
}

static void ClearCollision(void) {
    s32 i;

    ClearColPolys();
    GroundGrid_RemoveAll();
    for (i = 0; i < MAX_BLASTS; i++) {
        sBlasts[i].isSolid = false;
    }
}

// How bright the inside of a wall is: bricks with worn corners and mortar between them
static f32 GetBrick(s32 x, s32 y) {
    s32 row = y / 16;
    s32 along = (x + ((row & 1) * 16)) % TEXTURE_SIZE;
    s32 brick = along / 32;
    f32 grain = Texture_Hash(x, y, 1) - 0.5f;
    f32 rough = Texture_Noise(x / 4.0f, y / 4.0f, 16, 16, 2) - 0.5f;
    f32 bend = Texture_Noise(x / 8.0f, y / 8.0f, 8, 8, 3) * 2.2f;
    f32 dx = MIN(along % 32, 31 - (along % 32)) - bend + 0.4f;
    f32 dy = MIN(y % 16, 15 - (y % 16)) - bend + 0.4f;
    f32 inside = ((dx < 3.0f) && (dy < 3.0f)) ? 3.0f - sqrtf(SQ(3.0f - dx) + SQ(3.0f - dy)) : MIN(dx, dy);
    f32 light;

    if (inside < 0.0f) {
        return 96.0f + (grain * 34.0f) + (rough * 30.0f);
    }
    light = 176.0f + (Texture_Hash(brick, row, 4) * 54.0f) + (grain * 26.0f) + (rough * 52.0f);
    if (inside < 1.5f) {
        light += ((y % 16) < 8) ? 22.0f : -44.0f; // The light comes from above.
    }
    // Some of them are cracked.
    if ((Texture_Hash(brick, row, 6) > 0.5f) &&
        (fabsf((along % 32) - 16.0f - ((Texture_Noise(1.0f, y / 4.0f, 16, 16, 7) - 0.5f) * 14.0f)) < 0.8f)) {
        light -= 66.0f;
    }
    return light;
}

// Broken wood: long fibers, with a few splinters and knots
static f32 GetWood(s32 x, s32 y) {
    s32 plank = x / 16;
    s32 at = x % 16;
    f32 bend = Texture_Noise(x / 16.0f, y / 16.0f, 4, 4, 11) * 5.0f;
    f32 line = Texture_Noise((x + bend) / 2.0f, y / 32.0f, 32, 2, 12);
    f32 fine = Texture_Noise(x, y / 8.0f, 64, 8, 13);
    f32 light = 128.0f + (Texture_Hash(plank, 0, 14) * 44.0f) + (line * 58.0f) + (fine * 34.0f) +
                ((Texture_Hash(x, y, 15) - 0.5f) * 12.0f);

    if (fine > 0.86f) {
        light += 34.0f;
    } else if (line < 0.17f) {
        light -= 34.0f;
    }
    if (at == 15) {
        light = 62.0f;
    } else if (at == 0) {
        light += 16.0f;
    }
    return light;
}

// Earth with stones in it, which are lit from above
static f32 GetEarth(s32 x, s32 y) {
    f32 light = 88.0f + (Texture_Noise(x / 16.0f, y / 16.0f, 4, 4, 21) * 58.0f) + (Texture_Noise(x / 6.4f, y / 6.4f, 10, 10, 22) * 46.0f) +
                (Texture_Noise(x / 2.0f, y / 2.0f, 32, 32, 23) * 36.0f) + (Texture_Hash(x, y, 24) * 24.0f);
    s32 i;

    for (i = 0; i < 15; i++) {
        f32 radius = 1.3f + (SQ(Texture_Hash(i, 1, 25)) * 4.6f);
        f32 dx = x - (Texture_Hash(i, 2, 25) * TEXTURE_SIZE);
        f32 dy = y - (Texture_Hash(i, 3, 25) * TEXTURE_SIZE);
        f32 dist;

        dx -= (dx > (TEXTURE_SIZE / 2)) ? TEXTURE_SIZE : (dx < (-TEXTURE_SIZE / 2)) ? -TEXTURE_SIZE : 0;
        dy -= (dy > (TEXTURE_SIZE / 2)) ? TEXTURE_SIZE : (dy < (-TEXTURE_SIZE / 2)) ? -TEXTURE_SIZE : 0;
        dist = sqrtf(SQ(dx * (0.8f + (Texture_Hash(i, 4, 25) * 0.4f))) + SQ(dy)) / radius;
        if (dist < 1.0f) {
            light = 158.0f + (Texture_Hash(i, 5, 25) * 40.0f) - ((dy / radius) * 44.0f) - ((dx / radius) * 18.0f) +
                    (Texture_Hash(x, y, 26) * 18.0f);
        } else if ((dist < 1.45f) && (dy > 0.0f)) {
            light -= 34.0f; // Its shadow
        }
    }
    return light;
}

static void Prepare(void) {
    s32 x;
    s32 y;

    if (sIsReady) {
        return;
    }
    sIsReady = true;
    MakeBalls();
    sWorld = &sWorlds[1];
    ClearTris();
    ClearColPolys();
    sWorld = &sWorlds[0];
    sBlastCount = 0;
    ClearDrawn();
    ClearCollision();
    for (y = 0; y < TEXTURE_SIZE; y++) {
        for (x = 0; x < TEXTURE_SIZE; x++) {
            s32 at = (y * TEXTURE_SIZE) + x;

            sTextures[0][at] = CLAMP(GetBrick(x, y), 0.0f, 255.0f);
            sTextures[1][at] = CLAMP(GetWood(x, y), 0.0f, 255.0f);
            sTextures[2][at] = CLAMP(GetEarth(x, y), 0.0f, 255.0f);
        }
    }
}

static s32 IsFull(void) {
    return (sColPolysLeft < (BLAST_POLYS + 100)) || (CountVerts() > (DYNA_VERTS - GAME_VERTS - 500)) ||
           (sTakenCount > (MAX_TAKEN - 150)) || (sTrisLeft < 1200) || (sPatchCount > (MAX_PATCHES - 80));
}

#include "flood.h"

static s32 sIsSuspended; // Everything was put back for a moment, and has to come back at once.

static s32 DoBlast(PlayState* play, Blast* blast) {
    // An invisible wall in a hole is worse than no hole.
    if ((play->colCtx.colHeader == NULL) || IsFull()) {
        return false;
    }
    MakeDynaRoom(play);
    if (FindChunk(play, &blast->center) == NULL) {
        return false;
    }
    if (!CutDrawn(play, blast)) {
        return false;
    }
    if (!blast->isSolid) {
        RememberPlanes();
        CutCollision(play, blast);
        blast->isSolid = true;
    }
    blast->isDrawn = true;
    if (!sIsNext) {
        sIsBlank = false;
        Destruction_ClearSoot(play, &blast->center, blast->radius);
        Splatter_OnHole(&blast->center, blast->radius);
        if (!sIsSuspended) {
            Flood_OnHole(play, blast);
        }
    }
    return true;
}

// Holes that were filled up again to make room for others. The other players have to do the same, or someone would stand
// in a hole that isn't there for someone else.
#define MAX_FILLED 40
#define MATERIAL_FILLED 3

static Blast sFilled[MAX_FILLED];
static s32 sNextFilled;
static s32 sMustRedo;

static void Restore(PlayState* play);

// The same things about every hole as in Blast, but for the next one
typedef struct {
    u8 isDrawn;
    u8 isSolid;
    u8 isFine;
    u8 isTried;
    u8 isGone; // It won't be in the next one. Until then it's still there. HEARD_GONE if another player said so.
} NextBlast;

#define HEARD_GONE 2
static NextBlast sNextBlasts[MAX_BLASTS];
static s32 sIsMakingNext;

static void RemoveBlast(s32 index, s32 isTold) {
    s32 i;

    Destruction_DropSoot(sBlasts[index].scene, &sBlasts[index].center, sBlasts[index].radius);
    if (isTold) {
        Blast* filled = &sFilled[sNextFilled];

        *filled = sBlasts[index];
        filled->material = MATERIAL_FILLED;
        filled->known = 0; // An explosion happens in every game, but this only here.
        filled->radius = 1.0f; // In use
        sNextFilled = (sNextFilled + 1) % MAX_FILLED;
    }
    sBlastCount--;
    for (i = index; i < sBlastCount; i++) {
        sBlasts[i] = sBlasts[i + 1];
        sNextBlasts[i] = sNextBlasts[i + 1];
    }
}

static s32 IsNearAnyone(PlayState* play, Blast* blast) {
    s32 i;

    if (Math_Vec3f_DistXZ(&GET_PLAYER(play)->actor.world.pos, &blast->center) < (blast->radius + 180.0f)) {
        return true;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_GetFriend(i);

        if ((friend != NULL) && (Math_Vec3f_DistXZ(&friend->actor.world.pos, &blast->center) < (blast->radius + 180.0f))) {
            return true;
        }
    }
    return false;
}

// The oldest one that isn't here, or the oldest one here that nobody is close to
static s32 FindOldest(PlayState* play, s32 isHere) {
    s32 best = -1;
    s32 i;

    for (i = 0; i < sBlastCount; i++) {
        if (!sNextBlasts[i].isGone && ((sBlasts[i].scene == play->sceneId) == isHere) && ((best < 0) || (sBlasts[i].time < sBlasts[best].time)) &&
            (!isHere || !IsNearAnyone(play, &sBlasts[i]))) {
            best = i;
        }
    }
    return best;
}

static void SetTaken(PlayState* play, s32 isTaken) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 i;

    for (i = 0; i < sTakenCount; i++) {
        header->polyList[sTaken[i]].flags_vIA = sTakenFlags[i] | (isTaken ? IGNORE_ALL : 0);
    }
}

// Everything between two of these is about the other one.
static void Switch(PlayState* play) {
    s32 i;

    SetTaken(play, false);
    sWorld = &sWorlds[sWorld == &sWorlds[0]];
    SetTaken(play, true);
    sIsNext ^= 1;
    for (i = 0; i < sBlastCount; i++) {
        Blast* blast = &sBlasts[i];
        NextBlast* next = &sNextBlasts[i];
        NextBlast was = *next;

        next->isDrawn = blast->isDrawn;
        next->isSolid = blast->isSolid;
        next->isFine = blast->isFine;
        blast->isDrawn = was.isDrawn;
        blast->isSolid = was.isSolid;
        blast->isFine = was.isFine;
    }
}

static void ForgetNext(void) {
    s32 i;

    if (sIsMakingNext) {
        sIsMakingNext = false;
        sWorld = &sWorlds[sWorld == &sWorlds[0]];
        ClearTris();
        ClearColPolys();
        sWorld = &sWorlds[sWorld == &sWorlds[0]];
    }
    for (i = 0; i < MAX_BLASTS; i++) {
        s32 isGone = sNextBlasts[i].isGone;

        bzero(&sNextBlasts[i], sizeof(NextBlast));
        sNextBlasts[i].isGone = isGone;
    }
}

// Everything once more, from what the area looked like at first
static void StartNext(void) {
    ForgetNext();
    sIsMakingNext = true;
}

// There's only room for so many holes in an area. Fills up some of the oldest, so that this doesn't happen every time.
static void FillOldest(PlayState* play) {
    s32 here = 0;
    s32 count;
    s32 i;

    if (sIsMakingNext) {
        return;
    }
    for (i = 0; i < sBlastCount; i++) {
        here += sBlasts[i].scene == play->sceneId;
    }
    if (here < 8) {
        return; // Then something else is in the way.
    }
    count = here / 4;
    for (i = 0; i < count; i++) {
        s32 oldest = FindOldest(play, true);

        if (oldest < 0) {
            break;
        }
        sNextBlasts[oldest].isGone = true;
    }
    if (i != 0) {
        StartNext();
    }
}

// There won't be room for many more, and the next one takes a while.
static s32 IsAlmostFull(void) {
    return (sBlastCount > (MAX_MADE - 10)) || (sColPolysLeft < (BLAST_POLYS + 900)) ||
           (CountVerts() > (DYNA_VERTS - GAME_VERTS - 1300)) || (sTakenCount > (MAX_TAKEN - 300)) || (sTrisLeft < 2400) ||
           (sPatchCount > (MAX_PATCHES - 240));
}

// From one update to the next, everything is replaced.
static void UseNext(PlayState* play) {
    World* old = sWorld;
    s32 i;

    sFlipFrame = play->gameplayFrames;
    Switch(play);
    sIsNext = false;
    sIsMakingNext = false;
    sPool ^= 1;
    sPoolUsed = 0;
    BuildAll(play);
    for (i = 0; i < old->patchCount; i++) {
        Patch* patch = &old->patches[i];

        if ((patch->cmd != NULL) && (FindPatch(sWorld, patch->cmd) == NULL)) {
            volatile u32* words = (volatile u32*)&patch->cmd->words;

            words[0] = (u32)G_SPNOOP << 24;
            words[1] = patch->words[1];
            words[0] = patch->words[0];
        }
    }
    for (i = 0; i < MAX_CHUNKS; i++) {
        if (old->chunks[i].isUsed) {
            DynaPoly_DeleteBgActor(play, &play->colCtx.dyna, old->chunks[i].actor.bgId);
        }
    }
    GroundGrid_RemoveAll();
    DynaPoly_UpdateContext(play, &play->colCtx.dyna);
    for (i = 0; i < MAX_CHUNKS; i++) {
        if (sChunks[i].isUsed) {
            PlaceChunk(play, &sChunks[i]);
            sChunks[i].isDirty = true;
        }
    }
    UpdateCollision(play);
    if (sHasFoundWater) {
        Flood_Make(play);
    }
    for (i = sBlastCount - 1; i >= 0; i--) {
        if (sNextBlasts[i].isGone) {
            if (sBlasts[i].scene == play->sceneId) {
                Flood_OnHole(play, &sBlasts[i]);
            }
            Splatter_OnHole(&sBlasts[i].center, sBlasts[i].radius); // What was in it is below the ground now.
            RemoveBlast(i, sNextBlasts[i].isGone != HEARD_GONE);
        }
    }
    sIsBlank = (sPatchCount == 0) && (sTakenCount == 0);
    sWorld = old;
    ClearTris();
    ClearColPolys();
    sWorld = &sWorlds[old == &sWorlds[0]];
    bzero(sNextBlasts, sizeof(sNextBlasts));
    Surface_Forget();
}

// A few holes of the next one
#define NEXT_TIME (OS_CPU_COUNTER / 1000 * 5)
static void MakeNext(PlayState* play) {
    u32 start = osGetCount();
    s32 isDone = true;
    s32 i;

    Switch(play);
    for (i = 0; i < sBlastCount; i++) {
        Blast* blast = &sBlasts[i];
        NextBlast* next = &sNextBlasts[i];

        if (next->isTried || next->isGone || (blast->scene != play->sceneId) || (blast->room != play->roomCtx.curRoom.num)) {
            continue;
        }
        if ((osGetCount() - start) > NEXT_TIME) {
            isDone = false;
            break;
        }
        next->isTried = true;
        DoBlast(play, blast);
    }
    Switch(play);
    if (!isDone || ((osGetCount() - start) > NEXT_TIME) || ((play->gameplayFrames - sFlipFrame) < 5)) {
        return; // Or the previous picture may still be busy with the other pool.
    }
    for (i = 0; i < sBlastCount; i++) {
        if (sNextBlasts[i].isGone && (sBlasts[i].scene == play->sceneId) && IsNearAnyone(play, &sBlasts[i])) {
            return; // They could be in it.
        }
    }
    UseNext(play);
}

// Almost the same hole once more is a lot of work for nothing, and the more there are in one place the longer each takes.
static Blast* FindSame(s32 scene, const Vec3f* center, const Vec3f* normal, f32 radius, s32 isGround) {
    s32 i;

    for (i = 0; i < sBlastCount; i++) {
        Blast* blast = &sBlasts[i];

        if ((blast->scene == scene) && blast->isDrawn && !sNextBlasts[i].isGone && (blast->isGround == isGround) &&
            (blast->radius > (radius * 0.85f)) && (Dot(&blast->normal, normal) > 0.8f) &&
            (Math_Vec3f_DistXYZ(&blast->center, (Vec3f*)center) < (radius * (isGround ? 0.3f : 0.2f)))) {
            return blast;
        }
    }
    return NULL;
}

static Blast* AddBlast(PlayState* play, const Vec3f* center, const Vec3f* normal, f32 radius, f32 floorY, s32 material,
                       s32 isGround) {
    Blast* blast = FindSame(play->sceneId, center, normal, radius, isGround);

    if (blast != NULL) {
        sRimCount = 0;
        return blast;
    }
    if (sBlastCount >= MAX_MADE) {
        s32 oldest = FindOldest(play, false);

        if (oldest >= 0) {
            RemoveBlast(oldest, true);
        }
    }
    if (IsAlmostFull()) {
        FillOldest(play);
    }
    if ((sBlastCount >= MAX_MADE) || IsFull()) {
        return NULL;
    }
    bzero(&sNextBlasts[sBlastCount], sizeof(NextBlast));
    blast = &sBlasts[sBlastCount++];
    blast->scene = play->sceneId;
    blast->room = play->roomCtx.curRoom.num;
    blast->material = material;
    blast->isGround = isGround;
    blast->isDrawn = blast->isSolid = false;
    blast->isBuried = BURIED_UNKNOWN;
    // The same shape in every game
    blast->seed = ((u32)(s32)(center->x * 0.25f) * 73856093U) ^ ((u32)(s32)(center->y * 0.25f) * 19349663U) ^
                  ((u32)(s32)(center->z * 0.25f) * 83492791U);
    blast->time = Respawn_GetTime();
    blast->center = *center;
    blast->normal = *normal;
    blast->radius = radius;
    blast->floorY = floorY;
    // Every game that is here makes the same hole by itself. Those where that didn't work get to hear about it later, or
    // they would see someone fall through the ground.
    blast->known = 0;
    blast->wait = 60;
    if (!DoBlast(play, blast)) {
        sBlastCount--;
        return NULL;
    }
    BuildAll(play);
    UpdateCollision(play);
    Surface_Forget();
    return blast;
}

s32 Carve_Wall(PlayState* play, Vec3f* pos, Vec3f* normal, s32 isWood, f32 radius) {
    Vec3f center;
    CollisionPoly* poly;
    f32 floorY;

    if (!sIsOn) {
        Carve_Update(play);
    }
    if (!sIsOn || !MakeRoom(play)) {
        return false;
    }
    center.x = pos->x + (normal->x * 4.0f);
    center.y = pos->y + (normal->y * 4.0f);
    center.z = pos->z + (normal->z * 4.0f);
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &center);
    return AddBlast(play, &center, normal, radius, floorY, isWood ? 1 : 0, false) != NULL;
}

s32 Carve_Ground(PlayState* play, Vec3f* pos, Vec3f* normal, s32 isWood, f32 radius) {
    Vec3f center = *pos;
    s32 i;

    if (!sIsOn) {
        Carve_Update(play);
    }
    if (!sIsOn || !MakeRoom(play)) {
        return false;
    }
    // More of them in the same place make it wider, but not deeper. It has to be possible to get out again.
    for (i = 0; i < sBlastCount; i++) {
        Blast* blast = &sBlasts[i];

        if ((blast->scene == play->sceneId) && blast->isGround && (fabsf(blast->center.y - pos->y) < 60.0f) &&
            ((SQ(blast->center.x - pos->x) + SQ(blast->center.z - pos->z)) < SQ(blast->radius))) {
            center.y = MAX(center.y, blast->center.y - 2.0f);
        }
    }
    center.y += 2.0f;
    return AddBlast(play, &center, normal, radius, BGCHECK_Y_MIN, isWood ? 1 : 2, true) != NULL;
}

s32 Carve_GetRim(Vec3f** rim) {
    *rim = sRim;
    return sRimCount;
}

// Puts everything back
static void Restore(PlayState* play) {
    s32 i;

    sMustRedo |= sIsMakingNext;
    ForgetNext();
    for (i = 0; i < sPatchCount; i++) {
        Patch* patch = &sPatches[i];

        if (patch->cmd != NULL) {
            volatile u32* words = (volatile u32*)&patch->cmd->words;

            words[0] = (u32)G_SPNOOP << 24;
            words[1] = patch->words[1];
            words[0] = patch->words[0];
        }
    }
    SetTaken(play, false);
    for (i = 0; i < MAX_CHUNKS; i++) {
        if (sChunks[i].isUsed) {
            DynaPoly_DeleteBgActor(play, &play->colCtx.dyna, sChunks[i].actor.bgId);
        }
    }
    ClearDrawn();
    ClearCollision();
    if (sIsSuspended) {
        RemoveBoxes(play);
    } else {
        Flood_Forget(play);
    }
    DynaPoly_UpdateContext(play, &play->colCtx.dyna);
    sIsBlank = true;
    Surface_Forget();
}

static s32 sHasNews; // Another player made a hole here before we came.
// Expects that the area is there, and that no other part of it is being loaded.
void Carve_Update(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    s32 isNew = false;
    s32 isOn = Carve_IsEnabled();
    s32 isLate = false;
    u32 start = osGetCount();
    s32 i;

    Prepare();
    if (!isOn) {
        if (sIsOn && !sIsBlank) {
            Restore(play);
        }
        sIsOn = false;
        return;
    }
    for (i = 0; i < sBlastCount; i++) {
        sBlasts[i].wait -= sBlasts[i].wait > 0;
    }
    if (play->roomCtx.prevRoom.num >= 0) {
        return; // Still on the way from one room to another
    }
    if (!sIsOn || (sRoom != room->segment) || (sRoomNum != room->num)) {
        if (sIsOn && (sRoomNum >= 0)) {
            // The other room is gone, but its walls would still be there.
            sMustRedo |= sIsMakingNext;
            ForgetNext();
            ClearDrawn();
            Flood_Forget(play);
        }
        sIsOn = true;
        sRoom = room->segment;
        sRoomNum = room->num;
        isNew = true;
    }
    if (sMustRedo) {
        sMustRedo = false;
        StartNext();
    }
    if (!isNew) {
        Flood_Update(play);
    }
    if (sIsMakingNext && !isNew) {
        MakeNext(play);
        return;
    }
    if (sHasNews && MakeRoom(play)) {
        sHasNews = false;
        isNew = true;
    }
    if (!isNew) {
        return;
    }
    for (i = 0; i < sBlastCount; i++) {
        Blast* blast = &sBlasts[i];

        if ((blast->scene == play->sceneId) && (blast->room == room->num) && !blast->isDrawn) {
            if (IsFull()) {
                FillOldest(play);
                break;
            }
            if (!sIsSuspended && ((osGetCount() - start) > (OS_CPU_COUNTER / 1000 * 15))) {
                isLate = true;
                break;
            }
            // What is behind a wall decides whether it can be broken, so everything has to be there.
            if (DoBlast(play, blast)) {
                UpdateCollision(play);
            }
        }
    }
    if (sIsSuspended && sHasFoundWater) {
        Flood_Make(play);
    }
    sIsSuspended = false;
    sHasNews |= isLate;
    if (!sIsBlank) {
        BuildAll(play);
        Surface_Forget();
    }
}

// Behind some walls the game has no ground at all. Like the edge of an area, that can't be walked into.
void Carve_HoldPlayer(PlayState* play) {
    static Vec3f sSafePos;
    static f32 sSafeFloor;
    static s32 sSafeScene = -1;
    Player* player = GET_PLAYER(play);
    Actor* actor = &player->actor;

    if (sIsBlank || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        sSafeScene = -1;
        return;
    }
    if (actor->floorHeight > BGCHECK_Y_MIN) {
        sSafePos = actor->world.pos;
        sSafeFloor = actor->floorHeight;
        sSafeScene = play->sceneId;
        return;
    }
    if ((sSafeScene != play->sceneId) || (player->rideActor != NULL) || Player_InCsMode(play)) {
        return;
    }
    actor->world.pos.x = sSafePos.x;
    actor->world.pos.y = MAX(actor->world.pos.y, sSafeFloor);
    actor->world.pos.z = sSafePos.z;
    actor->prevPos = actor->world.pos;
    actor->floorHeight = sSafeFloor;
    player->speedXZ = 0.0f;
}

s32 Carve_IsInGround(const Vec3f* pos) {
    s32 i;

    if (sIsBlank) {
        return false;
    }
    for (i = 0; i < sBlastCount; i++) {
        const Blast* blast = &sBlasts[i];
        f32 reach = blast->radius * 1.15f;

        if (blast->isDrawn && blast->isGround && (blast->center.y > (pos->y + 2.0f)) &&
            (fabsf(blast->center.x - pos->x) < reach) && (fabsf(blast->center.z - pos->z) < reach) &&
            (Math_Vec3f_DistXYZ((Vec3f*)&blast->center, (Vec3f*)pos) < reach)) {
            return true;
        }
    }
    return false;
}

// Whether an explosion took something away from a thing that is about to disappear. If it didn't, what is left of the rest
// can stay the way it is, and that saves a lot of work.
s32 Carve_HasCut(PlayState* play, CarveIsPart isPart) {
    CollisionHeader* header = play->colCtx.colHeader;
    Vec3f pos[3];
    s32 i;
    s32 k;
    s32 n;

    if (!sIsOn || sIsBlank) {
        return false;
    }
    for (i = 0; i < sPatchCount; i++) {
        Patch* patch = &sPatches[i];

        for (k = 0; k < patch->numWas; k++) {
            for (n = 0; n < 9; n++) {
                (&pos[n / 3].x)[n % 3] = patch->was[k][n / 3][n % 3];
            }
            if (isPart(pos, false)) {
                return true;
            }
        }
    }
    for (i = 0; i < sTakenCount; i++) {
        CollisionPoly* poly = &header->polyList[sTaken[i]];

        Math_Vec3s_ToVec3f(&pos[0], &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)]);
        Math_Vec3s_ToVec3f(&pos[1], &header->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)]);
        Math_Vec3s_ToVec3f(&pos[2], &header->vtxList[COLPOLY_VTX_INDEX(poly->vIC)]);
        if (isPart(pos, true)) {
            return true;
        }
    }
    return false;
}

void Carve_Suspend(PlayState* play) {
    if (sIsOn && !sIsBlank) {
        sIsSuspended = true;
        Restore(play);
        sIsOn = false;
    }
}

// The area is left. The game loads it again as it was.
void Carve_Reset(void) {
    s32 i;

    if (!sIsReady) {
        return;
    }
    for (i = sBlastCount - 1; i >= 0; i--) {
        if (sNextBlasts[i].isGone) {
            RemoveBlast(i, sNextBlasts[i].isGone != HEARD_GONE);
        }
    }
    ForgetNext();
    ClearDrawn();
    ClearCollision();
    Flood_Forget(NULL);
    sIsSuspended = false;
    sIsBlank = true;
    sIsOn = false;
    sRoom = NULL;
    sRoomNum = -1;
}

// Everything after this moment never happened.
void Carve_Forget(u32 time) {
    s32 count = 0;
    s32 i;

    ForgetNext();
    for (i = 0; i < sBlastCount; i++) {
        if (sBlasts[i].time <= time) {
            sNextBlasts[count] = sNextBlasts[i];
            sBlasts[count++] = sBlasts[i];
        }
    }
    sBlastCount = count;
}

void Carve_ForgetAll(void) {
    ForgetNext();
    bzero(sNextBlasts, sizeof(sNextBlasts));
    sBlastCount = 0;
    bzero(sFilled, sizeof(sFilled));
}

// We join someone else's game. With our own holes on top of theirs there would soon be no room for new ones.
void Carve_StartOver(void) {
    Carve_ForgetAll();
    sMustRedo = true;
}

void Carve_Tell(void) {
    s32 i;

    for (i = 0; sIsReady && (i < sBlastCount); i++) {
        if ((sBlasts[i].wait == 0) && !sNextBlasts[i].isGone && Link_CanTell(sBlasts[i].known)) {
            Blast news = sBlasts[i];

            sBlasts[i].known |= gLinkTell;
            news.isDrawn = news.isSolid = false;
            Link_Tell(MEM_BLAST, news.time, &news, sizeof(Blast));
        }
    }
    for (i = 0; i < MAX_FILLED; i++) {
        if ((sFilled[i].radius > 0.0f) && Link_CanTell(sFilled[i].known)) {
            sFilled[i].known |= gLinkTell;
            Link_Tell(MEM_BLAST, sFilled[i].time, &sFilled[i], sizeof(Blast));
        }
    }
}

static Blast* FindSame(s32 scene, const Vec3f* center, const Vec3f* normal, f32 radius, s32 isGround);

void Carve_Learn(PlayState* play, void* data, s32 bytes) {
    Blast* news = data;
    f32 reach = 1.0f;
    s32 i;

    if (!MEM_IS(Blast, bytes) || (news->material > MATERIAL_FILLED)) {
        return;
    }
    if (news->material == MATERIAL_FILLED) {
        reach = 6.0f;
    }
    Prepare();
    for (i = 0; i < sBlastCount; i++) {
        if ((sBlasts[i].scene == news->scene) && (sBlasts[i].isGround == news->isGround) &&
            (fabsf(sBlasts[i].center.x - news->center.x) < reach) && (fabsf(sBlasts[i].center.y - news->center.y) < reach) &&
            (fabsf(sBlasts[i].center.z - news->center.z) < reach)) {
            if ((news->material == MATERIAL_FILLED) && !sNextBlasts[i].isGone) {
                if (news->scene == play->sceneId) {
                    sNextBlasts[i].isGone = HEARD_GONE;
                    sMustRedo = true;
                } else {
                    RemoveBlast(i, false);
                }
            }
            return;
        }
    }
    if ((news->material == MATERIAL_FILLED) ||
        (FindSame(news->scene, &news->center, &news->normal, news->radius, news->isGround) != NULL)) {
        return; // Or almost the same one was made here.
    }
    if (sBlastCount >= MAX_BLASTS) {
        i = FindOldest(play, false);
        if (i < 0) {
            FillOldest(play);
            return; // They have too many as well, so some will be filled up there too.
        }
        RemoveBlast(i, true);
    }
    bzero(&sNextBlasts[sBlastCount], sizeof(NextBlast));
    sBlasts[sBlastCount] = *news;
    sBlasts[sBlastCount].isDrawn = sBlasts[sBlastCount].isSolid = false;
    sBlasts[sBlastCount++].known = 0xFF;
    sHasNews |= news->scene == play->sceneId;
}

void Carve_MarkKnown(u8 set, u8 clear) {
    s32 i;

    for (i = 0; i < sBlastCount; i++) {
        LINK_MARK(sBlasts[i].known, set, clear);
    }
    for (i = 0; i < MAX_FILLED; i++) {
        LINK_MARK(sFilled[i].known, set, clear);
    }
}

// For everything that wants to know what is drawn. Returns false after the last one.
s32 Carve_GetTriangle(s32* patchIndex, s32* triIndex, s16 pos[3][3], s16* isClear) {
    s32 i;
    s32 k;

    if (*patchIndex < 0) {
        *patchIndex = 0;
        *triIndex = (sPatchCount > 0) ? sPatches[0].first : -1;
    }
    while (*triIndex < 0) {
        if (++(*patchIndex) >= sPatchCount) {
            return false;
        }
        *triIndex = sPatches[*patchIndex].first;
    }
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            f32 value = (&sTris[*triIndex].pos[i].x)[k];

            pos[i][k] = (s32)((value < 0.0f) ? (value - 0.5f) : (value + 0.5f));
        }
    }
    *isClear = sPatches[*patchIndex].isClear;
    *triIndex = sTris[*triIndex].next;
    return true;
}

// The insides of the holes. Everything else is drawn along with the area itself.
static void CheckSides(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Vec3f head = player->actor.world.pos;

    head.y = MAX(player->bodyPartsPos[PLAYER_BODYPART_HEAD].y, head.y + 15.0f);
    sIsOneSided = Surface_IsSeenBetween(play, &head, &play->view.eye);
    // Only this changes, because the previous picture may still be busy with it.
    sSidesDL[0].words.w1 = sIsOneSided ? G_CULL_BACK : 0;
}

void Carve_Draw(PlayState* play, u8 light) {
    s32 material;
    s32 i;

    if (sIsBlank || !sIsOn) {
        return;
    }
    CheckSides(play);
    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_25);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_LIGHTING);
    if (!sIsOneSided) {
        gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    }
    gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, SHADE, 0, 0, 0, 0, 1, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, light, light, light, 255);
    gSPMatrix(POLY_OPA_DISP++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    for (material = 0; material < 3; material++) {
        s32 isLoaded = false;

        for (i = 0; i < sPatchCount; i++) {
            Patch* patch = &sPatches[i];
            f32 dx = patch->center.x - play->view.eye.x;
            f32 dy = patch->center.y - play->view.eye.y;
            f32 dz = patch->center.z - play->view.eye.z;

            if ((patch->cmd != NULL) || (patch->material != material) || (patch->dl == NULL) ||
                (((dx * (play->view.at.x - play->view.eye.x)) + (dy * (play->view.at.y - play->view.eye.y)) +
                  (dz * (play->view.at.z - play->view.eye.z))) <
                 (-patch->radius * Math_Vec3f_DistXYZ(&play->view.at, &play->view.eye)))) {
                continue;
            }
            if (!isLoaded) {
                gDPPipeSync(POLY_OPA_DISP++);
                gDPLoadTextureBlock(POLY_OPA_DISP++, sTextures[material], G_IM_FMT_I, G_IM_SIZ_8b, TEXTURE_SIZE,
                                    TEXTURE_SIZE, 0, G_TX_WRAP, G_TX_WRAP, 6, 6, G_TX_NOLOD, G_TX_NOLOD);
                isLoaded = true;
            }
            gSPDisplayList(POLY_OPA_DISP++, patch->dl);
        }
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    CLOSE_DISPS(play->state.gfxCtx);
}
