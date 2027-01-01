#include "folk_faces.h"
#include "texture_noise.h"

// The faces of the two market women had only 8 by 16 points, too few to make them any sharper. These have 32 by 64.
// All positions are in points of the old pictures, so that they fit on the model in the same way.

static void Mix(f32* color, f32 r, f32 g, f32 b, f32 amount) {
    color[0] += (r - color[0]) * amount;
    color[1] += (g - color[1]) * amount;
    color[2] += (b - color[2]) * amount;
}

// 1 inside, where dist is negative
static f32 Edge(f32 dist, f32 softness) {
    return CLAMP(0.5f - (dist / (2.0f * softness)), 0.0f, 1.0f);
}

static f32 Soft(f32 x, f32 y, f32 radiusX, f32 radiusY) {
    f32 inside = 1.0f - (SQ(x) / SQ(radiusX)) - (SQ(y) / SQ(radiusY));

    return (inside > 0.0f) ? SQ(inside) : 0.0f;
}

static f32 Noise(f32 x, f32 y, s32 seed) {
    return Texture_Noise(x + 16.0f, y + 16.0f, 64, 64, seed);
}

static void Shade(FaceColors* colors, f32* color, f32 amount) {
    Mix(color, (colors->skin[0] * 0.25f) + 0.465f, (colors->skin[1] * 0.25f) + 0.27f, (colors->skin[2] * 0.25f) + 0.18f, amount);
}

static void PaintHair(FaceColors* colors, f32 along, f32 across, f32* color, f32 amount) {
    f32 strand = Noise(along * 0.35f, across * 5.5f, 5);
    f32 lock = Noise(along * 0.2f, across * 1.6f, 6);
    f32 light = MIN(0.60f + (0.34f * strand) + (0.28f * lock), 1.05f);
    f32 hair[3];

    hair[0] = colors->hair[0] * light;
    hair[1] = colors->hair[1] * light;
    hair[2] = colors->hair[2] * light;
    Mix(hair, colors->shine[0], colors->shine[1], colors->shine[2],
        0.30f * CLAMP(((lock + strand) * 1.56f) - 1.61f, 0.0f, 1.0f) *
            CLAMP((Noise(along * 0.9f, across * 0.7f, 7) * 1.6f) - 0.2f, 0.0f, 1.0f));
    Mix(color, hair[0], hair[1], hair[2], amount);
}

static void PaintEye(f32 x, f32 y, f32* color) {
    f32 side = (x - 4.15f) / 2.05f;
    f32 open = 1.0f - SQ(side);
    f32 tilt = (x - 4.15f) * -0.09f; // The outer corner is a little higher.
    f32 top = 8.35f + tilt;
    f32 bottom = 8.55f + tilt;
    f32 lash;

    if (open > 0.0f) {
        f32 root = sqrtf(open);

        top -= 1.12f * root * sqrtf(root);
        bottom += 0.72f * open;
    }
    if (open > -0.25f) {
        Mix(color, 0.48f, 0.27f, 0.47f, 0.62f * MAX(1.0f - (SQ(SQ(side)) * 0.6f), 0.0f) * Edge(top - 1.0f - y, 0.55f) *
                                            Edge(y - top - 0.1f, 0.2f));
    }
    if (open > 0.0f) {
        f32 inside = Edge(top - y, 0.10f) * Edge(y - bottom, 0.10f);
        f32 dist = sqrtf(SQ(x - 4.05f) + SQ(y - 8.35f));
        f32 low = CLAMP((y - 8.0f) * 0.75f, 0.0f, 1.0f) * 0.75f;
        f32 eye[3] = { 0.97f, 0.96f, 0.95f };
        f32 iris[3] = { 0.18f, 0.13f, 0.62f };

        Mix(eye, 0.66f, 0.66f, 0.78f, Edge(y - top - 0.55f, 0.35f));
        Mix(iris, 0.62f, 0.60f, 1.0f, low);
        Mix(iris, 0.07f, 0.05f, 0.22f, Edge(0.78f - dist, 0.16f));
        Mix(eye, iris[0], iris[1], iris[2], Edge(dist - 0.98f, 0.10f));
        Mix(eye, 0.03f, 0.02f, 0.08f, Edge(dist - 0.42f, 0.12f));
        Mix(eye, 1.0f, 1.0f, 1.0f, Edge(sqrtf(SQ(x - 3.72f) + SQ(y - 7.92f)) - 0.2f, 0.12f));
        Mix(color, eye[0], eye[1], eye[2], inside);
    }
    if ((x > 1.95f) && (x < 6.85f)) {
        // Gets thicker to the outside and ends in a point
        lash = top - (MAX(x - 6.0f, 0.0f) * 0.55f);
        Mix(color, 0.10f, 0.05f, 0.07f,
            Edge(fabsf(y - lash) - (0.10f + (0.20f * CLAMP((x - 2.05f) / 4.5f, 0.0f, 1.0f))), 0.12f) *
                CLAMP((6.85f - x) * 3.0f, 0.0f, 1.0f) * CLAMP((x - 1.95f) * 4.0f, 0.0f, 1.0f));
        if (open > 0.05f) {
            Mix(color, 0.40f, 0.20f, 0.20f, 0.6f * Edge(fabsf(y - bottom) - 0.05f, 0.12f));
        }
    }
}

static void PaintBrow(FaceColors* colors, f32 x, f32 y, f32* color) {
    f32 along = (x - 2.2f) / 4.9f;
    f32 middle;
    f32 width;

    if ((along < -0.05f) || (along > 1.05f)) {
        return;
    }
    middle = 5.95f - (1.15f * Math_SinS((s16)(MAX(along, 0.0f) * 22787.0f)));
    width = 0.27f * (1.0f - (along * 0.72f)) * CLAMP((along * 7.0f) + 0.4f, 0.0f, 1.0f);
    Mix(color, colors->brow[0], colors->brow[1], colors->brow[2],
        0.92f * Edge(fabsf(y - middle) - width, 0.13f) * (0.82f + (0.18f * Noise(x * 7.0f, y * 3.0f, 3))));
}

// Almost the same everywhere in the middle, since the part below the nose only shows the first column.
static void PaintMouth(FaceColors* colors, f32 x, f32 y, f32* color) {
    f32 along = CLAMP((x - 1.45f) / 2.1f, 0.0f, 1.0f);
    f32 middle = 13.62f - (colors->smile * SQ(along));
    f32 top = middle - (0.66f * (1.0f - SQ(along)));
    f32 bottom = middle + (0.86f * (1.0f - (SQ(along) * (0.6f + (0.4f * along)))));
    f32 end = CLAMP(((3.55f - x) * 4.0f) + 0.3f, 0.0f, 1.0f);
    f32 lips[3] = { 0.74f, 0.10f, 0.11f };

    if (end > 0.0f) {
        Shade(colors, color, 0.5f * end * Soft(x, y - bottom - 0.1f, 3.2f, 0.6f));
        Mix(lips, 0.93f, 0.24f, 0.22f, CLAMP((y - middle + 0.1f) * 1.5f, 0.0f, 1.0f));
        Mix(lips, 1.0f, 0.66f, 0.62f, 0.55f * Soft(x - 0.4f, y - middle - 0.42f, 1.3f, 0.22f));
        Mix(color, lips[0], lips[1], lips[2], Edge(top - y, 0.11f) * Edge(y - bottom, 0.11f) * end);
        Mix(color, 0.30f, 0.03f, 0.05f, 0.9f * Edge(fabsf(y - middle) - 0.05f, 0.11f) * end);
    }
    Shade(colors, color, 0.55f * Soft(x - 3.6f, y - middle, 0.4f, 0.35f));
}

static void PaintFace(FaceColors* colors, f32 x, f32 y, f32* color) {
    f32 out = x / 8.0f;
    f32 hairline = 0.75f + out + (2.9f * out * out * out) + (0.30f * (Noise(x * 2.3f, 0.5f, 8) - 0.5f));

    Mix(color, 0.96f, 0.62f, 0.50f, 0.42f * Soft(x - 5.4f, y - 11.3f, 2.3f, 2.0f)); // Cheek
    // Bridge of the nose, forehead
    Mix(color, 1.0f, 0.98f, 0.90f, (0.5f * Soft(x, y - 10.6f, 1.0f, 2.6f)) + (0.35f * Soft(x - 2.5f, y - 3.6f, 3.0f, 1.6f)));
    // Side of the nose, around the eyes, chin
    Shade(colors, color, (0.42f * Soft(x - 1.9f, y - 9.4f, 0.9f, 3.2f)) + (0.30f * Soft(x - 4.2f, y - 7.2f, 3.0f, 1.5f)) +
                             (0.34f * Soft(x, y - 15.1f, 2.6f, 0.7f)));
    PaintEye(x, y, color);
    PaintBrow(colors, x, y, color);
    PaintMouth(colors, x, y, color);
    // Combed to the side from the middle
    Shade(colors, color, 0.55f * Edge(y - hairline - 0.35f, 0.5f) * Edge(hairline - y, 0.3f));
    PaintHair(colors, (x * 0.55f) + (y * 0.9f), ((y - (hairline * 0.9f)) * 1.5f) + (x * 0.15f), color, Edge(y - hairline, 0.13f));
}

static void PaintHairline(FaceColors* colors, f32 x, f32 y, f32* color) {
    f32 dist = (y - 0.55f - (x * 1.12f) - (0.22f * (Noise(x * 1.9f, 1.5f, 11) - 0.5f))) * 0.68f;

    // The skin is at the bottom left.
    Shade(colors, color, 0.5f * Edge(dist - 0.9f, 0.7f) * Edge(-dist, 0.3f));
    PaintHair(colors, (x * 0.9f) + (y * 0.25f), (y * 1.25f) - (x * 0.35f), color, Edge(dist, 0.11f));
}

static void PaintStrands(FaceColors* colors, f32 x, f32 y, f32* color) {
    f32 strand = Texture_Noise(x * 6.0f, y * 0.5f, 48, 4, 12);
    f32 lock = Texture_Noise(x * 1.5f, y * 0.5f, 12, 4, 13);
    f32 light = 0.55f + (0.50f * strand) + (0.35f * lock);

    color[0] = colors->hair[0] * light;
    color[1] = colors->hair[1] * light;
    color[2] = colors->hair[2] * light;
    Mix(color, colors->shine[0], colors->shine[1], colors->shine[2], 0.22f * CLAMP(((lock + strand) * 2.0f) - 2.2f, 0.0f, 1.0f));
}

static void PaintHand(FaceColors* colors, f32 x, f32 y, f32* color) {
    if (x < 4.2f) {
        f32 side = (x - 2.0f) / 2.0f;
        f32 nail = MAX((fabsf(x - 2.0f) - 0.62f) * 0.9f, MAX(6.15f - y, y - 7.55f) + (SQ(side) * 1.2f));

        // Darker between the fingers, at the joints and where it starts
        Shade(colors, color, 0.62f * SQ(SQ(side)));
        Shade(colors, color, (0.34f * Soft(x - 2.0f, y - 3.5f, 1.6f, 0.42f)) + (0.22f * Soft(x - 2.0f, y - 4.1f, 1.4f, 0.3f)));
        Shade(colors, color, 0.45f * Edge(y - 0.5f, 0.6f));
        Mix(color, 1.0f, 0.97f, 0.90f, 0.25f * Soft(x - 2.0f, y - 2.0f, 1.0f, 1.4f));
        Shade(colors, color, 0.5f * Edge(nail - 0.16f, 0.14f));
        Mix(color, colors->shine[0], colors->shine[1], colors->shine[2], 0.92f * Edge(nail, 0.13f));
        Mix(color, 1.0f, 1.0f, 1.0f, 0.35f * Soft(x - 1.75f, y - 6.7f, 0.3f, 0.5f));
    } else {
        f32 finger = ((x - 5.05f) / 2.1f) * 4.0f;
        f32 valley = finger - (s32)(finger + 0.5f);

        // The knuckles, and the hollows between them
        Shade(colors, color, 0.30f * Edge(6.3f - y, 0.9f) * Soft(valley, 0.0f, 0.42f, 1.0f));
        Mix(color, 0.97f, 0.70f, 0.56f, 0.09f * Edge(6.7f - y, 0.6f));
        Shade(colors, color, 0.16f * Soft(x - 7.6f, y - 4.0f, 0.7f, 5.0f) + (0.16f * Soft(x - 4.6f, y - 4.0f, 0.7f, 5.0f)));
    }
}

void FolkFaces_Paint(PaintKind kind, FaceColors* colors, f32 x, f32 y, f32* color) {
    color[0] = colors->skin[0];
    color[1] = colors->skin[1];
    color[2] = colors->skin[2];
    if (kind == PAINT_FACE) {
        PaintFace(colors, x, y, color);
    } else if (kind == PAINT_HAND) {
        PaintHand(colors, x, y, color);
    } else if (kind == PAINT_HAIR) {
        PaintStrands(colors, x, y, color);
    } else {
        PaintHairline(colors, x, y, color);
    }
}
