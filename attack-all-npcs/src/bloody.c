#include "attack_all_npcs.h"
#include "recompconfig.h"
#include "rt64_extended_gbi.h"

// Blood on Link himself, in any form.
//
// A stain is made of the triangles of his own model around the spot that was hit, drawn once more on top with a picture of
// blood. The corners keep the joints they belong to, so a stain bends and stretches along with the skin.

#define MAX_STAINS 28
#define MAX_CORNERS 32 // The most that the renderer can hold at once
#define MAX_TRIANGLES 40
#define MAX_REQUESTS 12
#define TEXTURE_SIZE 32
#define MOUTH_TEXTURE 3 // From here on there is one for around the mouth of each form.
#define TEXTURE_COUNT (MOUTH_TEXTURE + PLAYER_FORM_MAX)
#define LIPS_HEIGHT 10.5f // Where the lips are on that texture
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

typedef struct {
    Vec3f from;
    f32 size;
    u8 isMouth;
} Request;

typedef struct {
    Vec3f pos;
    Vtx* vtx;
    s8 joint;
} Corner;

typedef enum { PASS_CHOOSE, PASS_COLLECT } Pass;

static Stain sStains[MAX_STAINS];
static s32 sNext; // Where the next stain goes, which is over the oldest one when there is no space left
static Request sRequests[MAX_REQUESTS];
static s32 sRequestCount;
static s16 sForm = -1;
static s32 sFile = -1;
static s32 sDay;
static u8 sTextures[TEXTURE_COUNT][TEXTURE_SIZE * TEXTURE_SIZE] __attribute__((aligned(8)));
static s32 sHasTextures;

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

// The mouth, seen from the joint of the head: x is forward and y is down
static const Vec3f sMouths[PLAYER_FORM_MAX] = {
    { 695.0f, -160.0f, 0.0f }, // Fierce Deity
    { 1007.0f, -557.0f, 0.0f }, // Goron
    { 720.0f, -216.0f, 0.0f }, // Zora
    { 1252.0f, -480.0f, 0.0f }, // Deku
    { 688.0f, -54.0f, 0.0f }, // Human
};
static const f32 sFormScale[PLAYER_FORM_MAX] = { 1.15f, 1.7f, 1.1f, 0.75f, 0.85f };
static const f32 sMouthSize[PLAYER_FORM_MAX] = { 3.0f, 9.0f, 3.2f, 5.6f, 2.8f };
// Half the width and height of the lips, which stay clean
static const f32 sLips[PLAYER_FORM_MAX][2] = {
    { 1.05f, 0.45f }, { 6.5f, 1.5f }, { 1.35f, 0.5f }, { 3.0f, 3.0f }, { 0.95f, 0.45f },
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

static void AddBlob(u8* texture, f32 x, f32 y, f32 radius) {
    s32 i;
    s32 k;

    for (i = 1; i < TEXTURE_SIZE - 1; i++) {
        for (k = 1; k < TEXTURE_SIZE - 1; k++) {
            f32 dist = sqrtf(SQ(k + 0.5f - x) + SQ(i + 0.5f - y));
            s32 value = (s32)(((radius - dist) * 0.8f + 0.5f) * 255.0f);
            u8* pixel = &texture[(i * TEXTURE_SIZE) + k];

            value = CLAMP(value, 0, 255);
            *pixel = MAX(*pixel, value);
        }
    }
}

// Smeared around the lips and running down the chin
static void MakeMouthTexture(u8* texture, s32 form) {
    f32 scale = (TEXTURE_SIZE / 2) / sMouthSize[form];
    f32 width = sLips[form][0] * scale;
    f32 height = sLips[form][1] * scale;
    s32 i;
    s32 k;

    for (k = 0; k < 24; k++) {
        s16 angle = k * (0x10000 / 24);
        f32 down = Math_CosS(angle); // More of it below than above
        f32 radius = 1.5f + (down * 0.7f) + (Rand_ZeroOne() * 0.9f);

        AddBlob(texture, 16.0f + (Math_SinS(angle) * (width + 1.0f)), LIPS_HEIGHT + (down * (height + 1.0f)), radius);
    }
    for (k = 0; k < 5; k++) {
        f32 x = 16.0f + ((k - 2) * MIN(width, 9.0f) * 0.45f) + Rand_CenteredFloat(1.2f);
        f32 y = LIPS_HEIGHT + (height * 0.8f);
        f32 end = y + 4.0f + (Rand_ZeroOne() * 8.0f);

        end = MIN(end, 29.0f);
        for (; y < end; y += 1.0f) {
            AddBlob(texture, x, y, 1.25f);
        }
        AddBlob(texture, x, end, 1.5f);
    }
    for (i = 0; i < TEXTURE_SIZE; i++) {
        for (k = 0; k < TEXTURE_SIZE; k++) {
            f32 x = (k + 0.5f - 16.0f) / width;
            f32 y = (i + 0.5f - LIPS_HEIGHT) / height;
            f32 left = (sqrtf(SQ(x) + SQ(y)) - 0.95f) * 4.0f;

            texture[(i * TEXTURE_SIZE) + k] *= CLAMP(left, 0.0f, 1.0f);
        }
    }
}

static void MakeTextures(void) {
    s32 i;
    s32 k;

    bzero(sTextures, sizeof(sTextures));
    for (i = 0; i < MOUTH_TEXTURE; i++) {
        // A splash with drops around it, some of which left a trail
        for (k = 0; k < 7; k++) {
            s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
            f32 dist = Rand_ZeroOne() * 4.5f;

            AddBlob(sTextures[i], 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist),
                    2.5f + (Rand_ZeroOne() * 3.0f));
        }
        for (k = 0; k < 13; k++) {
            s16 angle = (s16)((k * 0x13B1) + (s32)(Rand_ZeroOne() * 5000.0f));
            f32 dist = 8.0f + (Rand_ZeroOne() * 5.0f);
            f32 size = 0.7f + (Rand_ZeroOne() * 1.1f);

            AddBlob(sTextures[i], 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist), size);
            if ((k % 3) == 0) {
                for (; dist > 6.0f; dist -= 1.0f) {
                    AddBlob(sTextures[i], 16.0f + (Math_SinS(angle) * dist), 16.0f + (Math_CosS(angle) * dist), size * 0.75f);
                }
            }
        }
    }
    for (i = 0; i < PLAYER_FORM_MAX; i++) {
        MakeMouthTexture(sTextures[MOUTH_TEXTURE + i], i);
    }
    sHasTextures = true;
}

static void Clean(void) {
    s32 i;

    for (i = 0; i < MAX_STAINS; i++) {
        sStains[i].triangleCount = 0;
    }
    sNext = 0;
    sRequestCount = 0;
}

static void AddRequest(Vec3f* from, f32 size, s32 isMouth) {
    if (!Blood_IsEnabled() || (sRequestCount >= MAX_REQUESTS)) {
        return;
    }
    if (from != NULL) {
        sRequests[sRequestCount].from = *from;
    }
    sRequests[sRequestCount].size = size;
    sRequests[sRequestCount].isMouth = isMouth;
    sRequestCount++;
}

// Blood that comes from somewhere hits whatever side of him faces it.
void Bloody_Splash(Vec3f* from, s32 count, f32 size) {
    for (; count > 0; count--) {
        AddRequest(from, size * (0.75f + (Rand_ZeroOne() * 0.6f)), false);
    }
}

void Bloody_Mouth(s32 count) {
    for (; count > 0; count--) {
        AddRequest(NULL, 0.85f + (Rand_ZeroOne() * 0.3f), true);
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
    if ((player->transformation != sForm) || (gSaveContext.fileNum != sFile) || (gSaveContext.save.day < sDay) ||
        !Blood_IsEnabled()) {
        Clean();
    }
    sForm = player->transformation;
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
    x = (0.5f + (0.5f * x)) * TEXTURE_SIZE * 32.0f;
    y = (0.5f + (0.5f * y)) * TEXTURE_SIZE * 32.0f;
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

        if ((sStain->triangleCount >= MAX_TRIANGLES) || (Dot3(&normal, &sNormal) < 0.05f)) {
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
                return;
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

static void MakeStain(PlayState* play, Player* player, Request* request) {
    Vec3f down = { 0.0f, -1.0f, 0.0f };
    s16 angle;
    s32 i;

    sTotalWeight = 0.0f;
    sFrom = request->from;
    if (request->isMouth) {
        if (sShapes[PLAYER_LIMB_HEAD] == NULL) {
            return;
        }
        FindMouth(player);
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
    }

    if (request->isMouth) {
        // Down along the face, also when he looks down
        down.x = sHeadMtx.xy;
        down.y = sHeadMtx.yy;
        down.z = sHeadMtx.zy;
        MakeUnit(&down);
        sRadius = sMouthSize[player->transformation];
        // The lips aren't in the middle of the texture.
        sCenter.x += down.x * sRadius * (1.0f - (LIPS_HEIGHT / 16.0f));
        sCenter.y += down.y * sRadius * (1.0f - (LIPS_HEIGHT / 16.0f));
        sCenter.z += down.z * sRadius * (1.0f - (LIPS_HEIGHT / 16.0f));
    } else {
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
    if (!request->isMouth) {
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

    sStain = &sStains[sNext];
    if (request->isMouth) {
        // Never more than two on top of each other, or eating would clean the rest of him
        s32 found = 0;

        for (i = 0; i < MAX_STAINS; i++) {
            if ((sStains[i].triangleCount > 0) && (sStains[i].texture >= MOUTH_TEXTURE) && (++found == 2)) {
                sStain = &sStains[i];
            }
        }
    }
    sStain->cornerCount = sStain->triangleCount = 0;
    sStain->limb = sChosenLimb;
    sStain->shape = sShapes[sChosenLimb];
    sStain->texture = request->isMouth ? (MOUTH_TEXTURE + player->transformation) : (s32)(Rand_ZeroOne() * (MOUTH_TEXTURE - 0.01f));
    sStain->lastFrame = 0;
    sPass = PASS_COLLECT;
    for (i = 1; i <= LIMB_COUNT; i++) {
        // What he holds changes all the time, so that only has its own stains.
        if ((i == sChosenLimb) || (!IsHand(i) && !IsHand(sChosenLimb))) {
            VisitLimb(i);
        }
    }
    if ((sStain->triangleCount > 0) && (sStain == &sStains[sNext])) {
        sNext = (sNext + 1) % MAX_STAINS;
    }
}

static void DrawStains(PlayState* play) {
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
        Stain* stain = &sStains[i];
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
            gDPLoadTextureBlock(POLY_OPA_DISP++, sTextures[texture], G_IM_FMT_I, G_IM_SIZ_8b, TEXTURE_SIZE, TEXTURE_SIZE, 0,
                                G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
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
                    gEXMatrixGroupDecomposed(POLY_OPA_DISP++, STAIN_ID + (i * 0x20) + joint, G_EX_PUSH, G_MTX_MODELVIEW,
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
    if ((sJointCount == 0) || (player->transformation != sForm)) {
        return;
    }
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
    DrawStains(play);
    Matrix_Pop();
}
