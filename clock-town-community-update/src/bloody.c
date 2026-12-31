#include "base.h"
#include "link.h"
#include "recompconfig.h"
#include "recomputils.h"
#include "rt64_extended_gbi.h"

// Blood on Link himself, in any form, and on the other players.
//
// A stain is made of the triangles of his own model around the spot that was hit, drawn once more on top with a picture of
// blood. The corners keep the joints they belong to, so a stain bends and stretches along with the skin.
//
// Others only hear where the middle of a stain is and how it's turned, and make the same one out of the model they see.

#define MAX_SPLASHES 28
#define MAX_FACES 2 // Around the mouth, and all over his face
#define FACE_PARTS 6 // A face has too many corners for a single one.
#define MAX_STAINS (MAX_SPLASHES + (MAX_FACES * FACE_PARTS))
#define MAX_SPOTS (MAX_SPLASHES + MAX_FACES) // Fits in the bits of a word
#define MAX_CORNERS 32 // The most that the renderer can hold at once
#define MAX_TRIANGLES 40
#define MAX_REQUESTS 12
#define TEXTURE_SIZE 32
#define TEXTURE_COUNT 3
#define FACE_SIZE 64
#define FACE_TEXTURE TEXTURE_COUNT // From here on they are those of the face.
#define SPOT_WORDS 5
#define SPOTS_AT_ONCE (LINK_EVENT / SPOT_WORDS)
#define LIMB_COUNT PLAYER_LIMB_MAX
#define STAIN_ID 0x00B10D00U

typedef struct {
    Vtx corners[MAX_CORNERS];
    u8 joints[MAX_CORNERS];
    u8 triangles[MAX_TRIANGLES][3];
    u8 cornerCount;
    u8 triangleCount;
    u8 texture;
    u8 limb; // Not drawn while this is hidden, or has another shape
    Gfx* shape;
    u32 lastFrame;
} Stain;

// Where a stain is, which is enough to make it again
typedef struct {
    s16 center[3]; // Seen from the joint of the limb
    s16 radius;    // In hundredths
    s8 normal[3];
    s8 down[3];
    u8 limb;
    u8 texture;
    u8 isUsed;
} Spot;

typedef struct {
    Stain stains[MAX_STAINS];
    Spot spots[MAX_SPOTS];
    u32 missing; // Spots without a stain so far. Only for the others.
    s16 form;
} Blood;

typedef struct {
    Vec3f from;
    f32 size;
    s8 face; // Which one, or -1
} Request;

typedef struct {
    Vec3f pos;
    Vtx* vtx;
    s8 joint;
} Corner;

typedef enum { PASS_CHOOSE, PASS_COLLECT } Pass;

static Blood sOwn;
static Blood* sTheirs[LINK_PEERS];
static Blood* sBlood = &sOwn; // Of whoever is being drawn
static u32 sUntold[LINK_PEERS]; // The spots that each of them doesn't know about yet
static s32 sNext; // Where the next stain goes, which is over the oldest one when there is no space left
static Request sRequests[MAX_REQUESTS];
static s32 sRequestCount;
static s32 sFile = -1;
static s32 sDay;
static u8 sTextures[TEXTURE_COUNT][TEXTURE_SIZE * TEXTURE_SIZE] __attribute__((aligned(8)));
static s32 sHasTextures;
static u8* sFaces[PLAYER_FORM_MAX][MAX_FACES]; // Made when they are needed
static u32 sSeed; // Every game makes the same pictures.

// As they were drawn this frame
static Gfx* sShapes[LIMB_COUNT + 1];
static s8 sLimbJoint[LIMB_COUNT + 1];
static MtxF sJointMtx[LIMB_COUNT + 1];
static s32 sJointCount;
static MtxF sHeadMtx;

// The search
static Pass sPass;
static Corner sLoaded[64];
static s32 sJoint;
static s32 sLimb;
static f32 sTotalWeight;
static Vec3f sFrom;
static Vec3f sCenter;
static Vec3f sNormal;
static Vec3f sAcross;
static Vec3f sDown;
static s32 sChosenLimb;
static f32 sRadius;
static Stain* sStain;
static s32 sPartsLeft;
static s32 sPictureSize;

// The mouth, seen from the joint of the head: x is forward and y is down
static const Vec3f sMouths[PLAYER_FORM_MAX] = {
    { 695.0f, -160.0f, 0.0f }, // Fierce Deity
    { 1007.0f, -557.0f, 0.0f }, // Goron
    { 720.0f, -216.0f, 0.0f }, // Zora
    { 1252.0f, -480.0f, 0.0f }, // Deku
    { 688.0f, -54.0f, 0.0f }, // Human
};
static const f32 sFormScale[PLAYER_FORM_MAX] = { 1.15f, 1.7f, 1.1f, 0.75f, 0.85f };
// Half the width of the picture of the face, and how far its middle is above the mouth
static const f32 sFaceSize[PLAYER_FORM_MAX][2] = {
    { 4.6f, 1.5f }, { 11.5f, 2.6f }, { 5.0f, 1.6f }, { 8.6f, 2.4f }, { 4.7f, 1.5f },
};

// No splash may cover these, or his face can't be read anymore.
typedef struct {
    Vec3f pos; // Seen from the joint of the head
    f32 radius;
} Feature;

#define MAX_FEATURES 5
static const Feature sFeatures[PLAYER_FORM_MAX][MAX_FEATURES] = {
    { { { 647.0f, -450.0f, 150.0f }, 1.1f }, { { 647.0f, -450.0f, -150.0f }, 1.1f }, { { 695.0f, -160.0f, 0.0f }, 1.1f } },
    { { { 655.0f, -1087.0f, 440.0f }, 2.1f },
      { { 655.0f, -1087.0f, -440.0f }, 2.1f },
      { { 1007.0f, -557.0f, 0.0f }, 1.7f },
      { { 871.0f, -557.0f, 400.0f }, 2.4f },
      { { 871.0f, -557.0f, -400.0f }, 2.4f } },
    { { { 734.0f, -546.0f, 180.0f }, 1.25f }, { { 734.0f, -546.0f, -180.0f }, 1.25f }, { { 720.0f, -216.0f, 0.0f }, 1.4f } },
    { { { 860.0f, -980.0f, 480.0f }, 2.2f }, { { 860.0f, -980.0f, -480.0f }, 2.2f }, { { 1252.0f, -480.0f, 0.0f }, 3.1f } },
    { { { 661.0f, -344.0f, 180.0f }, 1.35f }, { { 661.0f, -344.0f, -180.0f }, 1.35f }, { { 688.0f, -54.0f, 0.0f }, 1.1f } },
};

#ifndef BLOODY_TEST
#define READ_WORD(ptr) (*(u32*)(ptr))
#define READ_SHORT(ptr) (*(s16*)(ptr))
#define NEXT_COMMAND 2
#endif

static f32 Dot3(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static void Minus(const Vec3f* a, const Vec3f* b, Vec3f* result) {
    result->x = a->x - b->x;
    result->y = a->y - b->y;
    result->z = a->z - b->z;
}

static void CrossOf(const Vec3f* a, const Vec3f* b, Vec3f* result) {
    result->x = (a->y * b->z) - (a->z * b->y);
    result->y = (a->z * b->x) - (a->x * b->z);
    result->z = (a->x * b->y) - (a->y * b->x);
}

static f32 MakeUnit(Vec3f* v) {
    f32 length = sqrtf(Dot3(v, v));

    if (length > 0.00001f) {
        v->x /= length;
        v->y /= length;
        v->z /= length;
    }
    return length;
}

static void Transform(const MtxF* mtx, f32 x, f32 y, f32 z, Vec3f* pos) {
    pos->x = (mtx->xx * x) + (mtx->xy * y) + (mtx->xz * z) + mtx->xw;
    pos->y = (mtx->yx * x) + (mtx->yy * y) + (mtx->yz * z) + mtx->yw;
    pos->z = (mtx->zx * x) + (mtx->zy * y) + (mtx->zz * z) + mtx->zw;
}

static f32 Random(void) {
    sSeed = (sSeed * 1664525) + 1013904223;
    return (sSeed >> 8) / 16777216.0f;
}

static void AddBlob(u8* texture, s32 size, f32 x, f32 y, f32 radius, f32 strength) {
    s32 top = MAX((s32)(y - radius) - 2, 1);
    s32 bottom = MIN((s32)(y + radius) + 2, size - 2);
    s32 left = MAX((s32)(x - radius) - 2, 1);
    s32 right = MIN((s32)(x + radius) + 2, size - 2);
    s32 i;
    s32 k;

    for (i = top; i <= bottom; i++) {
        for (k = left; k <= right; k++) {
            f32 dist = sqrtf(SQ(k + 0.5f - x) + SQ(i + 0.5f - y));
            s32 value = (s32)(((radius - dist) * 0.8f + 0.5f) * 255.0f);
            u8* pixel = &texture[(i * size) + k];

            value = CLAMP(value, 0, 255) * strength;
            *pixel = MAX(*pixel, value);
        }
    }
}

#define HILLS 18

// Smooth hills between 0 and 1
static f32 Hills(const f32* heights, f32 x, f32 y) {
    s32 left = (s32)x;
    s32 top = (s32)y;
    f32 u = x - left;
    f32 v = y - top;
    const f32* at = &heights[(top * HILLS) + left];

    u = u * u * (3.0f - (2.0f * u));
    v = v * v * (3.0f - (2.0f * v));
    return (((at[0] * (1.0f - u)) + (at[1] * u)) * (1.0f - v)) + (((at[HILLS] * (1.0f - u)) + (at[HILLS + 1] * u)) * v);
}

// The first one is what a mouthful leaves: everything from under the eyes down to the chin, from cheek to cheek and over the
// lips. The second one is what sprays up from it: the nose, the cheeks, the forehead and around the eyes.
static void MakeFace(u8* texture, s32 form, s32 face) {
    f32 scale = (FACE_SIZE / 2) / sFaceSize[form][0];
    f32 mouthY = (FACE_SIZE / 2) + (sFaceSize[form][1] * scale);
    f32 eyeX = fabsf(sFeatures[form][0].pos.z) * 0.01f * scale;
    f32 eyeY = mouthY + ((sFeatures[form][0].pos.y - sMouths[form].y) * 0.01f * scale);
    f32 eyeRadius = sFeatures[form][0].radius * scale;
    static f32 heights[HILLS * HILLS];
    s32 i;
    s32 k;

    sSeed = 77 + (form * 10) + face;
    bzero(texture, FACE_SIZE * FACE_SIZE);
    for (i = 0; i < ARRAY_COUNT(heights); i++) {
        heights[i] = Random();
    }
    if (face == 0) {
        f32 middle = mouthY + 2.0f;
        f32 up = (mouthY - eyeY) * 1.35f;

        for (i = 1; i < FACE_SIZE - 1; i++) {
            for (k = 1; k < FACE_SIZE - 1; k++) {
                f32 x = (k + 0.5f - (FACE_SIZE / 2)) / 25.0f;
                f32 y = (i + 0.5f - middle) / ((i < middle) ? up : 24.0f);
                f32 edge = 0.2f + (Hills(heights, k / 10.0f, i / 14.0f) * 0.85f) + (Hills(heights, k / 3.9f, i / 5.0f) * 0.4f);
                f32 inside = (edge - sqrtf(SQ(x) + SQ(y))) * 3.5f;

                texture[(i * FACE_SIZE) + k] = CLAMP(inside, 0.0f, 1.0f) * 255.0f;
            }
        }
        // Fingers of it reach up over the cheeks and the nose, and run down past the chin.
        for (k = 0; k < 15; k++) {
            f32 x = 9.0f + (k * 3.3f) + (Random() * 2.0f);
            s32 isUp = (k & 1) != 0;
            f32 y = isUp ? (middle - (up * 0.5f)) : (middle + 12.0f);
            f32 end = isUp ? (y - (up * (0.1f + (Random() * 0.9f)))) : (y + 5.0f + (Random() * 12.0f));
            f32 width = 1.0f + Random();

            for (; isUp ? (y > end) : (y < end); y += isUp ? -1.0f : 1.0f) {
                AddBlob(texture, FACE_SIZE, x, y, width, 1.0f);
            }
            AddBlob(texture, FACE_SIZE, x, end, width + 0.5f, 1.0f);
        }
    } else {
        for (k = 0; k < 34; k++) {
            f32 x = (FACE_SIZE / 2) + ((Random() - 0.5f) * 48.0f);
            f32 y = 6.0f + (Random() * (mouthY - 6.0f));
            f32 low = y / mouthY; // More and bigger near the mouth

            AddBlob(texture, FACE_SIZE, x, y, 1.3f + (Random() * Random() * 5.0f) + (low * low * 2.5f * Random()), 1.0f);
        }
        for (k = 0; k < 40; k++) {
            AddBlob(texture, FACE_SIZE, 3.0f + (Random() * 58.0f), 3.0f + (Random() * 50.0f), 0.6f + (Random() * 0.8f), 1.0f);
        }
        // Runs down from the hair
        for (k = 0; k < 7; k++) {
            f32 x = 10.0f + (k * 7.0f) + (Random() * 4.0f);
            f32 y = 5.0f + (Random() * 8.0f);
            f32 end = y + 8.0f + (Random() * 22.0f);
            f32 width = 0.9f + (Random() * 0.9f);

            AddBlob(texture, FACE_SIZE, x, y, width + 1.8f, 1.0f);
            for (; y < end; y += 1.0f) {
                AddBlob(texture, FACE_SIZE, x, y, width, 1.0f);
            }
            AddBlob(texture, FACE_SIZE, x, end, width + 0.6f, 1.0f);
        }
        // Wiped across the forehead, the nose and the cheeks
        for (k = 0; k < 11; k++) {
            f32 x = 6.0f + (Random() * 38.0f);
            f32 y = 10.0f + (Random() * (mouthY - 10.0f));
            f32 slope = (Random() - 0.5f) * 0.7f;
            f32 width = 1.2f + (Random() * 1.3f);

            for (i = 0; i < 16; i++) {
                AddBlob(texture, FACE_SIZE, x + i, y + (slope * i), width * (1.0f - (i * 0.04f)), 1.0f);
            }
        }
    }
    // Thinner in some places, and never over the eyes themselves
    for (i = 0; i < FACE_SIZE; i++) {
        for (k = 0; k < FACE_SIZE; k++) {
            // The most of it is around the mouth.
            f32 far = sqrtf(SQ(k + 0.5f - (FACE_SIZE / 2)) + SQ(i + 0.5f - mouthY)) / 34.0f;
            f32 thick = 0.88f - (Hills(heights, (FACE_SIZE - 1 - k) / 3.9f, i / 3.9f) * (0.2f + (MIN(far, 1.0f) * 0.75f)));
            f32 x = (fabsf(k + 0.5f - (FACE_SIZE / 2)) - eyeX) / (eyeRadius * 0.85f);
            f32 y = (i + 0.5f - eyeY) / (eyeRadius * 0.48f);
            f32 left = (sqrtf(SQ(x) + SQ(y)) - 0.8f) * 3.0f;

            if (form == PLAYER_FORM_DEKU) {
                // That mouth is a hole.
                left = MIN(left, (far * 34.0f / scale) - 2.1f);
            }

            texture[(i * FACE_SIZE) + k] *= MIN(thick, 1.0f) * CLAMP(left, 0.0f, 1.0f);
        }
    }
}

static u8* GetFace(s32 form, s32 face) {
    if (sFaces[form][face] == NULL) {
        u8* texture = recomp_alloc((FACE_SIZE * FACE_SIZE) + 16);

        if (texture == NULL) {
            return NULL;
        }
        sFaces[form][face] = (u8*)ALIGN16((uintptr_t)texture);
        MakeFace(sFaces[form][face], form, face);
    }
    return sFaces[form][face];
}

static void MakeTextures(void) {
    s32 i;
    s32 k;

    bzero(sTextures, sizeof(sTextures));
    sSeed = 4711;
    for (i = 0; i < TEXTURE_COUNT; i++) {
        // A splash with drops around it, some of which left a trail
        for (k = 0; k < 7; k++) {
            s16 angle = (s16)(Random() * 65535.0f);
            f32 dist = Random() * 4.5f;

            AddBlob(sTextures[i], TEXTURE_SIZE, 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist),
                    2.5f + (Random() * 3.0f), 1.0f);
        }
        for (k = 0; k < 13; k++) {
            s16 angle = (s16)((k * 0x13B1) + (s32)(Random() * 5000.0f));
            f32 dist = 8.0f + (Random() * 5.0f);
            f32 size = 0.7f + (Random() * 1.1f);

            AddBlob(sTextures[i], TEXTURE_SIZE, 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist), size,
                    1.0f);
            if ((k % 3) == 0) {
                for (; dist > 6.0f; dist -= 1.0f) {
                    AddBlob(sTextures[i], TEXTURE_SIZE, 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist), 
                            size * 0.75f, 1.0f);
                }
            }
        }
    }
    sHasTextures = true;
}

static void Tell(s32 spot) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        sUntold[i] |= 1u << spot;
    }
}

static void Clean(void) {
    s32 i;

    for (i = 0; i < MAX_STAINS; i++) {
        sOwn.stains[i].triangleCount = 0;
    }
    for (i = 0; i < MAX_SPOTS; i++) {
        if (sOwn.spots[i].isUsed) {
            sOwn.spots[i].isUsed = false;
            Tell(i);
        }
    }
    sNext = 0;
    sRequestCount = 0;
}

static void AddRequest(Vec3f* from, f32 size, s32 face) {
    if (!Blood_IsEnabled() || (sRequestCount >= MAX_REQUESTS)) {
        return;
    }
    if (from != NULL) {
        sRequests[sRequestCount].from = *from;
    }
    sRequests[sRequestCount].size = size;
    sRequests[sRequestCount].face = face;
    sRequestCount++;
}

// Blood that comes from somewhere hits whatever side of him faces it.
void Bloody_Splash(Vec3f* from, s32 count, f32 size) {
    for (; count > 0; count--) {
        AddRequest(from, size * (0.75f + (Rand_ZeroOne() * 0.6f)), -1);
    }
}

// 1 only gets it around his mouth, and 2 all over his face.
void Bloody_Mouth(s32 count) {
    s32 i;

    for (i = 0; i < MIN(count, MAX_FACES); i++) {
        if (!sOwn.spots[MAX_SPLASHES + i].isUsed) {
            AddRequest(NULL, 1.0f, i);
        }
    }
}

// Leaving an area doesn't clean anything.
void Bloody_Reset(void) {
    sRequestCount = 0;
}

void Bloody_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    // Every form has clean clothes, and so has someone who starts over.
    if ((player->transformation != sOwn.form) || (gSaveContext.fileNum != sFile) || (gSaveContext.save.day < sDay) ||
        !Blood_IsEnabled()) {
        Clean();
    }
    sOwn.form = player->transformation;
    sFile = gSaveContext.fileNum;
    sDay = gSaveContext.save.day;
}

void Bloody_BeforePlayerDraw(PlayState* play, Player* player) {
    s32 i;

    for (i = 0; i <= LIMB_COUNT; i++) {
        sShapes[i] = NULL;
        sLimbJoint[i] = -1;
    }
    sJointCount = 0;
}

// The model finds the position of another limb by its number, which counts every limb that has a shape.
void Bloody_AfterLimb(s32 limbIndex, Gfx* drawn, Gfx* own) {
    if ((limbIndex <= 0) || (limbIndex > LIMB_COUNT) || (sJointCount > LIMB_COUNT) || ((drawn == NULL) && (own == NULL))) {
        return;
    }
    sShapes[limbIndex] = drawn;
    sLimbJoint[limbIndex] = sJointCount;
    Matrix_Get(&sJointMtx[sJointCount]);
    if (limbIndex == PLAYER_LIMB_HEAD) {
        sHeadMtx = sJointMtx[sJointCount];
    }
    sJointCount++;
}

static void* ToVirtual(void* ptr) {
    if (((uintptr_t)ptr >= 0x80000000U) || (gSegments[SEGMENT_NUMBER(ptr)] == 0)) {
        return ((uintptr_t)ptr >= 0x80000000U) ? ptr : NULL;
    }
    return Lib_SegmentedToVirtual(ptr);
}

// Where a corner is on the picture, from -1 to 1
static void GetPlace(const Vec3f* pos, f32* x, f32* y, f32* depth) {
    Vec3f offset;

    Minus(pos, &sCenter, &offset);
    *x = Dot3(&offset, &sAcross) / sRadius;
    *y = Dot3(&offset, &sDown) / sRadius;
    *depth = Dot3(&offset, &sNormal) / sRadius;
}

static s32 AddCorner(Corner* corner) {
    s32 i;
    s32 k;
    f32 x;
    f32 y;
    f32 depth;
    Vtx* dest;
    s16* src = (s16*)corner->vtx;

    GetPlace(&corner->pos, &x, &y, &depth);
    for (i = 0; i < sStain->cornerCount; i++) {
        dest = &sStain->corners[i];
        if ((sStain->joints[i] == corner->joint) && (dest->v.ob[0] == READ_SHORT(&src[0])) &&
            (dest->v.ob[1] == READ_SHORT(&src[1])) && (dest->v.ob[2] == READ_SHORT(&src[2])) &&
            (dest->v.cn[0] == ((u8*)src)[12]) && (dest->v.cn[1] == ((u8*)src)[13])) {
            return i;
        }
    }
    if (sStain->cornerCount >= MAX_CORNERS) {
        return -1;
    }
    dest = &sStain->corners[i];
    for (k = 0; k < 3; k++) {
        dest->v.ob[k] = READ_SHORT(&src[k]);
    }
    dest->v.flag = 0;
    x = (0.5f + (0.5f * x)) * sPictureSize * 32.0f;
    y = (0.5f + (0.5f * y)) * sPictureSize * 32.0f;
    dest->v.tc[0] = (s16)CLAMP(x, -16000.0f, 16000.0f);
    dest->v.tc[1] = (s16)CLAMP(y, -16000.0f, 16000.0f);
    for (k = 0; k < 4; k++) {
        dest->v.cn[k] = ((u8*)src)[12 + k];
    }
    sStain->joints[i] = corner->joint;
    sStain->cornerCount++;
    return i;
}

static void VisitTriangle(s32 a, s32 b, s32 c) {
    Corner* corners[3];
    Vec3f edges[2];
    Vec3f normal;
    Vec3f middle;
    f32 area;
    s32 i;

    if ((a >= 64) || (b >= 64) || (c >= 64)) {
        return;
    }
    corners[0] = &sLoaded[a];
    corners[1] = &sLoaded[b];
    corners[2] = &sLoaded[c];
    if ((corners[0]->joint < 0) || (corners[1]->joint < 0) || (corners[2]->joint < 0)) {
        return;
    }
    Minus(&corners[1]->pos, &corners[0]->pos, &edges[0]);
    Minus(&corners[2]->pos, &corners[0]->pos, &edges[1]);
    CrossOf(&edges[0], &edges[1], &normal);
    area = MakeUnit(&normal);
    if (area < 0.01f) {
        return;
    }
    middle.x = (corners[0]->pos.x + corners[1]->pos.x + corners[2]->pos.x) / 3.0f;
    middle.y = (corners[0]->pos.y + corners[1]->pos.y + corners[2]->pos.y) / 3.0f;
    middle.z = (corners[0]->pos.z + corners[1]->pos.z + corners[2]->pos.z) / 3.0f;

    if (sPass == PASS_CHOOSE) {
        Vec3f to;
        f32 weight;

        Minus(&sFrom, &middle, &to);
        MakeUnit(&to);
        weight = area * (Dot3(&normal, &to) - 0.15f);
        if (weight <= 0.0f) {
            return;
        }
        // Most of it should end up on his chest and clothes, and less in his face.
        if (sLimb == PLAYER_LIMB_TORSO) {
            weight *= 3.5f;
        } else if (sLimb == PLAYER_LIMB_WAIST) {
            weight *= 2.0f;
        } else if (sLimb == PLAYER_LIMB_HEAD) {
            weight *= 0.6f;
        }
        sTotalWeight += weight;
        // Every part has a chance that fits how much of it can be seen from there.
        if ((Rand_ZeroOne() * sTotalWeight) < weight) {
            f32 u = Rand_ZeroOne();
            f32 v = Rand_ZeroOne();

            if ((u + v) > 1.0f) {
                u = 1.0f - u;
                v = 1.0f - v;
            }
            sCenter.x = corners[0]->pos.x + (edges[0].x * u) + (edges[1].x * v);
            sCenter.y = corners[0]->pos.y + (edges[0].y * u) + (edges[1].y * v);
            sCenter.z = corners[0]->pos.z + (edges[0].z * u) + (edges[1].z * v);
            sNormal = normal;
            sChosenLimb = sLimb;
        }
    } else {
        f32 low[2] = { 100.0f, 100.0f };
        f32 high[2] = { -100.0f, -100.0f };
        f32 nearest = 100.0f;
        s32 added[3];

        // On a face, also below the nose and the chin
        if (((sStain->triangleCount >= MAX_TRIANGLES) && (sPartsLeft <= 0)) || (Dot3(&normal, &sNormal) < ((sPictureSize == FACE_SIZE) ? -0.5f : 0.05f))) {
            return;
        }
        for (i = 0; i < 3; i++) {
            f32 x;
            f32 y;
            f32 depth;

            GetPlace(&corners[i]->pos, &x, &y, &depth);
            low[0] = MIN(low[0], x);
            low[1] = MIN(low[1], y);
            high[0] = MAX(high[0], x);
            high[1] = MAX(high[1], y);
            nearest = MIN(nearest, fabsf(depth));
        }
        if ((low[0] > 0.95f) || (low[1] > 0.95f) || (high[0] < -0.95f) || (high[1] < -0.95f) || (nearest > 1.2f)) {
            return;
        }
        for (i = 0; i < 3; i++) {
            added[i] = AddCorner(corners[i]);
            if (added[i] < 0) {
                if (sPartsLeft <= 0) {
                    return;
                }
                // The next part starts with this triangle.
                sPartsLeft--;
                sStain[1].limb = sStain->limb;
                sStain[1].shape = sStain->shape;
                sStain[1].texture = sStain->texture;
                sStain++;
                i = -1;
            }
        }
        for (i = 0; i < 3; i++) {
            sStain->triangles[sStain->triangleCount][i] = added[i];
        }
        sStain->triangleCount++;
    }
}

static void VisitShape(u32* gfx, s32 depth) {
    s32 count;

    if ((gfx == NULL) || (depth > 6)) {
        return;
    }
    for (count = 0; count < 2000; count++, gfx += NEXT_COMMAND) {
        u32 w0 = READ_WORD(&gfx[0]);
        u32 w1 = READ_WORD(&gfx[1]);

        switch (w0 >> 24) {
            case G_ENDDL:
                return;
            case G_DL:
                VisitShape(ToVirtual((void*)w1), depth + 1);
                if ((w0 >> 16) & 0xFF) {
                    return; // It doesn't come back.
                }
                break;
            case G_MTX:
                sJoint = ((w1 >> 24) == 0x0D) ? (s32)((w1 & 0xFFFFFF) / 0x40) : -1;
                if (sJoint >= sJointCount) {
                    sJoint = -1;
                }
                break;
            case G_VTX: {
                s32 n = (w0 >> 12) & 0xFF;
                s32 first = ((w0 >> 1) & 0x7F) - n;
                u8* vtx = ToVirtual((void*)w1);
                s32 i;

                if ((vtx == NULL) || (first < 0) || ((first + n) > 64)) {
                    return;
                }
                for (i = 0; i < n; i++, vtx += 0x10) {
                    Corner* corner = &sLoaded[first + i];

                    corner->vtx = (Vtx*)vtx;
                    corner->joint = sJoint;
                    if (sJoint >= 0) {
                        Transform(&sJointMtx[sJoint], READ_SHORT(vtx), READ_SHORT(vtx + 2), READ_SHORT(vtx + 4),
                                  &corner->pos);
                    }
                }
                break;
            }
            case G_TRI2:
                VisitTriangle(((w1 >> 16) & 0xFF) / 2, ((w1 >> 8) & 0xFF) / 2, (w1 & 0xFF) / 2);
                // Fall through
            case G_TRI1:
                VisitTriangle(((w0 >> 16) & 0xFF) / 2, ((w0 >> 8) & 0xFF) / 2, (w0 & 0xFF) / 2);
                break;
            default:
                break;
        }
    }
}

static s32 IsHand(s32 limb) {
    return (limb == PLAYER_LIMB_LEFT_HAND) || (limb == PLAYER_LIMB_RIGHT_HAND) || (limb == PLAYER_LIMB_SHEATH);
}

static void VisitLimb(s32 limb) {
    s32 i;

    if (sShapes[limb] == NULL) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sLoaded); i++) {
        sLoaded[i].joint = -1;
    }
    sLimb = limb;
    sJoint = sLimbJoint[limb];
    VisitShape(ToVirtual(sShapes[limb]), 0);
}

static void FindMouth(Player* player) {
    const Vec3f* mouth = &sMouths[player->transformation];
    Vec3f origin;

    Transform(&sHeadMtx, mouth->x, mouth->y, mouth->z, &sCenter);
    Transform(&sHeadMtx, 0.0f, mouth->y, 0.0f, &origin);
    Minus(&sCenter, &origin, &sNormal);
    MakeUnit(&sNormal);
    sChosenLimb = PLAYER_LIMB_HEAD;
}

// Makes a splash small enough to stay off his eyes and mouth. Returns false if there is no room for it.
static s32 AvoidFace(Player* player) {
    Vec3f forward = { sHeadMtx.xx, sHeadMtx.yx, sHeadMtx.zx };
    s32 i;

    // From behind it can't get there. From above or from the side it can, along the slope of his face.
    MakeUnit(&forward);
    if ((sShapes[PLAYER_LIMB_HEAD] == NULL) || (Dot3(&forward, &sNormal) < -0.5f)) {
        return true;
    }
    for (i = 0; i < MAX_FEATURES; i++) {
        const Feature* feature = &sFeatures[player->transformation][i];
        Vec3f pos;
        f32 depth;
        f32 dist;

        if (feature->radius <= 0.0f) {
            break;
        }
        Transform(&sHeadMtx, feature->pos.x, feature->pos.y, feature->pos.z, &pos);
        Minus(&pos, &sCenter, &pos);
        depth = Dot3(&pos, &sNormal);
        if (fabsf(depth) > ((sRadius * 1.5f) + feature->radius + 10.0f)) {
            continue; // On another side of him
        }
        dist = sqrtf(MAX(Dot3(&pos, &pos) - SQ(depth), 0.0f)) - feature->radius;
        sRadius = MIN(sRadius, dist / 0.9f);
    }
    return sRadius > 0.8f;
}

static f32 GetLength(f32 x, f32 y, f32 z) {
    return MAX(sqrtf(SQ(x) + SQ(y) + SQ(z)), 0.00001f);
}

// From the world to what a joint sees, and back
static void Describe(Spot* spot, s32 texture) {
    MtxF* mtx = &sJointMtx[sLimbJoint[sChosenLimb]];
    Vec3f axes[3] = { { mtx->xx, mtx->yx, mtx->zx }, { mtx->xy, mtx->yy, mtx->zy }, { mtx->xz, mtx->yz, mtx->zz } };
    Vec3f origin = { mtx->xw, mtx->yw, mtx->zw };
    Vec3f offset;
    s32 i;

    Minus(&sCenter, &origin, &offset);
    for (i = 0; i < 3; i++) {
        f32 length = MakeUnit(&axes[i]);

        spot->center[i] = CLAMP(Dot3(&offset, &axes[i]) / MAX(length, 0.00001f), -32000.0f, 32000.0f);
        spot->normal[i] = Dot3(&sNormal, &axes[i]) * 127.0f;
        spot->down[i] = Dot3(&sDown, &axes[i]) * 127.0f;
    }
    spot->radius = sRadius * 100.0f;
    spot->limb = sChosenLimb;
    spot->texture = texture;
    spot->isUsed = true;
}

static void Find(const Spot* spot) {
    MtxF mtx = sJointMtx[sLimbJoint[spot->limb]];

    sChosenLimb = spot->limb;
    sRadius = spot->radius * 0.01f;
    Transform(&mtx, spot->center[0], spot->center[1], spot->center[2], &sCenter);
    mtx.xw = mtx.yw = mtx.zw = 0.0f;
    Transform(&mtx, spot->normal[0], spot->normal[1], spot->normal[2], &sNormal);
    Transform(&mtx, spot->down[0], spot->down[1], spot->down[2], &sDown);
    MakeUnit(&sNormal);
    CrossOf(&sDown, &sNormal, &sAcross);
    MakeUnit(&sAcross);
    CrossOf(&sNormal, &sAcross, &sDown);
    MakeUnit(&sDown);
}

// Out of the triangles around the place that was found. Returns false if there are none.
static s32 Collect(s32 spot, s32 texture) {
    s32 isFace = spot >= MAX_SPLASHES;
    Stain* first = &sBlood->stains[isFace ? (MAX_SPLASHES + ((spot - MAX_SPLASHES) * FACE_PARTS)) : spot];
    s32 i;

    sPartsLeft = isFace ? (FACE_PARTS - 1) : 0;
    sPictureSize = isFace ? FACE_SIZE : TEXTURE_SIZE;
    for (i = 0; i <= sPartsLeft; i++) {
        first[i].cornerCount = first[i].triangleCount = 0;
        first[i].lastFrame = 0;
    }
    sStain = first;
    sStain->limb = sChosenLimb;
    sStain->shape = sShapes[sChosenLimb];
    sStain->texture = texture;
    sPass = PASS_COLLECT;
    for (i = 1; i <= LIMB_COUNT; i++) {
        // What he holds changes all the time, so that only has its own stains. And a face stays on the head.
        if ((i == sChosenLimb) || (!isFace && !IsHand(i) && !IsHand(sChosenLimb))) {
            VisitLimb(i);
        }
    }
    return first->triangleCount > 0;
}

static void MakeStain(PlayState* play, Player* player, Request* request) {
    Vec3f down = { 0.0f, -1.0f, 0.0f };
    s32 isFace = request->face >= 0;
    s32 spot = isFace ? (MAX_SPLASHES + request->face) : sNext;
    s32 texture = isFace ? (FACE_TEXTURE + request->face) : (s32)(Rand_ZeroOne() * (TEXTURE_COUNT - 0.01f));
    s16 angle;
    s32 i;

    sTotalWeight = 0.0f;
    sFrom = request->from;
    if (isFace) {
        f32 up = sFaceSize[player->transformation][1];

        if (sShapes[PLAYER_LIMB_HEAD] == NULL) {
            return;
        }
        FindMouth(player);
        // Down along the face, also when he looks down
        down.x = sHeadMtx.xy;
        down.y = sHeadMtx.yy;
        down.z = sHeadMtx.zy;
        MakeUnit(&down);
        sRadius = sFaceSize[player->transformation][0];
        // The mouth isn't in the middle of the picture.
        sCenter.x -= down.x * up;
        sCenter.y -= down.y * up;
        sCenter.z -= down.z * up;
    } else {
        sPass = PASS_CHOOSE;
        for (i = 1; i <= LIMB_COUNT; i++) {
            if (i != PLAYER_LIMB_SHEATH) {
                VisitLimb(i);
            }
        }
        if (sTotalWeight <= 0.0f) {
            return;
        }
        down.x = Rand_CenteredFloat(1.0f);
        down.z = Rand_CenteredFloat(1.0f);
        sRadius = (3.2f + (Rand_ZeroOne() * 3.3f)) * sFormScale[player->transformation] * request->size;
        if (!AvoidFace(player)) {
            return;
        }
    }
    CrossOf(&down, &sNormal, &sAcross);
    if (MakeUnit(&sAcross) < 0.05f) {
        sAcross.x = 1.0f;
        sAcross.y = sAcross.z = 0.0f;
    }
    CrossOf(&sNormal, &sAcross, &sDown);
    MakeUnit(&sDown);
    if (!isFace) {
        // Turned at random
        Vec3f across = sAcross;
        f32 sin;
        f32 cos;

        angle = (s16)(Rand_ZeroOne() * 65535.0f);
        sin = Math_SinS(angle);
        cos = Math_CosS(angle);
        sAcross.x = (across.x * cos) + (sDown.x * sin);
        sAcross.y = (across.y * cos) + (sDown.y * sin);
        sAcross.z = (across.z * cos) + (sDown.z * sin);
        sDown.x = (sDown.x * cos) - (across.x * sin);
        sDown.y = (sDown.y * cos) - (across.y * sin);
        sDown.z = (sDown.z * cos) - (across.z * sin);
    }

    if (Collect(spot, texture)) {
        Describe(&sOwn.spots[spot], texture);
        if (!isFace) {
            sNext = (sNext + 1) % MAX_SPLASHES;
        }
    } else {
        sOwn.spots[spot].isUsed = false;
    }
    Tell(spot);
}

static void DrawStains(PlayState* play, u32 id) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    static Mtx* sMtx[LIMB_COUNT + 1];
    s32 isStarted = false;
    s32 texture = -1;
    s32 i;
    s32 k;

    OPEN_DISPS(gfxCtx);
    for (i = 0; i <= LIMB_COUNT; i++) {
        sMtx[i] = NULL;
    }
    for (i = 0; i < MAX_STAINS; i++) {
        Stain* stain = &sBlood->stains[i];
        s32 joint;

        if ((stain->triangleCount == 0) || (sShapes[stain->limb] == NULL) || (sShapes[stain->limb] != stain->shape)) {
            continue;
        }
        if (!isStarted) {
            isStarted = true;
            POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_25);
            gDPPipeSync(POLY_OPA_DISP++);
            gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
            gSPSetGeometryMode(POLY_OPA_DISP++, G_LIGHTING | G_SHADE | G_SHADING_SMOOTH | G_CULL_BACK | G_FOG | G_ZBUFFER);
            gSPClearGeometryMode(POLY_OPA_DISP++, G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
            gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_NONE);
            gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, 0, SHADE, 0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0,
                              COMBINED);
            gDPSetRenderMode(POLY_OPA_DISP++, G_RM_FOG_SHADE_A, G_RM_ZB_XLU_DECAL2);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 165, 4, 4, 235);
        }
        if (stain->texture != texture) {
            texture = stain->texture;
            if (texture >= FACE_TEXTURE) {
                u8* face = GetFace(sBlood->form, texture - FACE_TEXTURE);

                if (face == NULL) {
                    break; // They are the last ones.
                }
                gDPLoadTextureBlock(POLY_OPA_DISP++, face, G_IM_FMT_I, G_IM_SIZ_8b, FACE_SIZE, FACE_SIZE, 0,
                                    G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, 6, 6, G_TX_NOLOD, G_TX_NOLOD);
            } else {
                gDPLoadTextureBlock(POLY_OPA_DISP++, sTextures[texture], G_IM_FMT_I, G_IM_SIZ_8b, TEXTURE_SIZE, TEXTURE_SIZE,
                                    0, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, 5, 5, G_TX_NOLOD,
                                    G_TX_NOLOD);
            }
        }

        // In between two frames, these joints have to move in the same way as those of the body.
        for (joint = 0; joint < sJointCount; joint++) {
            s32 isSmooth = stain->lastFrame == (play->gameplayFrames - 1);
            u32 component = isSmooth ? G_EX_COMPONENT_INTERPOLATE : G_EX_COMPONENT_SKIP;
            s32 isLoaded = false;

            for (k = 0; k < stain->cornerCount; k++) {
                s32 first = k;

                if (stain->joints[k] != joint) {
                    continue;
                }
                if (!isLoaded) {
                    isLoaded = true;
                    if (sMtx[joint] == NULL) {
                        Matrix_Put(&sJointMtx[joint]);
                        sMtx[joint] = Matrix_Finalize(gfxCtx);
                    }
                    gEXMatrixGroupDecomposed(POLY_OPA_DISP++, id + (i * 0x20) + joint, G_EX_PUSH, G_MTX_MODELVIEW,
                                             component, component, component, component, component, G_EX_COMPONENT_SKIP,
                                             G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
                    gSPMatrix(POLY_OPA_DISP++, sMtx[joint], G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
                }
                while (((k + 1) < stain->cornerCount) && (stain->joints[k + 1] == joint)) {
                    k++;
                }
                gSPVertex(POLY_OPA_DISP++, &stain->corners[first], k - first + 1, first);
            }
            if (isLoaded) {
                gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
            }
        }
        for (k = 0; k < stain->triangleCount; k++) {
            u8* triangle = stain->triangles[k];

            gSP1Triangle(POLY_OPA_DISP++, triangle[0], triangle[1], triangle[2], 0);
        }
        stain->lastFrame = play->gameplayFrames;
    }
    if (isStarted) {
        POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_25);
    }
    CLOSE_DISPS(gfxCtx);
}

void Bloody_AfterPlayerDraw(PlayState* play, Player* player) {
    if ((sJointCount == 0) || (player->transformation != sOwn.form)) {
        return;
    }
    sBlood = &sOwn;
    if (!sHasTextures) {
        MakeTextures();
    }
    Matrix_Push();
    if (sRequestCount > 0) {
        // One at a time, because looking through the whole model takes a moment.
        s32 i;

        MakeStain(play, player, &sRequests[0]);
        sRequestCount--;
        for (i = 0; i < sRequestCount; i++) {
            sRequests[i] = sRequests[i + 1];
        }
    }
    DrawStains(play, STAIN_ID);
    Matrix_Pop();
}

// ---- The others ----

// The one in gLinkPeer was just drawn.
void Bloody_AfterFriendDraw(PlayState* play, Player* player) {
    Blood* blood = sTheirs[gLinkPeer];
    s32 i;

    if ((blood == NULL) || (sJointCount == 0) || (player->transformation != blood->form) || !Blood_IsEnabled()) {
        return;
    }
    if (!sHasTextures) {
        MakeTextures();
    }
    sBlood = blood;
    Matrix_Push();
    for (i = 0; (blood->missing != 0) && (i < MAX_SPOTS); i++) {
        Spot* spot = &blood->spots[i];

        // One at a time here too. A part of him that can't be seen right now comes later.
        if ((blood->missing & (1u << i)) && (sShapes[spot->limb] != NULL)) {
            blood->missing &= ~(1u << i);
            Find(spot);
            Collect(i, spot->texture);
            break;
        }
    }
    DrawStains(play, STAIN_ID + ((gLinkPeer + 1) * 0x800));
    Matrix_Pop();
    sBlood = &sOwn;
}

// Someone new, who knows nothing about us and has nothing on them
void Bloody_Meet(s32 peer) {
    s32 i;

    if (sTheirs[peer] != NULL) {
        bzero(sTheirs[peer], sizeof(Blood));
    }
    sUntold[peer] = 0;
    for (i = 0; i < MAX_SPOTS; i++) {
        if (sOwn.spots[i].isUsed) {
            sUntold[peer] |= 1u << i;
        }
    }
}

// Every update, for everyone who has the mod
void Bloody_TellFriend(s32 peer) {
    u32 words[SPOTS_AT_ONCE * SPOT_WORDS];
    s32 size = 0;
    s32 i;

    for (i = 0; (sUntold[peer] != 0) && (i < MAX_SPOTS) && (size < ARRAY_COUNT(words)); i++) {
        Spot* spot = &sOwn.spots[i];
        u32* to = &words[size];

        if (!(sUntold[peer] & (1u << i))) {
            continue;
        }
        sUntold[peer] &= ~(1u << i);
        to[0] = (i << 24) | (spot->limb << 16) | (spot->texture << 8) | (spot->isUsed ? (sOwn.form + 1) : 0);
        to[1] = LINK_PACK(spot->center[0], spot->center[1]);
        to[2] = LINK_PACK(spot->center[2], spot->radius);
        to[3] = ((u32)(u8)spot->normal[0] << 24) | ((u8)spot->normal[1] << 16) | ((u8)spot->normal[2] << 8) |
                (u8)spot->down[0];
        to[4] = ((u8)spot->down[1] << 8) | (u8)spot->down[2];
        size += SPOT_WORDS;
    }
    if (size > 0) {
        Link_SendTo(peer, LINK_BLOOD, words, size);
    }
}

void Bloody_OnFriend(s32 peer, u32* words, s32 size) {
    Blood* blood = sTheirs[peer];

    if (blood == NULL) {
        blood = sTheirs[peer] = recomp_alloc(sizeof(Blood));
        if (blood == NULL) {
            return;
        }
        bzero(blood, sizeof(Blood));
    }
    for (; size >= SPOT_WORDS; size -= SPOT_WORDS, words += SPOT_WORDS) {
        u32 index = words[0] >> 24;
        s32 limb = (words[0] >> 16) & 0xFF;
        s32 texture = (words[0] >> 8) & 0xFF;
        s32 form = (words[0] & 0xFF) - 1;
        s32 isFace = index >= MAX_SPLASHES;
        Spot* spot;
        s32 i;

        if ((index >= MAX_SPOTS) || (limb > LIMB_COUNT) || (form >= PLAYER_FORM_MAX) ||
            (texture >= (FACE_TEXTURE + MAX_FACES)) || ((form >= 0) && (isFace != (texture >= FACE_TEXTURE)))) {
            continue;
        }
        spot = &blood->spots[index];
        for (i = 0; i < (isFace ? FACE_PARTS : 1); i++) {
            blood->stains[isFace ? (MAX_SPLASHES + ((index - MAX_SPLASHES) * FACE_PARTS) + i) : index].triangleCount = 0;
        }
        spot->isUsed = (form >= 0) && (limb > 0);
        if (!spot->isUsed) {
            blood->missing &= ~(1u << index);
            continue;
        }
        blood->form = form;
        blood->missing |= 1u << index;
        spot->limb = limb;
        spot->texture = texture;
        spot->center[0] = LINK_HIGH(words[1]);
        spot->center[1] = LINK_LOW(words[1]);
        spot->center[2] = LINK_HIGH(words[2]);
        spot->radius = LINK_LOW(words[2]);
        spot->normal[0] = (s8)(words[3] >> 24);
        spot->normal[1] = (s8)(words[3] >> 16);
        spot->normal[2] = (s8)(words[3] >> 8);
        spot->down[0] = (s8)words[3];
        spot->down[1] = (s8)(words[4] >> 8);
        spot->down[2] = (s8)words[4];
    }
}
