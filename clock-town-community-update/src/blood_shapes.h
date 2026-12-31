#ifndef BLOOD_SHAPES_H
#define BLOOD_SHAPES_H

// The shapes of blood stains. Each one is drawn with a few kinds of strokes: lumps, rays with a drop at the end, loose drops and
// runs. The same number always gives the same shape, so that everyone who plays together sees the same.

#define SHAPE_PIXELS 64
#define SHAPE_REACH 1.7f // Of the picture, when the blot itself has a radius of about 1
#define SHAPE_LIMIT 1.58f // Nothing goes further out than this.

typedef enum {
    // Large ones on the floor
    SHAPE_PUDDLE,
    SHAPE_ARMS,
    SHAPE_TWIN,
    SHAPE_GAPS,
    // Splashes on the floor
    SHAPE_BURST,
    SHAPE_CROWN,
    SHAPE_SPRAY,
    SHAPE_ONE_SIDE,
    SHAPE_CAST_OFF,
    SHAPE_CLOTS,
    // Small ones that came in at a flat angle
    SHAPE_COMET,
    // On walls
    SHAPE_WALL_BURST,
    SHAPE_WALL_CURTAIN,
    SHAPE_WALL_SPRAY,
    SHAPE_NEW_COUNT,
    // Different for every number
    SHAPE_RANDOM_PUDDLE = SHAPE_NEW_COUNT,
    SHAPE_RANDOM_SPLASH,
    SHAPE_RANDOM_STREAK,
    SHAPE_RANDOM_WALL,
    SHAPE_MAX
} BloodShape;

// Only for blood_textures.c

static f32 sField[SHAPE_PIXELS * SHAPE_PIXELS]; // How far each point is inside of the blood
static f32 sBendX[SHAPE_PIXELS * SHAPE_PIXELS];
static f32 sBendY[SHAPE_PIXELS * SHAPE_PIXELS];
static s32 sIsBent;
static u32 sShapeSeed;

static f32 Next(f32 min, f32 max) {
    sShapeSeed ^= sShapeSeed << 13;
    sShapeSeed ^= sShapeSeed >> 17;
    sShapeSeed ^= sShapeSeed << 5;
    return min + ((max - min) * ((sShapeSeed & 0xFFFFFF) / 16777215.0f));
}

// Many small ones and only a few large ones
static f32 NextSize(f32 min, f32 max) {
    f32 r = Next(0.0f, 1.0f);

    return min + ((max - min) * r * r * r);
}

// Around 0, most of them close to it
static f32 NextNear(f32 width) {
    return (Next(-1.0f, 1.0f) + Next(-1.0f, 1.0f)) * 0.5f * width;
}

static f32 PixelToPlace(s32 pixel) {
    return (((pixel + 0.5f) / SHAPE_PIXELS) - 0.5f) * 2.0f * SHAPE_REACH;
}

static s32 PlaceToPixel(f32 place) {
    s32 pixel = (s32)(((place / (2.0f * SHAPE_REACH)) + 0.5f) * SHAPE_PIXELS);

    return CLAMP(pixel, 0, SHAPE_PIXELS - 1);
}

static void StartShape(u32 seed) {
    s32 i;

    sShapeSeed = (seed * 2654435769U) ^ 0x5BD1E995;
    if (sShapeSeed == 0) {
        sShapeSeed = 1;
    }
    for (i = 0; i < 4; i++) {
        Next(0.0f, 1.0f);
    }
    for (i = 0; i < SHAPE_PIXELS * SHAPE_PIXELS; i++) {
        sField[i] = -1.0f;
    }
    sIsBent = false;
}

// Lines that are drawn after this are uneven.
static void Bend(f32 amount, f32 cells) {
    s32 seed = (s32)Next(0.0f, 60000.0f);
    s32 x;
    s32 y;

    sIsBent = amount > 0.0f;
    if (!sIsBent) {
        return;
    }
    for (y = 0; y < SHAPE_PIXELS; y++) {
        for (x = 0; x < SHAPE_PIXELS; x++) {
            f32 u = (x * cells) / SHAPE_PIXELS;
            f32 v = (y * cells) / SHAPE_PIXELS;
            s32 i = (y * SHAPE_PIXELS) + x;

            sBendX[i] = (((Texture_Noise(u, v, 64, 64, seed) - 0.5f) * 1.4f) + ((Texture_Noise(u * 2.3f, v * 2.3f, 64, 64, seed + 1) - 0.5f) * 0.6f)) * amount;
            sBendY[i] = (((Texture_Noise(u, v, 64, 64, seed + 2) - 0.5f) * 1.4f) + ((Texture_Noise(u * 2.3f, v * 2.3f, 64, 64, seed + 3) - 0.5f) * 0.6f)) * amount;
        }
    }
}

// With negative widths it takes something away instead.
static void AddStroke(f32 x0, f32 y0, f32 x1, f32 y1, f32 width0, f32 width1, f32 soft, s32 isHole) {
    f32 margin = MAX(width0, width1) + soft + 0.12f + (sIsBent ? 0.25f : 0.0f);
    s32 left = PlaceToPixel(MIN(x0, x1) - margin);
    s32 right = PlaceToPixel(MAX(x0, x1) + margin);
    s32 top = PlaceToPixel(MIN(y0, y1) - margin);
    s32 bottom = PlaceToPixel(MAX(y0, y1) + margin);
    s32 x;
    s32 y;

    for (y = top; y <= bottom; y++) {
        for (x = left; x <= right; x++) {
            s32 i = (y * SHAPE_PIXELS) + x;
            f32 px = PixelToPlace(x) + (sIsBent ? sBendX[i] : 0.0f);
            f32 py = PixelToPlace(y) + (sIsBent ? sBendY[i] : 0.0f);
            f32 inside = InsideLine(px, py, x0, y0, x1, y1, width0, width1);

            sField[i] = isHole ? -Join(-sField[i], inside, soft) : Join(sField[i], inside, soft);
        }
    }
}

static void AddLump(f32 x, f32 y, f32 radius, f32 soft) {
    AddStroke(x, y, x, y, radius, radius, soft, false);
}

// The edge isn't smooth, only where there is something already.
static void Roughen(f32 amount, f32 cells) {
    s32 seed = (s32)Next(0.0f, 60000.0f);
    s32 x;
    s32 y;

    for (y = 0; y < SHAPE_PIXELS; y++) {
        for (x = 0; x < SHAPE_PIXELS; x++) {
            s32 i = (y * SHAPE_PIXELS) + x;

            if (sField[i] > -0.5f) {
                sField[i] += (Texture_Noise((x * cells) / SHAPE_PIXELS, (y * cells) / SHAPE_PIXELS, 64, 64, seed) - 0.5f) * amount;
            }
        }
    }
}

// A drop that flew away from the middle: round in front, with a thin tail that points back
static void AddFlung(f32 fromX, f32 fromY, f32 angle, f32 out, f32 tail, f32 width) {
    f32 sin = Math_SinF(angle);
    f32 cos = Math_CosF(angle);
    f32 x = fromX + (sin * out);
    f32 y = fromY + (cos * out);
    f32 most = MAX(fabsf(x), fabsf(y)) + width;

    if (most > SHAPE_LIMIT) {
        return;
    }
    AddStroke(x - (sin * tail), y - (cos * tail), x, y, width * 0.3f, width, 0.02f, false);
}

// Out of the blot: a short wedge, and in the same line what broke off from it. Never one long thin line.
static void AddRay(f32 fromX, f32 fromY, f32 angle, f32 start, f32 end, f32 width) {
    f32 sin = Math_SinF(angle);
    f32 cos = Math_CosF(angle);
    f32 far = MAX(fabsf(fromX + (sin * end)), fabsf(fromY + (cos * end)));
    f32 solid;
    f32 out;

    if (far > 1.45f) {
        end *= 1.45f / far;
    }
    width *= 1.25f;
    solid = start + ((end - start) * Next(0.35f, 0.70f));
    solid = MIN(solid, start + 0.62f);
    AddStroke(fromX + (sin * start), fromY + (cos * start), fromX + (sin * solid), fromY + (cos * solid), width, width * 0.35f, 0.05f, false);
    out = solid + Next(0.05f, 0.14f);
    while (out < end) {
        f32 size = width * Next(0.32f, 0.75f);

        AddFlung(fromX, fromY, angle + Next(-0.03f, 0.03f), out, size * Next(0.0f, 2.2f), size);
        out += (size * 2.0f) + Next(0.05f, 0.24f);
    }
}

static void AddDrops(s32 count, f32 x, f32 y, f32 near, f32 far, f32 angle, f32 spread, f32 minWidth, f32 maxWidth) {
    s32 i;

    for (i = 0; i < count; i++) {
        f32 out = near + ((far - near) * Next(0.0f, 1.0f));
        f32 width = NextSize(minWidth, maxWidth);

        AddFlung(x, y, angle + NextNear(spread), out, Next(0.0f, 0.22f) * MIN(out, 1.0f), width);
    }
}

// Down a wall, with a thicker end
static void AddRun(f32 x, f32 y, f32 end, f32 width) {
    f32 lean = Next(-0.03f, 0.03f);

    end = MIN(end, 1.5f);
    if (end < y + 0.1f) {
        return;
    }
    AddStroke(x, y, x + lean, end, width * 1.15f, width * 0.75f, 0.05f, false);
    AddStroke(x + lean, end - (width * 1.5f), x + lean, end, width * 1.0f, width * 1.55f, 0.03f, false);
}

#define FULL_TURN 6.2831853f

// Lumps that run together. Smooth, because this one had the time to spread.
static void MakePuddle(s32 lumps, f32 spread, f32 size, f32 rough) {
    f32 angle = Next(0.0f, FULL_TURN);
    s32 i;

    Bend(0.26f, 3.5f);
    AddLump(0.0f, 0.0f, size, 0.25f);
    for (i = 0; i < lumps; i++) {
        f32 out = Next(0.45f, 1.0f) * spread;

        angle += (FULL_TURN / lumps) * Next(0.6f, 1.4f);
        AddLump(Math_SinF(angle) * out, Math_CosF(angle) * out, size * Next(0.35f, 0.8f), 0.22f);
    }
    Bend(0.0f, 0.0f);
    Roughen(rough, 7.0f);
}

// Rays in groups: evenly spread ones look like a star.
static void AddRays(s32 count, f32 x, f32 y, f32 core, f32 longest, f32 angle, f32 spread, f32 width) {
    f32 group = angle;
    s32 left = 0;
    s32 i;

    for (i = 0; i < count; i++) {
        f32 r = Next(0.0f, 1.0f);

        if (left-- <= 0) {
            group = angle + Next(-spread, spread);
            left = (s32)Next(0.0f, 4.0f);
        }
        AddRay(x, y, group + NextNear(0.32f), core * 0.5f, core + 0.06f + ((longest - core) * r * r), width * Next(0.6f, 1.3f));
    }
}

static void MakeShape(BloodShape shape, u32 seed) {
    f32 angle;
    f32 x;
    f32 y;
    s32 count;
    s32 i;

    StartShape(seed);
    angle = Next(0.0f, FULL_TURN);
    switch (shape) {
        case SHAPE_PUDDLE:
            MakePuddle(5, 0.72f, 0.52f, 0.06f);
            AddDrops(9, 0.0f, 0.0f, 1.05f, 1.5f, 0.0f, FULL_TURN, 0.022f, 0.07f);
            break;
        case SHAPE_ARMS:
            // Some of it flowed off to one side.
            Bend(0.30f, 3.5f);
            AddLump(-0.05f, -0.55f, 0.58f, 0.2f);
            AddLump(0.42f, -0.72f, 0.34f, 0.2f);
            AddLump(-0.48f, -0.30f, 0.34f, 0.2f);
            Bend(0.40f, 4.0f);
            AddStroke(-0.15f, -0.3f, Next(-0.3f, 0.1f), Next(0.9f, 1.3f), 0.30f, 0.13f, 0.12f, false);
            AddStroke(0.35f, -0.5f, Next(0.3f, 0.6f), Next(0.2f, 0.7f), 0.22f, 0.12f, 0.12f, false);
            AddStroke(-0.55f, -0.3f, Next(-0.8f, -0.6f), Next(0.1f, 0.4f), 0.18f, 0.12f, 0.12f, false);
            Bend(0.0f, 0.0f);
            Roughen(0.08f, 8.0f);
            AddDrops(16, 0.0f, -0.2f, 0.8f, 1.5f, 0.0f, FULL_TURN, 0.022f, 0.08f);
            break;
        case SHAPE_TWIN:
            Bend(0.34f, 4.5f);
            AddLump(-0.38f, -0.34f, 0.56f, 0.1f);
            AddLump(-0.72f, 0.12f, 0.28f, 0.16f);
            AddLump(0.05f, -0.74f, 0.26f, 0.16f);
            AddLump(0.62f, 0.62f, 0.27f, 0.1f);
            AddLump(0.84f, 0.36f, 0.16f, 0.14f);
            AddLump(0.38f, 0.86f, 0.13f, 0.14f);
            AddStroke(-0.1f, 0.0f, 0.5f, 0.5f, 0.20f, 0.12f, 0.16f, false);
            Bend(0.0f, 0.0f);
            Roughen(0.09f, 8.0f);
            AddDrops(20, 0.1f, 0.1f, 0.6f, 1.45f, 0.0f, FULL_TURN, 0.022f, 0.10f);
            break;
        case SHAPE_GAPS:
            MakePuddle(6, 0.80f, 0.60f, 0.10f);
            Bend(0.30f, 6.0f);
            for (i = 0; i < 3; i++) {
                x = NextNear(1.1f);
                y = NextNear(1.1f);
                AddStroke(x, y, x + Next(-0.12f, 0.12f), y + Next(-0.12f, 0.12f), Next(0.03f, 0.09f), Next(0.02f, 0.06f), 0.03f, true);
            }
            Bend(0.0f, 0.0f);
            AddDrops(12, 0.0f, 0.0f, 0.9f, 1.5f, 0.0f, FULL_TURN, 0.022f, 0.08f);
            break;
        case SHAPE_BURST:
            Bend(0.20f, 6.0f);
            AddLump(0.0f, 0.0f, 0.36f, 0.1f);
            AddLump(Next(-0.2f, 0.2f), Next(-0.2f, 0.2f), 0.30f, 0.15f);
            Bend(0.03f, 6.0f);
            AddRays(30, 0.0f, 0.0f, 0.36f, 1.45f, 0.0f, FULL_TURN * 0.5f, 0.075f);
            Bend(0.0f, 0.0f);
            AddDrops(26, 0.0f, 0.0f, 0.6f, 1.55f, 0.0f, FULL_TURN, 0.022f, 0.07f);
            break;
        case SHAPE_CROWN:
            Bend(0.22f, 4.5f);
            AddLump(0.0f, 0.0f, 0.62f, 0.1f);
            AddLump(0.24f, 0.16f, 0.46f, 0.2f);
            Bend(0.08f, 6.0f);
            for (i = 0; i < 24; i++) {
                f32 at = angle + (((i + Next(-0.9f, 0.9f)) * FULL_TURN) / 24.0f);

                // Longer towards one side
                AddRay(0.06f, 0.04f, at, 0.5f, 0.74f + NextSize(0.0f, 0.36f) + (MAX(Math_CosF(at - angle), 0.0f) * Next(0.0f, 0.34f)), Next(0.05f, 0.10f));
            }
            Bend(0.0f, 0.0f);
            AddDrops(22, 0.0f, 0.0f, 0.95f, 1.55f, angle, 4.5f, 0.022f, 0.07f);
            break;
        case SHAPE_SPRAY:
            Bend(0.12f, 8.0f);
            for (i = 0; i < 5; i++) {
                AddLump(NextNear(0.5f), NextNear(0.5f), Next(0.08f, 0.19f), 0.06f);
            }
            Bend(0.0f, 0.0f);
            AddDrops(62, 0.0f, 0.0f, 0.15f, 1.55f, 0.0f, FULL_TURN, 0.024f, 0.12f);
            break;
        case SHAPE_ONE_SIDE:
            Bend(0.32f, 5.0f);
            AddStroke(-0.10f, -1.0f, 0.0f, -0.35f, 0.14f, 0.36f, 0.12f, false);
            AddStroke(0.0f, -0.4f, -0.34f, 0.05f, 0.24f, 0.10f, 0.12f, false);
            AddStroke(0.1f, -0.4f, 0.30f, 0.30f, 0.24f, 0.08f, 0.12f, false);
            Bend(0.03f, 6.0f);
            AddRays(26, 0.0f, -0.80f, 0.55f, 2.2f, 0.0f, 0.62f, 0.08f);
            AddRays(6, 0.0f, -0.55f, 0.25f, 0.6f, FULL_TURN * 0.5f, 1.8f, 0.05f);
            Bend(0.0f, 0.0f);
            AddDrops(30, 0.0f, -0.80f, 0.7f, 2.3f, 0.0f, 1.0f, 0.022f, 0.08f);
            AddDrops(5, 0.0f, -0.80f, 0.45f, 0.75f, FULL_TURN * 0.5f, 1.4f, 0.022f, 0.05f);
            break;
        case SHAPE_CAST_OFF:
            // From something that was swung: a loose row, nearly straight, with the drops getting longer along the way
            for (y = -1.4f; y < 1.4f; y += Next(0.03f, 0.15f)) {
                f32 way = (y + 1.4f) / 2.8f;
                f32 width = NextSize(0.026f, 0.15f) * (1.1f - (way * 0.5f));

                x = (y * y * 0.10f) - 0.1f + NextNear(0.16f + (way * 0.12f));
                AddStroke(x, y, x + Next(-0.02f, 0.03f), y + (width * Next(0.5f, 1.0f + (way * 4.0f))), width, width * 0.45f, 0.04f, false);
            }
            Roughen(0.03f, 14.0f);
            break;
        case SHAPE_CLOTS:
            Bend(0.20f, 7.0f);
            x = Next(-0.3f, 0.3f);
            y = Next(-0.3f, 0.3f);
            for (i = 0; i < 9; i++) {
                f32 nextX = NextNear(1.35f);
                f32 nextY = NextNear(1.35f);

                AddLump(x, y, Next(0.10f, 0.30f), 0.08f);
                if ((i < 7) && ((SQ(nextX - x) + SQ(nextY - y)) < 0.5f)) {
                    AddStroke(x, y, nextX, nextY, Next(0.08f, 0.14f), Next(0.07f, 0.11f), 0.09f, false);
                }
                x = nextX;
                y = nextY;
            }
            Bend(0.0f, 0.0f);
            AddDrops(22, 0.0f, 0.0f, 0.5f, 1.5f, 0.0f, FULL_TURN, 0.022f, 0.08f);
            break;
        case SHAPE_COMET:
            AddStroke(0.0f, -0.55f, 0.0f, 0.15f, 0.42f, 0.20f, 0.05f, false);
            AddStroke(0.0f, 0.1f, 0.0f, 0.55f, 0.19f, 0.05f, 0.05f, false);
            Roughen(0.10f, 9.0f);
            AddStroke(0.02f, 0.80f, 0.02f, 0.88f, 0.05f, 0.08f, 0.02f, false);
            AddStroke(-0.03f, 1.12f, -0.03f, 1.16f, 0.03f, 0.05f, 0.02f, false);
            AddDrops(9, 0.0f, -0.6f, 0.8f, 1.9f, 0.0f, 0.5f, 0.03f, 0.08f);
            break;
        case SHAPE_WALL_BURST:
            Bend(0.16f, 6.0f);
            AddLump(0.0f, -0.62f, 0.34f, 0.12f);
            AddLump(0.16f, -0.50f, 0.24f, 0.12f);
            Bend(0.05f, 6.0f);
            AddRays(24, 0.0f, -0.62f, 0.34f, 1.05f, 0.0f, FULL_TURN * 0.5f, 0.07f);
            Bend(0.03f, 5.0f);
            AddRun(-0.20f, -0.5f, 0.55f, 0.045f);
            AddRun(0.02f, -0.5f, 1.45f, 0.06f);
            AddRun(0.24f, -0.4f, 0.95f, 0.045f);
            Bend(0.0f, 0.0f);
            AddDrops(20, 0.0f, -0.62f, 0.5f, 1.3f, 0.0f, FULL_TURN, 0.022f, 0.06f);
            break;
        case SHAPE_WALL_CURTAIN:
            Bend(0.28f, 5.0f);
            for (i = 0; i < 9; i++) {
                AddLump(-1.05f + (i * 0.26f), -0.88f + NextNear(0.32f), Next(0.10f, 0.32f), 0.12f);
            }
            Bend(0.04f, 5.0f);
            for (i = 0; i < 16; i++) {
                AddRun(-1.05f + (i * 0.14f) + Next(-0.06f, 0.06f), -0.85f, -0.6f + NextSize(0.0f, 2.0f), Next(0.024f, 0.055f));
            }
            Bend(0.0f, 0.0f);
            AddDrops(22, 0.0f, -0.4f, 0.75f, 1.5f, FULL_TURN * 0.5f, 2.6f, 0.022f, 0.07f);
            break;
        case SHAPE_WALL_SPRAY:
            for (i = 0; i < 46; i++) {
                f32 out = Next(0.0f, 1.0f) * 1.05f;
                f32 width = NextSize(0.024f, 0.13f);

                angle = Next(0.0f, FULL_TURN);
                x = Math_SinF(angle) * out * 1.25f;
                y = (Math_CosF(angle) * out * 0.75f) - 0.55f;
                if (MAX(fabsf(x), fabsf(y)) + width > SHAPE_LIMIT) {
                    continue;
                }
                AddLump(x, y, width, 0.03f);
                if (width > 0.055f) {
                    AddRun(x, y, y + (width * Next(4.0f, 14.0f)), width * 0.45f);
                }
            }
            break;
        case SHAPE_RANDOM_PUDDLE: {
            f32 size = Next(0.36f, 0.62f);
            s32 arms = (s32)Next(-2.0f, 5.0f);

            MakePuddle((s32)Next(3.0f, 7.9f), Next(0.75f, 1.20f) - (size * 0.6f), size, Next(0.05f, 0.14f));
            Bend(Next(0.15f, 0.45f), Next(3.0f, 5.0f));
            for (i = 0; i < arms; i++) {
                f32 end = Next(0.7f, 1.15f);

                angle += Next(0.7f, 2.4f);
                AddStroke(Math_SinF(angle) * 0.3f, Math_CosF(angle) * 0.3f, Math_SinF(angle) * end, Math_CosF(angle) * end,
                          Next(0.16f, 0.26f), Next(0.12f, 0.20f), 0.14f, false);
            }
            if (Next(0.0f, 1.0f) < 0.25f) {
                count = (s32)Next(2.0f, 6.0f);
                for (i = 0; i < count; i++) {
                    f32 out = Next(0.3f, 0.8f);

                    angle += Next(0.8f, 2.0f);
                    AddStroke(Math_SinF(angle) * out, Math_CosF(angle) * out, Math_SinF(angle + 0.3f) * out, Math_CosF(angle + 0.3f) * out,
                              Next(0.03f, 0.08f), Next(0.02f, 0.05f), 0.03f, true);
                }
            }
            Bend(0.05f, 6.0f);
            if (Next(0.0f, 1.0f) < 0.5f) {
                AddRays((s32)Next(4.0f, 14.0f), 0.0f, 0.0f, size + 0.15f, Next(1.0f, 1.4f), angle, Next(0.5f, 3.1f), 0.07f);
            }
            Bend(0.0f, 0.0f);
            AddDrops((s32)Next(3.0f, 26.0f), 0.0f, 0.0f, 0.8f, 1.55f, angle, Next(1.5f, FULL_TURN), 0.022f, Next(0.05f, 0.10f));
            break;
        }
        case SHAPE_RANDOM_SPLASH: {
            // From something that fell straight down to something that was thrown to one side
            f32 aimed = MAX(Next(-0.6f, 1.0f), 0.0f);
            f32 core = Next(0.20f, 0.56f) * (1.0f - (aimed * 0.30f));
            f32 spread = FULL_TURN * 0.5f * (1.0f - (aimed * 0.78f));
            f32 back = aimed * 0.8f;
            f32 longest = MIN(1.45f + back, core + Next(0.35f, 1.6f + back));

            angle = Next(-0.2f, 0.2f);
            Bend(Next(0.10f, 0.26f), Next(4.0f, 7.0f));
            AddLump(0.0f, -back, core, 0.1f);
            count = (s32)Next(0.0f, 5.0f);
            for (i = 0; i < count; i++) {
                AddLump(NextNear(core * 1.6f), NextNear(core * 1.6f) - back, core * Next(0.3f, 0.75f), 0.12f);
            }
            Bend(0.03f, 6.0f);
            AddRays((s32)Next(8.0f, 34.0f), 0.0f, -back, core, longest, angle, spread, Next(0.05f, 0.09f));
            Bend(0.0f, 0.0f);
            AddDrops((s32)Next(12.0f, 56.0f), 0.0f, -back, core + 0.05f, 1.55f + back, angle, spread * 1.5f, 0.022f, Next(0.05f, 0.13f));
            break;
        }
        case SHAPE_RANDOM_STREAK: {
            // Always fat and straight: long thin ones look like worms.
            f32 width = Next(0.32f, 0.54f);
            f32 end = Next(-0.35f, 0.65f);

            AddStroke(0.0f, -0.55f, Next(-0.06f, 0.06f), end, width, MAX(width * (0.75f - (0.45f * (end + 0.35f))), 0.09f), 0.06f, false);
            if (Next(0.0f, 1.0f) < 0.4f) {
                AddLump(NextNear(0.5f), Next(-0.8f, -0.2f), width * Next(0.4f, 0.7f), 0.12f);
            }
            Roughen(Next(0.08f, 0.18f), 8.0f);
            // What broke off in front of it, smaller and smaller
            y = end + width + Next(0.0f, 0.12f);
            for (i = 0; (i < 3) && (y < 1.4f); i++) {
                f32 size = Next(0.05f, 0.13f) / (1.0f + (i * 0.5f));

                AddStroke(NextNear(0.12f), y, NextNear(0.12f), y + (size * 0.8f), size * 0.7f, size, 0.02f, false);
                y += (size * 2.0f) + Next(0.08f, 0.22f);
            }
            AddDrops((s32)Next(3.0f, 16.0f), 0.0f, -0.6f, width + 0.35f, 2.0f, 0.0f, Next(0.4f, 1.1f), 0.028f, Next(0.06f, 0.11f));
            break;
        }
        case SHAPE_RANDOM_WALL: {
            f32 core = Next(0.12f, 0.46f);
            f32 wide = Next(0.0f, 1.0f) * Next(0.0f, 1.0f) * 0.9f;
            f32 high = -Next(0.45f, 0.85f);

            Bend(Next(0.10f, 0.22f), Next(4.0f, 7.0f));
            AddStroke(-wide, high + Next(-0.1f, 0.1f), wide, high, core * 0.8f, core, 0.1f, false);
            AddLump(NextNear(0.4f), high + NextNear(0.3f), core * Next(0.4f, 0.9f), 0.14f);
            Bend(0.05f, 6.0f);
            AddRays((s32)Next(5.0f, 26.0f), 0.0f, high, core + (wide * 0.5f), core + Next(0.3f, 0.9f), 0.0f, FULL_TURN * 0.5f, 0.065f);
            Bend(0.03f, 5.0f);
            count = (s32)Next(2.0f, 6.0f + (wide * 9.0f));
            for (i = 0; i < count; i++) {
                AddRun(Next(-1.0f, 1.0f) * (wide + (core * 0.8f)), high, high + core + NextSize(0.1f, 1.9f), Next(0.026f, 0.062f));
            }
            Bend(0.0f, 0.0f);
            count = (s32)Next(8.0f, 40.0f);
            for (i = 0; i < count; i++) {
                f32 out = core + Next(0.05f, 1.0f);
                f32 width = NextSize(0.022f, 0.09f);

                angle = Next(0.0f, FULL_TURN);
                x = Math_SinF(angle) * (out + wide);
                y = high + (Math_CosF(angle) * out * 0.9f);
                if (MAX(fabsf(x), fabsf(y)) + width > SHAPE_LIMIT) {
                    continue;
                }
                AddLump(x, y, width, 0.03f);
                if (width > 0.055f) {
                    AddRun(x, y, y + (width * Next(3.0f, 11.0f)), width * 0.45f);
                }
            }
            break;
        }
        default:
            break;
    }
}

#endif
