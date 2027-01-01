#include "base.h"

// The women from Ocarina of Time have hands of five triangles with stripes for fingers, and those of the men are mittens.
// These have four fingers and a thumb. They take the place of the old ones in the model itself, so the rest of the mod can
// still do with them what it wants.

#define FINGERS 5 // The last one is the thumb.
#define PALM_SIDES 6
#define PALM_RINGS 3
#define FINGER_SIDES 4
#define FINGER_RINGS 3
#define HAND_POINTS ((PALM_SIDES * PALM_RINGS) + (FINGERS * FINGER_SIDES * FINGER_RINGS))
#define HAND_COMMANDS 80

typedef struct {
    s16 objectId;
    u16 materials[2]; // Where the texture of the hand is loaded: the one that looks to +z, and its mirror image
    f32 length;
    f32 width;
    f32 thickness;
    f32 wristY; // Where the arm ends, and how thick it is there
    f32 wristZ;
    f32 wristSize;
} HandShape;

static HandShape sShapes[] = {
    { OBJECT_CNE, { 0x1920, 0x1660 }, 760.0f, 370.0f, 190.0f, 5.0f, -12.0f, 80.0f },
    { OBJECT_BOB, { 0x4398, 0x3FF0 }, 880.0f, 500.0f, 270.0f, 86.0f, -20.0f, 220.0f },
    { OBJECT_AHG, { 0x3860, 0x3488 }, 900.0f, 460.0f, 250.0f, -25.0f, 45.0f, 140.0f },
    { OBJECT_BOJ, { 0x8B58, 0x8800 }, 830.0f, 430.0f, 230.0f, 10.0f, 28.0f, 125.0f },
};

typedef struct {
    f32 x; // Of its base, compared to the length of the hand
    f32 y; // Compared to the width
    f32 length;
    f32 width;
    f32 spread; // To the side
    f32 bend;   // Towards the palm, of the first and the second half
    f32 bend2;
} Finger;

static Finger sFingers[FINGERS] = {
    { 0.50f, -0.355f, 0.40f, 0.235f, -0.10f, 0.16f, 0.50f },
    { 0.53f, -0.120f, 0.45f, 0.245f, -0.02f, 0.20f, 0.56f },
    { 0.51f, 0.115f, 0.42f, 0.235f, 0.05f, 0.24f, 0.62f },
    { 0.47f, 0.335f, 0.33f, 0.205f, 0.13f, 0.28f, 0.68f },
    { 0.17f, -0.340f, 0.43f, 0.270f, -0.95f, 0.42f, 0.38f },
};

static Vtx sPoints[ARRAY_COUNT(sShapes)][2][HAND_POINTS];
static Gfx sHands[ARRAY_COUNT(sShapes)][2][HAND_COMMANDS];
static u8 sIsMade[ARRAY_COUNT(sShapes)];

static void SetPoint(Vtx* vertex, s32 isMirrored, f32 x, f32 y, f32 z, f32 normalX, f32 normalY, f32 normalZ, f32 s, f32 t, f32 scale) {
    f32 length = sqrtf(SQ(normalX) + SQ(normalY) + SQ(normalZ));
    f32 side = isMirrored ? -1.0f : 1.0f;

    length = 120.0f / MAX(length, 0.001f);
    vertex->n.ob[0] = (s16)x;
    vertex->n.ob[1] = (s16)y;
    vertex->n.ob[2] = (s16)(z * side);
    vertex->n.flag = 0;
    vertex->n.tc[0] = (s16)(s * scale);
    vertex->n.tc[1] = (s16)(t * scale);
    vertex->n.n[0] = (s8)(normalX * length);
    vertex->n.n[1] = (s8)(normalY * length);
    vertex->n.n[2] = (s8)(normalZ * length * side);
    vertex->n.a = 255;
}

static Gfx* AddQuad(Gfx* gfx, s32 isMirrored, s32 a, s32 b, s32 c, s32 d) {
    if (isMirrored) {
        gSP2Triangles(gfx++, a, c, b, 0, a, d, c, 0);
    } else {
        gSP2Triangles(gfx++, a, b, c, 0, a, c, d, 0);
    }
    return gfx;
}

// The sides between two rings of corners
static Gfx* AddTube(Gfx* gfx, s32 isMirrored, s32 first, s32 sides, s32 rings) {
    s32 ring;
    s32 i;

    for (ring = 0; ring < (rings - 1); ring++) {
        for (i = 0; i < sides; i++) {
            s32 here = first + (ring * sides);
            s32 next = (i + 1) % sides;

            gfx = AddQuad(gfx, isMirrored, here + i, here + sides + i, here + sides + next, here + next);
        }
    }
    return gfx;
}

// From the end of the arm to the knuckles. The texture of it is the right half of the picture.
static void MakePalm(HandShape* shape, s32 isMirrored, Vtx* vertex, f32 scale) {
    static f32 sSides[PALM_SIDES][2] = { { -1.0f, 0.0f }, { -0.68f, 1.0f }, { 0.68f, 1.0f }, { 1.0f, 0.0f }, { 0.62f, -1.0f }, { -0.62f, -1.0f } };
    static f32 sAcross[PALM_SIDES] = { 4.6f, 5.1f, 7.1f, 7.6f, 7.1f, 5.1f };
    s32 ring;
    s32 i;

    for (ring = 0; ring < PALM_RINGS; ring++) {
        f32 x = (ring == 0) ? -70.0f : (ring == 1) ? (shape->length * 0.14f) : (shape->length * 0.535f);
        f32 y = (ring == 0) ? shape->wristY : (ring == 1) ? (shape->wristY * 0.5f) : 0.0f;
        f32 z = (ring == 0) ? shape->wristZ : (ring == 1) ? (shape->wristZ * 0.5f) : 0.0f;
        f32 width = (ring == 0) ? (shape->wristSize * 0.85f) : (ring == 1) ? (shape->width * 0.38f) : (shape->width * 0.475f);
        f32 height = (ring == 0) ? (shape->wristSize * 0.80f) : (ring == 1) ? (shape->thickness * 0.5f) : (shape->thickness * 0.36f);

        for (i = 0; i < PALM_SIDES; i++) {
            SetPoint(vertex++, isMirrored, x, y + (sSides[i][0] * width), z + (sSides[i][1] * height), 0.15f, sSides[i][0] * 0.8f,
                     sSides[i][1], sAcross[i], (ring == 0) ? 0.3f : (ring == 1) ? 2.6f : ((i == 1) || (i == 2)) ? 7.7f : 5.6f, scale);
        }
    }
}

// The left half of the picture is the back of a finger. The inside of it ends before the nail.
static void MakeFinger(HandShape* shape, s32 isMirrored, Finger* finger, Vtx* vertex, f32 scale) {
    f32 x = finger->x * shape->length;
    f32 y = finger->y * shape->width;
    f32 z = ((finger == &sFingers[FINGERS - 1]) ? -0.18f : 0.02f) * shape->thickness;
    f32 part = finger->length * shape->length * 0.5f;
    s32 ring;
    s32 i;

    for (ring = 0; ring < FINGER_RINGS; ring++) {
        // Halfway between both of them at the joint
        f32 bend = (ring == 0) ? finger->bend : (ring == 1) ? ((finger->bend + finger->bend2) * 0.5f) : finger->bend2;
        f32 spread = finger->spread * ((ring == 0) ? 1.0f : (ring == 1) ? 0.8f : 0.6f);
        f32 cosB = Math_CosS((s16)(bend * 10430.4f));
        f32 sinB = Math_SinS((s16)(bend * 10430.4f));
        f32 cosS = Math_CosS((s16)(spread * 10430.4f));
        f32 sinS = Math_SinS((s16)(spread * 10430.4f));
        f32 width = finger->width * shape->width * ((ring == 0) ? 0.50f : (ring == 1) ? 0.48f : 0.33f);
        f32 height = width * ((ring == 2) ? 0.75f : 0.88f);

        if (ring > 0) {
            f32 length = part * ((ring == 1) ? 1.0f : 0.95f);
            f32 along = (ring == 1) ? finger->bend : finger->bend2;
            f32 flat = Math_CosS((s16)(along * 10430.4f)) * length;
            f32 aside = finger->spread * ((ring == 1) ? 1.0f : 0.6f);

            x += flat * Math_CosS((s16)(aside * 10430.4f));
            y += flat * Math_SinS((s16)(aside * 10430.4f));
            z -= Math_SinS((s16)(along * 10430.4f)) * length;
        }
        for (i = 0; i < FINGER_SIDES; i++) {
            f32 across = ((i == 0) || (i == 3)) ? -1.0f : 1.0f;
            f32 up = (i == 0 || i == 1) ? 1.0f : -1.0f;
            f32 inset = (up > 0.0f) ? 0.80f : 1.0f; // A bit rounder on the back
            f32 outX = (up * sinB * cosS * height) - (across * inset * sinS * width);
            f32 outY = (up * sinB * sinS * height) + (across * inset * cosS * width);
            f32 outZ = up * cosB * height;
            f32 tip = (ring == 2) ? (width * 0.9f) : 0.0f; // The end of it looks forwards.

            SetPoint(vertex++, isMirrored, x + outX, y + outY, z + outZ, outX + (tip * cosB), outY + (tip * sinS), outZ - (tip * sinB),
                     (across < 0.0f) ? ((up > 0.0f) ? 0.7f : 0.3f) : ((up > 0.0f) ? 3.3f : 3.7f),
                     (ring == 0) ? 0.2f : (ring == 1) ? 3.6f : (up > 0.0f) ? 7.8f : 5.6f, scale);
        }
    }
}

static void MakeHand(HandShape* shape, s32 isMirrored, Vtx* points, Gfx* gfx, f32 scale) {
    s32 perFinger = FINGER_SIDES * FINGER_RINGS;
    s32 i;

    MakePalm(shape, isMirrored, points, scale);
    gSPVertex(gfx++, points, PALM_SIDES * PALM_RINGS, 0);
    gfx = AddTube(gfx, isMirrored, 0, PALM_SIDES, PALM_RINGS);
    // Between the fingers
    gfx = AddQuad(gfx, isMirrored, 12, 15, 14, 13);
    gfx = AddQuad(gfx, isMirrored, 12, 17, 16, 15);
    points += PALM_SIDES * PALM_RINGS;
    for (i = 0; i < FINGERS; i++) {
        s32 first = (i & 1) ? perFinger : 0;

        MakeFinger(shape, isMirrored, &sFingers[i], &points[i * perFinger], scale);
        if (first == 0) {
            gSPVertex(gfx++, &points[i * perFinger], (i == (FINGERS - 1)) ? perFinger : (2 * perFinger), 0);
        }
        gfx = AddTube(gfx, isMirrored, first, FINGER_SIDES, FINGER_RINGS);
        gfx = AddQuad(gfx, isMirrored, first + 8, first + 11, first + 10, first + 9);
    }
    gSPEndDisplayList(gfx++);
}

// How many points of the old picture go into the eight of the new one
void FolkHands_Apply(s16 objectId, u8* object, f32 pictureScale) {
    s32 index;
    s32 i;

    for (index = 0; index < ARRAY_COUNT(sShapes); index++) {
        HandShape* shape = &sShapes[index];

        if (shape->objectId != objectId) {
            continue;
        }
        for (i = 0; i < 2; i++) {
            Gfx* gfx = (Gfx*)&object[shape->materials[i]];

            if (!sIsMade[index]) {
                MakeHand(shape, i != 0, sPoints[index][i], sHands[index][i], 32.0f * pictureScale);
            }
            for (; (gfx->words.w0 >> 24) != G_ENDDL; gfx++) {
                if ((gfx->words.w0 >> 24) == G_VTX) {
                    gSPBranchList(gfx, sHands[index][i]);
                    break;
                }
            }
        }
        sIsMade[index] = true;
    }
}
