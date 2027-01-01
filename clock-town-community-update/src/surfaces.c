#include "base.h"
#include "carve.h"

// The game has walls that nobody can see, above most counters for example. They are only there to stop Link, but the
// normal way to look for a wall can't tell them apart from the others. This compares what is hit with what is drawn.

#define MAX_TRIANGLES 12000
#define BOX_TRIANGLES 12
#define MAX_POSTS 48
#define MAX_NEAR 96

typedef struct {
    s16 pos[3][3];
    s16 isClear; // See-through, like light that falls through a window
} Triangle;

typedef struct {
    s16 min[3];
    s16 max[3];
} Box;

// Things that always face the camera, like poles
typedef struct {
    Vec3f pos;
    f32 radius;
    f32 bottom;
    f32 top;
} Post;

static Triangle sTriangles[MAX_TRIANGLES];
static Vec3f sNormals[MAX_TRIANGLES]; // All zero for a triangle without a surface
static f32 sDists[MAX_TRIANGLES];     // Of its plane
static Box sBoxes[(MAX_TRIANGLES / BOX_TRIANGLES) + 1];
static s32 sCount;
static Post sPosts[MAX_POSTS];
static s32 sPostCount;
static s32 sIsUsable; // False if there's too much to remember, or if the area is a flat picture
static void* sRoom;
static s16 sScene = -1;
static s8 sRoomNum = -1;

// While reading
static Vtx* sLoaded[64];
static Vec3f sMtxPos;
static s32 sHasMtx;
static s32 sIsClear;
static u8* sSegment[4];

static CollisionPoly sFound; // Like the one that was hit, but with the slope of what is drawn there

void Surface_Forget(void) {
    sRoom = NULL;
}

static void* ToPtr(u32 addr) {
    u32 segment = addr >> 24;

    return ((segment < 4) && (sSegment[segment] != NULL)) ? (sSegment[segment] + (addr & 0xFFFFFF)) : NULL;
}

static void AddTriangle(u32 corners) {
    Vtx* vtx[3];
    Triangle* triangle;
    s32 i;
    s32 k;

    for (i = 0; i < 3; i++) {
        vtx[i] = sLoaded[(((corners >> (16 - (i * 8))) & 0xFF) / 2) % 64];
        if (vtx[i] == NULL) {
            return;
        }
    }
    if ((vtx[0] == vtx[1]) || (vtx[1] == vtx[2]) || (vtx[0] == vtx[2])) {
        return; // Taken out by an explosion
    }
    if (sHasMtx) {
        Post* post = (sPostCount > 0) ? &sPosts[sPostCount - 1] : NULL;

        if ((post == NULL) || (post->pos.x != sMtxPos.x) || (post->pos.y != sMtxPos.y) || (post->pos.z != sMtxPos.z)) {
            if (sPostCount >= MAX_POSTS) {
                return;
            }
            post = &sPosts[sPostCount++];
            post->pos = sMtxPos;
            post->radius = 0.0f;
            post->bottom = 32000.0f;
            post->top = -32000.0f;
        }
        for (i = 0; i < 3; i++) {
            post->radius = MAX(post->radius, fabsf((f32)vtx[i]->v.ob[0]));
            post->bottom = MIN(post->bottom, sMtxPos.y + vtx[i]->v.ob[1]);
            post->top = MAX(post->top, sMtxPos.y + vtx[i]->v.ob[1]);
        }
        return;
    }
    if (sCount >= MAX_TRIANGLES) {
        sIsUsable = false;
        return;
    }
    triangle = &sTriangles[sCount++];
    triangle->isClear = sIsClear;
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            triangle->pos[i][k] = vtx[i]->v.ob[k];
        }
    }
}

#ifndef SURFACES_GFX
#define SURFACES_GFX Gfx
#endif

static void ReadDL(SURFACES_GFX* gfx, s32 depth) {
    u32 half = 0;
    s32 i;

    if ((gfx == NULL) || (depth > 8)) {
        return;
    }
    for (i = 0; i < 6000; i++, gfx++) {
        u32 w0 = gfx->words.w0;
        u32 w1 = gfx->words.w1;

        switch (w0 >> 24) {
            case G_ENDDL:
                return;
            case G_DL:
                ReadDL(ToPtr(w1), depth + 1);
                if ((w0 >> 16) & 1) {
                    return;
                }
                break;
            case G_RDPHALF_1:
                half = w1;
                break;
            case G_BRANCH_Z:
                ReadDL(ToPtr(half), depth + 1);
                break;
            case G_MTX:
                if ((w1 >> 24) == 0x03) {
                    Mtx* mtx = ToPtr(w1);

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
                Vtx* vtx = ToPtr(w1);
                s32 count = (w0 >> 12) & 0xFF;
                s32 first = ((w0 >> 1) & 0x7F) - count;
                s32 k;

                for (k = 0; k < count; k++) {
                    if (((first + k) >= 0) && ((first + k) < 64)) {
                        sLoaded[first + k] = (vtx != NULL) ? (vtx + k) : NULL;
                    }
                }
                break;
            }
            case G_TRI1:
                AddTriangle(w0);
                break;
            case G_TRI2:
            case G_QUAD:
                AddTriangle(w0);
                AddTriangle(w1);
                break;
            default:
                break;
        }
    }
}

static f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static s32 GetNormal(const Triangle* triangle, Vec3f* n) {
    f32 ax = triangle->pos[1][0] - triangle->pos[0][0];
    f32 ay = triangle->pos[1][1] - triangle->pos[0][1];
    f32 az = triangle->pos[1][2] - triangle->pos[0][2];
    f32 bx = triangle->pos[2][0] - triangle->pos[0][0];
    f32 by = triangle->pos[2][1] - triangle->pos[0][1];
    f32 bz = triangle->pos[2][2] - triangle->pos[0][2];
    f32 length;

    n->x = (ay * bz) - (az * by);
    n->y = (az * bx) - (ax * bz);
    n->z = (ax * by) - (ay * bx);
    length = sqrtf(Dot(n, n));
    if (length < 0.1f) {
        return false;
    }
    n->x /= length;
    n->y /= length;
    n->z /= length;
    return true;
}

static void MakeBoxes(void) {
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < sCount; i++) {
        Box* box = &sBoxes[i / BOX_TRIANGLES];
        Vec3f corner;

        corner.x = sTriangles[i].pos[0][0];
        corner.y = sTriangles[i].pos[0][1];
        corner.z = sTriangles[i].pos[0][2];
        if (!GetNormal(&sTriangles[i], &sNormals[i])) {
            sNormals[i].x = sNormals[i].y = sNormals[i].z = 0.0f;
        }
        sDists[i] = Dot(&corner, &sNormals[i]);
        if ((i % BOX_TRIANGLES) == 0) {
            for (k = 0; k < 3; k++) {
                box->min[k] = 32767;
                box->max[k] = -32768;
            }
        }
        for (n = 0; n < 3; n++) {
            for (k = 0; k < 3; k++) {
                box->min[k] = MIN(box->min[k], sTriangles[i].pos[n][k]);
                box->max[k] = MAX(box->max[k], sTriangles[i].pos[n][k]);
            }
        }
    }
}

// Reads what is drawn, once for every room.
static s32 IsReady(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    RoomShape* shape = room->roomShape;
    s32 i;

    if ((room->segment == NULL) || (shape == NULL)) {
        return false;
    }
    if ((sRoom == room->segment) && (sScene == play->sceneId) && (sRoomNum == room->num)) {
        return sIsUsable;
    }
    sRoom = room->segment;
    sScene = play->sceneId;
    sRoomNum = room->num;
    sCount = sPostCount = 0;
    sHasMtx = false;
    sIsUsable = true;
    bzero(sLoaded, sizeof(sLoaded));
    sSegment[2] = play->sceneSegment;
    sSegment[3] = room->segment;

    if (shape->base.type == ROOM_SHAPE_TYPE_NORMAL) {
        RoomShapeDListsEntry* entry = Lib_SegmentedToVirtual(shape->normal.entries);

        for (i = 0; i < shape->normal.numEntries; i++, entry++) {
            sIsClear = false;
            ReadDL(ToPtr((u32)entry->opa), 0);
            sIsClear = true;
            ReadDL(ToPtr((u32)entry->xlu), 0);
        }
    } else if (shape->base.type == ROOM_SHAPE_TYPE_CULLABLE) {
        RoomShapeCullableEntry* entry = Lib_SegmentedToVirtual(shape->cullable.entries);

        for (i = 0; i < shape->cullable.numEntries; i++, entry++) {
            sIsClear = false;
            ReadDL(ToPtr((u32)entry->opa), 0);
            sIsClear = true;
            ReadDL(ToPtr((u32)entry->xlu), 0);
        }
    } else {
        sIsUsable = false;
    }
    {
        // What is left of everything with a hole in it
        s32 patch = -1;
        s32 index = -1;

        while ((sCount < MAX_TRIANGLES) &&
               Carve_GetTriangle(&patch, &index, sTriangles[sCount].pos, &sTriangles[sCount].isClear)) {
            sCount++;
        }
    }
    if (sCount < 20) {
        sIsUsable = false;
    }
    MakeBoxes();
    return sIsUsable;
}

static void AddAlong(Vec3f* pos, const Vec3f* dir, f32 dist) {
    pos->x += dir->x * dist;
    pos->y += dir->y * dist;
    pos->z += dir->z * dist;
}

// Whether a point in its plane is part of it, or no further away than the margin
static s32 IsWithin(const Triangle* triangle, const Vec3f* n, const Vec3f* pos, f32 margin) {
    s32 i;

    for (i = 0; i < 3; i++) {
        const s16* from = triangle->pos[i];
        const s16* to = triangle->pos[(i + 1) % 3];
        f32 ex = to[0] - from[0];
        f32 ey = to[1] - from[1];
        f32 ez = to[2] - from[2];
        f32 px = pos->x - from[0];
        f32 py = pos->y - from[1];
        f32 pz = pos->z - from[2];
        f32 side = (((ey * pz) - (ez * py)) * n->x) + (((ez * px) - (ex * pz)) * n->y) + (((ex * py) - (ey * px)) * n->z);

        if ((side < 0.0f) && (SQ(side) > (SQ(margin) * (SQ(ex) + SQ(ey) + SQ(ez))))) {
            return false;
        }
    }
    return true;
}

static s32 Touches(const Box* box, const Vec3f* min, const Vec3f* max) {
    return (box->min[0] <= max->x) && (box->max[0] >= min->x) && (box->min[1] <= max->y) && (box->max[1] >= min->y) &&
           (box->min[2] <= max->z) && (box->max[2] >= min->z);
}

// Whether a line goes through a box between two distances. inverse is 1 divided by its direction.
static s32 Crosses(const Box* box, const Vec3f* from, const Vec3f* inverse, f32 start, f32 end) {
    const f32* origin = &from->x;
    const f32* factor = &inverse->x;
    s32 k;

    for (k = 0; k < 3; k++) {
        f32 in = (box->min[k] - 2.0f - origin[k]) * factor[k];
        f32 out = (box->max[k] + 2.0f - origin[k]) * factor[k];

        start = MAX(start, MIN(in, out));
        end = MIN(end, MAX(in, out));
        if (start > end) {
            return false;
        }
    }
    return true;
}

static f32 Invert(f32 value) {
    return (fabsf(value) < 0.000001f) ? 1000000.0f : (1.0f / value);
}

// Looks for something that is drawn between two distances on a line, the closest to where it should be.
// With a slope it has to lie more or less in the same direction. Without one, light and glass don't count.
static s32 FindDrawn(const Vec3f* from, const Vec3f* dir, f32 start, f32 end, f32 expected, const Vec3f* slope, f32* dist,
                     Vec3f* normal) {
    Vec3f inverse;
    f32 best = 1e9f;
    s32 i;

    inverse.x = Invert(dir->x);
    inverse.y = Invert(dir->y);
    inverse.z = Invert(dir->z);

    for (i = 0; i < sCount; i++) {
        const Triangle* triangle = &sTriangles[i];
        Vec3f n;
        Vec3f pos;
        f32 toward;
        f32 t;

        if (((i % BOX_TRIANGLES) == 0) && !Crosses(&sBoxes[i / BOX_TRIANGLES], from, &inverse, start, end)) {
            i += BOX_TRIANGLES - 1;
            continue;
        }
        if ((slope == NULL) && triangle->isClear) {
            continue;
        }
        n = sNormals[i];
        toward = Dot(&n, dir);
        if (fabsf(toward) < 0.01f) {
            continue;
        }
        if ((slope != NULL) && (fabsf(Dot(&n, slope)) < 0.45f)) {
            continue;
        }
        t = (sDists[i] - Dot(from, &n)) / toward;
        if ((t < start) || (t > end) || (fabsf(t - expected) >= best)) {
            continue;
        }
        pos.x = from->x + (dir->x * t);
        pos.y = from->y + (dir->y * t);
        pos.z = from->z + (dir->z * t);
        if (!IsWithin(triangle, &n, &pos, 1.5f)) {
            continue;
        }
        best = fabsf(t - expected);
        *dist = t;
        *normal = n;
        if (toward > 0.0f) {
            normal->x = -n.x;
            normal->y = -n.y;
            normal->z = -n.z;
        }
    }
    return best < 1e9f;
}

static s32 IsAtPost(const Vec3f* pos) {
    s32 i;

    for (i = 0; i < sPostCount; i++) {
        const Post* post = &sPosts[i];

        if ((pos->y > (post->bottom - 10.0f)) && (pos->y < (post->top + 10.0f)) &&
            ((SQ(pos->x - post->pos.x) + SQ(pos->z - post->pos.z)) < SQ(post->radius + 14.0f))) {
            return true;
        }
    }
    return false;
}

static s32 FindWall(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit, CollisionPoly** poly, s32* bgId, s32 isShot) {
    s32 isHit = isShot ? BgCheck_ProjectileLineTest(&play->colCtx, from, to, hit, poly, true, true, true, true, bgId)
                       : BgCheck_EntityLineTest1(&play->colCtx, from, to, hit, poly, true, true, true, true, bgId);

    if (isHit) {
        *bgId = Carve_GetBgId(*bgId);
    }
    return isHit;
}

// Like the game's own line tests, but walls that aren't drawn don't count. *isDrawn tells whether a stain can stay there.
// What is behind such a wall often isn't solid, because nobody was ever supposed to get there. So from there on, whatever
// is drawn counts. A shot always goes through. A thing doesn't if there is nothing behind it, or it would leave the area.
s32 Surface_LineTest(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit, CollisionPoly** poly, s32* bgId, s32 isShot,
                     s32* isDrawn) {
    CollisionPoly* unseen;
    Vec3f dir;
    Vec3f start;
    Vec3f slope;
    Vec3f normal;
    f32 length;
    f32 dist;
    f32 seen;
    f32 reach;
    s32 isFound;
    s32 i;

    *isDrawn = true;
    if (!FindWall(play, from, to, hit, poly, bgId, isShot)) {
        return false;
    }
    dir.x = to->x - from->x;
    dir.y = to->y - from->y;
    dir.z = to->z - from->z;
    length = sqrtf(Dot(&dir, &dir));
    if ((length < 0.001f) || (*bgId != BGCHECK_SCENE) || !IsReady(play)) {
        return true;
    }
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    dist = Math_Vec3f_DistXYZ(from, hit);
    CollisionPoly_GetNormalF(*poly, &slope.x, &slope.y, &slope.z);
    // What is drawn can be a little in front of it or behind it. That is further along the line at a flat angle.
    reach = 24.0f / MAX(fabsf(Dot(&slope, &dir)), 0.25f);
    unseen = *poly;
    isFound = FindDrawn(from, &dir, MAX(dist - reach, 0.0f), dist + reach, dist, &slope, &seen, &normal);
    if (!isFound) {
        if (IsAtPost(hit)) {
            *isDrawn = false; // It turns along with the camera, and a stain wouldn't.
            return true;
        }
        isFound = FindDrawn(from, &dir, 1.0f, dist + 2000.0f, 0.0f, NULL, &seen, &normal);
        if (!isShot && ((fabsf(slope.y) > 0.5f) || !isFound)) {
            *isDrawn = false;
            return true;
        }
        isFound = isFound && (seen <= length);
        // Something that isn't a part of the area could be behind it as well.
        start = *hit;
        for (i = 0; i < 6; i++) {
            AddAlong(&start, &dir, 0.5f);
            if ((Math_Vec3f_DistXYZ(from, &start) >= length) || !FindWall(play, &start, to, hit, poly, bgId, isShot)) {
                break;
            }
            if (*bgId != BGCHECK_SCENE) {
                if (isFound && (seen < Math_Vec3f_DistXYZ(from, hit))) {
                    break;
                }
                return true;
            }
            start = *hit;
        }
        if (!isFound) {
            return false;
        }
    }
    sFound = *unseen;
    sFound.normal.x = COLPOLY_SNORMAL(normal.x);
    sFound.normal.y = COLPOLY_SNORMAL(normal.y);
    sFound.normal.z = COLPOLY_SNORMAL(normal.z);
    *poly = &sFound;
    *bgId = BGCHECK_SCENE;
    *hit = *from;
    AddAlong(hit, &dir, seen);
    return true;
}

// For what flies: only what can be seen is in the way, from the back as well. Many areas are closed off by walls that go
// a lot higher than what is drawn.
s32 Surface_IsInAir(PlayState* play, Vec3f* from, Vec3f* to, f32* dist, Vec3f* normal) {
    CollisionPoly* poly;
    Vec3f dir;
    Vec3f hit;
    f32 length;
    s32 bgId;
    s32 isHit;
    s32 isReady = IsReady(play);

    dir.x = to->x - from->x;
    dir.y = to->y - from->y;
    dir.z = to->z - from->z;
    length = sqrtf(Dot(&dir, &dir));
    if (length < 0.001f) {
        return false;
    }
    // Things that aren't a part of the area, like the festival tower
    isHit = BgCheck_EntityLineTest1(&play->colCtx, from, to, &hit, &poly, true, true, true, false, &bgId) &&
            (!isReady || (Carve_GetBgId(bgId) != BGCHECK_SCENE));
    if (isHit) {
        *dist = Math_Vec3f_DistXYZ(from, &hit);
        CollisionPoly_GetNormalF(poly, &normal->x, &normal->y, &normal->z);
        if (Dot(normal, &dir) > 0.0f) {
            normal->x = -normal->x;
            normal->y = -normal->y;
            normal->z = -normal->z;
        }
        length = *dist;
    }
    if (isReady) {
        f32 seen;
        Vec3f slope;
        f32 total = sqrtf(Dot(&dir, &dir));

        dir.x /= total;
        dir.y /= total;
        dir.z /= total;
        if (FindDrawn(from, &dir, 0.0f, length, 0.0f, NULL, &seen, &slope)) {
            *dist = seen;
            *normal = slope;
            isHit = true;
        }
    }
    return isHit;
}

// Whether any part of the area that can be seen is between two points
s32 Surface_IsSeenBetween(PlayState* play, const Vec3f* from, const Vec3f* to) {
    Vec3f dir;
    Vec3f normal;
    f32 length;
    f32 dist;

    dir.x = to->x - from->x;
    dir.y = to->y - from->y;
    dir.z = to->z - from->z;
    length = sqrtf(Dot(&dir, &dir));
    if ((length < 1.0f) || !IsReady(play)) {
        return false;
    }
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    return FindDrawn(from, &dir, 0.0f, length, 0.0f, NULL, &dist, &normal);
}

static s16 sBelow[MAX_NEAR]; // What a stain could be on
static s32 sBelowCount;

static void FindBelow(const Vec3f* min, const Vec3f* max, const Vec3f* normal) {
    s32 i;

    sBelowCount = 0;
    for (i = 0; (i < sCount) && (sBelowCount < MAX_NEAR); i++) {
        if (((i % BOX_TRIANGLES) == 0) && !Touches(&sBoxes[i / BOX_TRIANGLES], min, max)) {
            i += BOX_TRIANGLES - 1;
            continue;
        }
        if (!sTriangles[i].isClear && (fabsf(Dot(&sNormals[i], normal)) > 0.8f)) {
            const Triangle* triangle = &sTriangles[i];
            s32 k;

            for (k = 0; k < 3; k++) {
                if ((MIN(MIN(triangle->pos[0][k], triangle->pos[1][k]), triangle->pos[2][k]) > (&max->x)[k]) ||
                    (MAX(MAX(triangle->pos[0][k], triangle->pos[1][k]), triangle->pos[2][k]) < (&min->x)[k])) {
                    break;
                }
            }
            if (k == 3) {
                sBelow[sBelowCount++] = i;
            }
        }
    }
}

// Something can stick out through a stain a bit, but there can hardly be any air below it.
static s32 IsOnSomething(const Vec3f* at, const Vec3f* normal, f32 gap) {
    s32 i;

    for (i = 0; i < sBelowCount; i++) {
        const Triangle* triangle = &sTriangles[sBelow[i]];
        const Vec3f* n = &sNormals[sBelow[i]];
        Vec3f offset;
        f32 above;

        offset.x = at->x - triangle->pos[0][0];
        offset.y = at->y - triangle->pos[0][1];
        offset.z = at->z - triangle->pos[0][2];
        above = Dot(&offset, n);
        if (Dot(n, normal) < 0.0f) {
            above = -above;
        }
        if ((above < gap) && (above > (-2.0f * gap) - 1.0f) && IsWithin(triangle, n, at, 0.7f)) {
            return true;
        }
    }
    return false;
}

// What is left of a stain when a part of what it was on is gone: the largest part of it that has something below it.
// left is where it starts and ends in both directions, from 0 to 1. Returns how much of it that is.
#define CROP_STEPS 8
f32 Surface_CropStain(PlayState* play, const Vec3f corners[4], f32 left[2][2]) {
    u8 isGood[CROP_STEPS + 1][CROP_STEPS + 1];
    s32 best = 0;
    s32 isAll = true;
    Vec3f min = corners[0];
    Vec3f max = corners[0];
    Vec3f a;
    Vec3f b;
    Vec3f normal;
    f32 length;
    s32 i;
    s32 k;
    s32 u0;
    s32 u1;
    s32 v0;
    s32 v1;

    left[0][0] = left[1][0] = 0.0f;
    left[0][1] = left[1][1] = 1.0f;
    if (!IsReady(play)) {
        return 1.0f;
    }
    for (i = 1; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            (&min.x)[k] = MIN((&min.x)[k], (&corners[i].x)[k]);
            (&max.x)[k] = MAX((&max.x)[k], (&corners[i].x)[k]);
        }
    }
    for (k = 0; k < 3; k++) {
        (&min.x)[k] -= 4.0f;
        (&max.x)[k] += 4.0f;
        (&a.x)[k] = (&corners[1].x)[k] - (&corners[0].x)[k];
        (&b.x)[k] = (&corners[3].x)[k] - (&corners[0].x)[k];
    }
    normal.x = (a.y * b.z) - (a.z * b.y);
    normal.y = (a.z * b.x) - (a.x * b.z);
    normal.z = (a.x * b.y) - (a.y * b.x);
    length = sqrtf(Dot(&normal, &normal));
    if (length < 0.01f) {
        return 1.0f; // Gone already
    }
    normal.x /= length;
    normal.y /= length;
    normal.z /= length;
    if (normal.y < -0.5f) {
        normal.x = -normal.x;
        normal.y = -normal.y;
        normal.z = -normal.z;
    }
    FindBelow(&min, &max, &normal);
    for (i = 0; i <= CROP_STEPS; i++) {
        for (k = 0; k <= CROP_STEPS; k++) {
            f32 u = (f32)i / CROP_STEPS;
            f32 v = (f32)k / CROP_STEPS;
            Vec3f at;

            // There is nothing in the corners of the pictures.
            if ((SQ(u - 0.5f) + SQ(v - 0.5f)) > SQ(0.5f)) {
                isGood[i][k] = 2;
                continue;
            }
            at.x = corners[0].x + (a.x * u) + (b.x * v);
            at.y = corners[0].y + (a.y * u) + (b.y * v);
            at.z = corners[0].z + (a.z * u) + (b.z * v);
            isGood[i][k] = IsOnSomething(&at, &normal, 2.2f);
            isAll &= isGood[i][k] != 0;
        }
    }
    if (isAll) {
        return 1.0f;
    }
    for (u0 = 0; u0 < CROP_STEPS; u0++) {
        for (v0 = 0; v0 < CROP_STEPS; v0++) {
            s32 end = CROP_STEPS;

            for (u1 = u0; u1 <= CROP_STEPS; u1++) {
                for (v1 = v0; (v1 <= end) && isGood[u1][v1]; v1++) {}
                end = v1 - 1;
                if (((u1 - u0) * (end - v0)) > best) {
                    best = (u1 - u0) * (end - v0);
                    left[0][0] = (f32)u0 / CROP_STEPS;
                    left[0][1] = (f32)u1 / CROP_STEPS;
                    left[1][0] = (f32)v0 / CROP_STEPS;
                    left[1][1] = (f32)end / CROP_STEPS;
                }
            }
        }
    }
    return (f32)best / SQ(CROP_STEPS);
}

// Makes a stain small enough not to hang over an edge. It's stretched along "down" and starts at pos. Returns false if
// there isn't any room for it.
s32 Surface_FitStain(PlayState* play, Vec3f* pos, Vec3f* normal, Vec3f* down, f32* size, f32* stretch) {
    static const f32 sSizes[] = { 1.0f, 1.0f, 0.8f, 0.62f, 0.48f, 0.36f, 0.26f, 0.18f };
    f32 room = *size * ((*stretch * 2.4f) + 0.4f);
    Vec3f min;
    Vec3f max;
    Vec3f side;
    s32 step;
    s32 k;

    if (!IsReady(play)) {
        return true;
    }
    min.x = pos->x - room;
    min.y = pos->y - room;
    min.z = pos->z - room;
    max.x = pos->x + room;
    max.y = pos->y + room;
    max.z = pos->z + room;
    FindBelow(&min, &max, normal);
    side.x = (normal->y * down->z) - (normal->z * down->y);
    side.y = (normal->z * down->x) - (normal->x * down->z);
    side.z = (normal->x * down->y) - (normal->y * down->x);

    for (step = 0; step < ARRAY_COUNT(sSizes); step++) {
        f32 tried = *size * sSizes[step];
        f32 length = (step == 0) ? *stretch : MIN(*stretch, 1.0f);
        f32 gap = 1.4f + (tried * 0.03f);
        s32 points = (tried < 4.0f) ? 8 : 25; // Around the edge, halfway and in the middle

        for (k = 0; k < points; k++) {
            f32 reach = (points == 8) ? 1.3f : (k < 16) ? 1.55f : (k < 24) ? 0.8f : 0.0f;
            s32 angle = ((points == 8) || (k >= 16)) ? (k * 0x2000) : (k * 0x1000);
            f32 x = Math_SinS(angle) * tried * reach;
            f32 y = (Math_CosS(angle) * tried * length * reach) + (tried * (length - 1.0f));
            Vec3f at;

            at.x = pos->x + (side.x * x) + (down->x * y);
            at.y = pos->y + (side.y * x) + (down->y * y);
            at.z = pos->z + (side.z * x) + (down->z * y);
            if (!IsOnSomething(&at, normal, gap)) {
                break;
            }
        }
        if (k == points) {
            *size = tried;
            *stretch = length;
            return true;
        }
    }
    return false;
}
