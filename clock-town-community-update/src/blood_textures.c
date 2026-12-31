#include "blood_textures.h"
#include "ultra64.h"

// Pictures of blood, made once when they are needed. The brightness is how thick and shiny it is, from the dark line where it
// dries first to the light on its edge, and the alpha is the shape. Every blot has a second picture of only its inside, without an
// edge. Those are drawn over all of the first ones, so blots that touch each other run together into one puddle.

#define SIZE 64
#define RING_SIZE 32
#define FINGERS 9
#define SPOTS 9

static u8 sBlots[PICTURE_COUNT][SIZE * SIZE] __attribute__((aligned(8)));
static u8 sInsides[PICTURE_COUNT][SIZE * SIZE] __attribute__((aligned(8)));
static u8 sCloud[SIZE * SIZE] __attribute__((aligned(8)));
static u8 sRing[RING_SIZE * RING_SIZE] __attribute__((aligned(8)));
static Gfx sBlotDL[PICTURE_COUNT][10];
static Gfx sInsideDL[PICTURE_COUNT][10];
static Gfx sCloudDL[10];
static Gfx sRingDL[10];
static u8 sDrop[RING_SIZE * RING_SIZE] __attribute__((aligned(8)));
static u8 sPuff[RING_SIZE * RING_SIZE] __attribute__((aligned(8)));
static u8 sShine[SIZE * SIZE] __attribute__((aligned(8)));
static Gfx sDropDL[10];
static Gfx sPuffDL[10];
static Gfx sShineDL[10];
static s32 sIsMade;
static u8 sIsPictureMade[PICTURE_COUNT];
static u8 sIsPictureOld[PICTURE_COUNT]; // It can be used, but it is from before the seed changed.
static s32 sNextPicture = PICTURE_PREMADE;
static u32 sSeed;
static s32 sTries; // Of the picture that is being made

static f32 Smooth(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

// The larger of two, without a sharp corner between them
static f32 Join(f32 a, f32 b, f32 soft) {
    f32 k = CLAMP(0.5f + ((a - b) * 0.5f / soft), 0.0f, 1.0f);

    return b + ((a - b) * k) + (soft * k * (1.0f - k));
}

// How far a point is inside of a line with a certain width at both ends
static f32 InsideLine(f32 x, f32 y, f32 x0, f32 y0, f32 x1, f32 y1, f32 width0, f32 width1) {
    f32 dx = x1 - x0;
    f32 dy = y1 - y0;
    f32 t = CLAMP((((x - x0) * dx) + ((y - y0) * dy)) / MAX(SQ(dx) + SQ(dy), 0.0001f), 0.0f, 1.0f);

    return width0 + ((width1 - width0) * t) - sqrtf(SQ(x - x0 - (dx * t)) + SQ(y - y0 - (dy * t)));
}

#include "blood_shapes.h"

static f32 Rand(s32 blot, s32 i, f32 min, f32 max) {
    return min + ((max - min) * Texture_Hash(i, blot, 77));
}

// How far a point is inside of the blot
static f32 GetInside(s32 blot, f32 x, f32 y) {
    f32 inside;
    s32 i;

    if (blot == BLOT_RUN) {
        f32 wave = (Texture_Noise((y + 2.0f) * 4.0f, 0.5f, 16, 4, 51) - 0.5f) * 0.20f;

        inside = InsideLine(x + wave, y * 6.0f, 0.0f, -5.4f, 0.0f, 4.4f, 0.17f, 0.40f);
        return Join(inside, InsideLine(x + wave, y * 6.0f, 0.0f, 4.5f, 0.0f, 5.0f, 0.50f, 0.66f), 0.1f) * 0.7f;
    }
    if (blot == BLOT_STREAK) {
        // Wide where it lands, then thinner, with some small ones thrown ahead
        inside = InsideLine(x, y, 0.0f, -0.52f, 0.03f, 0.62f, 0.40f, 0.10f);
        inside += (Texture_Noise((x + 2.0f) * 6.0f, (y + 2.0f) * 3.0f, 24, 12, 52) - 0.5f) * 0.14f;
        for (i = 0; i < 9; i++) {
            f32 out = Rand(blot, i + 20, 0.45f, 1.35f);
            f32 at = Rand(blot, i, -0.30f, 0.30f) * (0.5f + out);
            f32 width = Rand(blot, i + 40, 0.03f, 0.085f);

            inside = Join(inside, InsideLine(x, y, at * 0.86f, out - Rand(blot, i + 60, 0.06f, 0.30f), at, out, width * 0.3f, width), 0.03f);
        }
        return inside;
    }
    if (blot == BLOT_WALL) {

        inside = InsideLine(x, y, -0.22f, -0.72f, 0.24f, -0.66f, 0.42f, 0.36f) + ((Texture_Noise((x + 2.0f) * 4.0f, (y + 2.0f) * 4.0f, 16, 16, 3) - 0.5f) * 0.18f);
        for (i = 0; i < 7; i++) {
            f32 at = -0.56f + (i * 0.185f) + Rand(blot, i, -0.05f, 0.05f);
            f32 end = Rand(blot, i + 20, -0.35f, 1.0f) + ((i == 3) ? 0.45f : 0.0f);
            f32 width = Rand(blot, i + 40, 0.035f, 0.06f);

            end = MIN(end, 1.45f);
            inside = Join(inside, InsideLine(x, y, at, -0.6f, at + Rand(blot, i + 60, -0.03f, 0.03f), end, width * 1.3f, width), 0.05f);
            // The drop at the end
            inside = Join(inside, InsideLine(x, y, at, end - 0.02f, at, end + 0.03f, width * 1.2f, width * 1.7f), 0.03f);
        }
    } else {
        f32 dist = sqrtf(SQ(x) + SQ(y));
        f32 dirX = x / MAX(dist, 0.001f);
        f32 dirY = y / MAX(dist, 0.001f);
        f32 radius = 0.60f;

        for (i = 0; i < FINGERS; i++) {
            s16 angle = (s16)((i * (0x10000 / FINGERS)) + Rand(blot, i, -2200.0f, 2200.0f));
            f32 facing = MAX((dirX * Math_SinS(angle)) + (dirY * Math_CosS(angle)), 0.0f);

            facing *= facing;
            facing *= facing;
            facing *= facing;
            radius += facing * Rand(blot, i + 20, 0.0f, 0.36f);
        }
        inside = (radius - dist) * 0.8f;
        inside += (Texture_Noise((x + 2.0f) * 5.0f, (y + 2.0f) * 5.0f, 20, 20, blot) - 0.5f) * 0.10f;
    }
    // Loose drops, most of them stretched away from the middle
    for (i = 0; i < SPOTS; i++) {
        s16 angle = (s16)((i * (0x10000 / SPOTS)) + Rand(blot, i + 80, -3000.0f, 3000.0f));
        f32 out = Rand(blot, i + 100, 0.98f, 1.45f);
        f32 length = Rand(blot, i + 120, 0.0f, 0.16f);
        f32 width = Rand(blot, i + 140, 0.03f, 0.095f);
        f32 sin = Math_SinS(angle);
        f32 cos = Math_CosS(angle);

        if ((blot == BLOT_WALL) && (cos > 0.2f)) {
            continue;
        }
        inside = Join(inside, InsideLine(x, y, sin * (out - length), cos * (out - length), sin * out, cos * out, width * 0.4f, width),
                      0.03f);
    }
    return inside;
}

static u8 Pack(f32 intensity, f32 alpha) {
    return ((u8)(CLAMP(intensity, 0.0f, 1.0f) * 15.49f) << 4) | (u8)(CLAMP(alpha, 0.0f, 1.0f) * 15.49f);
}

// From sField
static void Shade(s32 picture, s32 noise) {
    s32 x;
    s32 y;

    for (y = 0; y < SIZE; y++) {
        for (x = 0; x < SIZE; x++) {
            f32 inside = sField[(y * SIZE) + x];
            f32 deep = Smooth(inside / 0.20f);
            f32 slopeX = sField[(y * SIZE) + MIN(x + 1, SIZE - 1)] - sField[(y * SIZE) + MAX(x - 1, 0)];
            f32 slopeY = sField[(MIN(y + 1, SIZE - 1) * SIZE) + x] - sField[(MAX(y - 1, 0) * SIZE) + x];
            f32 light = CLAMP((slopeX + (slopeY * 0.6f)) * 9.0f, 0.0f, 1.0f); // On the side of the edge that faces it
            f32 edge = 1.0f - MIN(fabsf(inside - 0.10f) / 0.07f, 1.0f);
            f32 uneven = Texture_Noise(x / 5.0f, y / 5.0f, 13, 13, noise + 9) - 0.5f;
            f32 alpha = Smooth((inside / 0.07f) + 0.5f);

            if ((x == 0) || (y == 0) || (x == (SIZE - 1)) || (y == (SIZE - 1))) {
                alpha = 0.0f;
            }
            sBlots[picture][(y * SIZE) + x] = Pack(0.33f + (deep * 0.31f) + (uneven * 0.16f * deep) + (light * edge * 0.55f),
                                                alpha * (0.80f + (deep * 0.20f)));
            // Its border must be as bright as every other one: two of these on top of each other mustn't show. Only towards the
            // middle there are some soft waves.
            uneven = Texture_Noise(x / 9.0f, y / 9.0f, 8, 8, noise + 17) - 0.5f;
            sInsides[picture][(y * SIZE) + x] = Pack(0.62f + (uneven * 0.55f * Smooth((inside - 0.16f) / 0.28f)),
                                                  (alpha > 0.0f) ? Smooth((inside - 0.05f) / 0.13f) : 0.0f);
        }
    }
}

static void MakeLoad(Gfx* gfx, u8* texture, s32 size, s32 mode, s32 mask) {
    gDPPipeSync(gfx++);
    gDPLoadTextureBlock(gfx++, texture, G_IM_FMT_IA, G_IM_SIZ_8b, size, size, 0, mode, mode, mask, mask, G_TX_NOLOD, G_TX_NOLOD);
    gSPEndDisplayList(gfx++);
}

static void MakeLoads(s32 picture) {
    MakeLoad(sBlotDL[picture], sBlots[picture], SIZE, G_TX_CLAMP, G_TX_NOMASK);
    MakeLoad(sInsideDL[picture], sInsides[picture], SIZE, G_TX_CLAMP, G_TX_NOMASK);
}

static void MakeBlot(s32 blot) {
    s32 x;
    s32 y;

    for (y = 0; y < SIZE; y++) {
        for (x = 0; x < SIZE; x++) {
            sField[(y * SIZE) + x] = GetInside(blot, PixelToPlace(x), PixelToPlace(y));
        }
    }
    Shade(blot, blot);
    MakeLoads(blot);
}

// Whether there is blood everywhere around the middle. The shine of a pool lies there.
static s32 IsSolid(void) {
    s32 i;

    for (i = 0; i < 12; i++) {
        f32 angle = i * (FULL_TURN / 12.0f);

        if (sField[(PlaceToPixel(Math_CosF(angle) * 0.5f) * SIZE) + PlaceToPixel(Math_SinF(angle) * 0.5f)] < 0.03f) {
            return false;
        }
    }
    return true;
}

// With isPart it may need more calls until it is there, so that none of them takes long.
static s32 MakePicture(s32 picture, s32 isPart) {
    // The ones that looked best
    static const u8 sPremadeSeeds[] = { 7, 29, 23, 17, 5, 19, 7, 35, 57, 65, 12, 15, 36, 44 };
    u32 seed = (sSeed * 31) + (picture * 1009);

    if (picture < PICTURE_PUDDLE) {
        seed = sPremadeSeeds[picture - PICTURE_PREMADE];
        MakeShape(picture - PICTURE_PREMADE, seed);
    } else if (picture < PICTURE_SPLASH) {
        s32 try = isPart ? sTries : 0;

        for (; try < 8; try++) {
            MakeShape(SHAPE_RANDOM_PUDDLE, seed + try);
            if (IsSolid()) {
                break;
            }
            if (isPart && (try < 7)) {
                sTries = try + 1;
                return false;
            }
        }
        if (isPart) {
            sTries = 0;
        }
    } else {
        MakeShape((picture < PICTURE_STREAK) ? SHAPE_RANDOM_SPLASH : (picture < PICTURE_WALL) ? SHAPE_RANDOM_STREAK : SHAPE_RANDOM_WALL,
                  seed);
    }
    Shade(picture, seed & 1023);
    MakeLoads(picture);
    sIsPictureMade[picture] = true;
    sIsPictureOld[picture] = false;
    return true;
}

// All at once would take too long.
void BloodTextures_Update(void) {
    if (sIsMade && (sNextPicture < PICTURE_COUNT)) {
        if ((sIsPictureMade[sNextPicture] && !sIsPictureOld[sNextPicture]) || MakePicture(sNextPicture, true)) {
            sNextPicture++;
        }
    }
}

u32 BloodTextures_GetSeed(void) {
    if (sSeed == 0) {
        sSeed = (u32)osGetTime() ^ Rand_Next();
        sSeed = MAX(sSeed, 1);
    }
    return sSeed;
}

void BloodTextures_SetSeed(u32 seed) {
    s32 i;

    if ((seed == 0) || (seed == sSeed)) {
        return;
    }
    sSeed = seed;
    sTries = 0;
    sNextPicture = PICTURE_PUDDLE;
    for (i = PICTURE_PUDDLE; i < PICTURE_COUNT; i++) {
        sIsPictureOld[i] = true;
    }
}

static s32 PickFrom(s32 first, s32 count, f32 random) {
    return first + CLAMP((s32)(random * count), 0, count - 1);
}

// More than half are random ones. It always takes the same numbers from the game's randomness.
s32 BloodTextures_Pick(StainShape kind, f32 size) {
    static const u8 sPools[] = { 0, 1, 2, 3, PICTURE_PREMADE + SHAPE_PUDDLE, PICTURE_PREMADE + SHAPE_PUDDLE, PICTURE_PREMADE + SHAPE_CROWN };
    static const u8 sSplashes[] = {
        PICTURE_PREMADE + SHAPE_BURST, PICTURE_PREMADE + SHAPE_CROWN,    PICTURE_PREMADE + SHAPE_SPRAY,
        PICTURE_PREMADE + SHAPE_SPRAY, PICTURE_PREMADE + SHAPE_ONE_SIDE, PICTURE_PREMADE + SHAPE_CAST_OFF,
        PICTURE_PREMADE + SHAPE_CLOTS, 0, 1, 2, 3,
        // Only for the larger ones
        PICTURE_PREMADE + SHAPE_ARMS, PICTURE_PREMADE + SHAPE_TWIN, PICTURE_PREMADE + SHAPE_GAPS,
    };
    static const u8 sWalls[] = { PICTURE_PREMADE + SHAPE_WALL_BURST, PICTURE_PREMADE + SHAPE_WALL_CURTAIN,
                                 PICTURE_PREMADE + SHAPE_WALL_SPRAY, BLOT_WALL };
    s32 isRandom = Rand_ZeroOne() < 0.62f;
    f32 random = Rand_ZeroOne();

    if (kind == STAIN_POOL) {
        return isRandom ? PickFrom(PICTURE_PUDDLE, PUDDLE_PICTURES, random) : sPools[PickFrom(0, ARRAY_COUNT(sPools), random)];
    }
    if (kind == STAIN_SPLASH) {
        return isRandom ? PickFrom(PICTURE_SPLASH, SPLASH_PICTURES, random)
                        : sSplashes[PickFrom(0, ARRAY_COUNT(sSplashes) - ((size > 7.5f) ? 0 : 3), random)];
    }
    if (kind == STAIN_SPOT) {
        // There are many of these, so they share a few pictures: that is faster to draw.
        return isRandom ? PickFrom(PICTURE_PUDDLE, 8, random) : PickFrom(0, BLOT_WALL, random);
    }
    if (kind == STAIN_STREAK) {
        return isRandom ? PickFrom(PICTURE_STREAK, (size < 4.0f) ? 8 : STREAK_PICTURES, random)
                        : ((random < 0.67f) ? (PICTURE_PREMADE + SHAPE_COMET) : BLOT_STREAK);
    }
    return isRandom ? PickFrom(PICTURE_WALL, WALL_PICTURES, random) : sWalls[PickFrom(0, ARRAY_COUNT(sWalls), random)];
}

void BloodTextures_Make(void) {
    s32 i;
    s32 x;
    s32 y;

    if (sIsMade) {
        return;
    }
    sIsMade = true;
    BloodTextures_GetSeed();
    for (i = 0; i < BLOT_COUNT; i++) {
        MakeBlot(i);
        sIsPictureMade[i] = true;
    }
    for (y = 0; y < SIZE; y++) {
        for (x = 0; x < SIZE; x++) {
            // Swirls
            f32 bend = Texture_Noise(x / 16.0f, y / 16.0f, 4, 4, 31) * 9.0f;
            f32 a = Texture_Noise((x + bend) / 16.0f, (y + 64.0f - bend) / 16.0f, 4, 4, 32);
            f32 b = Texture_Noise((x + 64.0f - bend) / 8.0f, (y + bend) / 8.0f, 8, 8, 33);

            sCloud[(y * SIZE) + x] = Pack(0.4f + (b * 0.6f), 0.25f + (a * 0.55f) + (b * 0.30f));
        }
    }
    for (y = 0; y < RING_SIZE; y++) {
        for (x = 0; x < RING_SIZE; x++) {
            f32 dist = sqrtf(SQ(x - 15.5f) + SQ(y - 15.5f)) / 15.5f;
            f32 ring = 1.0f - MIN(fabsf(dist - 0.78f) / 0.17f, 1.0f);
            f32 inner = 1.0f - MIN(fabsf(dist - 0.36f) / 0.14f, 1.0f);

            sRing[(y * RING_SIZE) + x] = Pack((x + y < 31) ? 1.0f : 0.45f, MAX(Smooth(ring), Smooth(inner) * 0.6f));
        }
    }
    for (y = 0; y < RING_SIZE; y++) {
        for (x = 0; x < RING_SIZE; x++) {
            f32 dx = (x - 15.5f) / 15.5f;
            f32 dy = (y - 15.5f) / 15.5f;
            f32 inside = InsideLine(dx, dy, 0.0f, -0.92f, 0.0f, 0.42f, 0.10f, 0.52f);
            f32 light = 1.0f - MIN(sqrtf(SQ(dx + 0.14f) + (SQ(dy - 0.28f) * 0.5f)) / 0.24f, 1.0f);
            f32 cloud = (Texture_Noise(x / 4.0f, y / 4.0f, 8, 8, 61) * 0.65f) + (Texture_Noise(x / 2.0f, y / 2.0f, 16, 16, 62) * 0.35f);

            sDrop[(y * RING_SIZE) + x] = Pack(0.25f + (Smooth(inside / 0.4f) * 0.35f) + (Smooth(light) * 0.7f), Smooth(inside / 0.12f));
            sPuff[(y * RING_SIZE) + x] = Pack(0.3f + (cloud * 0.6f), Smooth(1.0f - sqrtf(SQ(dx) + SQ(dy))) * (0.25f + (cloud * 0.95f)));
        }
    }
    for (y = 0; y < SIZE; y++) {
        for (x = 0; x < SIZE; x++) {
            f32 a = (Texture_Noise(x / 16.0f, y / 16.0f, 4, 4, 71) * 0.62f) + (Texture_Noise(x / 8.0f, y / 8.0f, 8, 8, 72) * 0.38f);

            sShine[(y * SIZE) + x] = Pack(0.55f + (a * 0.45f), Smooth((a - 0.56f) / 0.13f) + 0.03f);
        }
    }
    MakeLoad(sDropDL, sDrop, RING_SIZE, G_TX_CLAMP, G_TX_NOMASK);
    MakeLoad(sPuffDL, sPuff, RING_SIZE, G_TX_CLAMP, G_TX_NOMASK);
    MakeLoad(sShineDL, sShine, SIZE, G_TX_WRAP, 6);
    MakeLoad(sCloudDL, sCloud, SIZE, G_TX_WRAP, 6);

    MakeLoad(sRingDL, sRing, RING_SIZE, G_TX_CLAMP, G_TX_NOMASK);
}

Gfx* BloodTextures_GetBlot(s32 blot) {
    if (!sIsPictureMade[blot]) {
        MakePicture(blot, false);
    }
    return sBlotDL[blot];
}

Gfx* BloodTextures_GetInside(s32 blot) {
    if (!sIsPictureMade[blot]) {
        MakePicture(blot, false);
    }
    return sInsideDL[blot];
}

Gfx* BloodTextures_GetRing(void) {
    return sRingDL;
}

Gfx* BloodTextures_GetCloud(void) {
    return sCloudDL;
}

Gfx* BloodTextures_GetDrop(void) {
    return sDropDL;
}

Gfx* BloodTextures_GetPuff(void) {
    return sPuffDL;
}

Gfx* BloodTextures_GetShine(void) {
    return sShineDL;
}
