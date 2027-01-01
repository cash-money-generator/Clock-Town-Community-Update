#include "base.h"
#include "rt64_extended_gbi.h"

// The dresses of the women from Ocarina of Time have four corners at the bottom, and nothing in them moves: they glide along
// like chess pieces. This makes a finer dress out of every one of them, with legs in it that take steps.

#define MAX_TRIANGLES 20
#define SPLIT 3 // Every triangle becomes SPLIT * SPLIT smaller ones
#define POINTS (((SPLIT + 1) * (SPLIT + 2)) / 2)
#define MAX_POINTS (MAX_TRIANGLES * POINTS)
#define HEAD_COMMANDS 32
#define BATCH 3 // So many triangles fit in the memory for corners at the same time.
#define MAX_BATCHES ((MAX_TRIANGLES + BATCH - 1) / BATCH)
#define MAX_DRESSES 12 // Those who are close enough to see it
#define DRESS_MTX_ID 0x4C7F0000
#define ROUNDNESS 0.45f // Of the finer dress. With 1 they would look like barrels.

typedef struct {
    Vec3f pos;
    Vec3f normal;
} DressPoint;

typedef struct {
    s16 objectId;
    u16 list;
    f32 length;
    f32 width;
    f32 middle; // Between the front and the back of it
    f32 depth;
    s16 pointCount; // 0 if it isn't made yet, -1 if that failed
    DressPoint points[MAX_POINTS];
    Vtx vertices[MAX_POINTS]; // The parts that stay the same
    Gfx material[HEAD_COMMANDS + 1];
    Gfx triangles[MAX_BATCHES][(BATCH * SPLIT * SPLIT) + 1];
} DressModel;

static DressModel sModels[] = {
    { OBJECT_CNE, 0x2300, 3927.0f, 1039.0f, 588.0f, 981.0f },
    { OBJECT_BOB, 0x4E28, 3350.0f, 1823.0f, 277.0f, 2008.0f },
};

// The previous ones may still be on their way to the screen.
static Vtx sVertices[2][MAX_DRESSES][MAX_POINTS];
static Gfx sCommands[2][MAX_DRESSES][10 + (MAX_BATCHES * 2)];
static s32 sUsed;
static u32 sFrame;

static void ReadPoint(Vtx* vertex, DressPoint* point) {
    point->pos.x = vertex->n.ob[0];
    point->pos.y = vertex->n.ob[1];
    point->pos.z = vertex->n.ob[2];
    point->normal.x = vertex->n.n[0] / 127.0f;
    point->normal.y = vertex->n.n[1] / 127.0f;
    point->normal.z = vertex->n.n[2] / 127.0f;
}

static void Normalize(Vec3f* v) {
    f32 length = sqrtf(SQ(v->x) + SQ(v->y) + SQ(v->z));

    if (length > 0.001f) {
        v->x /= length;
        v->y /= length;
        v->z /= length;
    }
}

// Where the surface would be if it only followed the corner
static void AddCorner(Vec3f* sum, Vec3f* flat, DressPoint* corner, f32 weight) {
    f32 out = ((flat->x - corner->pos.x) * corner->normal.x) + ((flat->y - corner->pos.y) * corner->normal.y) +
              ((flat->z - corner->pos.z) * corner->normal.z);

    sum->x += (flat->x - (corner->normal.x * out)) * weight;
    sum->y += (flat->y - (corner->normal.y * out)) * weight;
    sum->z += (flat->z - (corner->normal.z * out)) * weight;
}

static void SplitTriangle(DressModel* model, Vtx* a, Vtx* b, Vtx* c) {
    DressPoint corners[3];
    Vtx* vertices[3];
    s32 row;
    s32 i;

    vertices[0] = a;
    vertices[1] = b;
    vertices[2] = c;
    for (i = 0; i < 3; i++) {
        ReadPoint(vertices[i], &corners[i]);
    }
    for (row = 0; row <= SPLIT; row++) {
        for (i = 0; i <= row; i++) {
            DressPoint* point = &model->points[model->pointCount];
            Vtx* vertex = &model->vertices[model->pointCount++];
            f32 weights[3];
            Vec3f flat = { 0.0f, 0.0f, 0.0f };
            Vec3f round = { 0.0f, 0.0f, 0.0f };
            f32 texture = 0.0f;
            f32 t = 0.0f;
            f32 s;
            s32 j;

            weights[0] = (f32)(SPLIT - row) / SPLIT;
            weights[1] = (f32)(row - i) / SPLIT;
            weights[2] = (f32)i / SPLIT;
            point->normal = flat;
            for (j = 0; j < 3; j++) {
                flat.x += corners[j].pos.x * weights[j];
                flat.y += corners[j].pos.y * weights[j];
                flat.z += corners[j].pos.z * weights[j];
                point->normal.x += corners[j].normal.x * weights[j];
                point->normal.y += corners[j].normal.y * weights[j];
                point->normal.z += corners[j].normal.z * weights[j];
                texture += vertices[j]->n.tc[0] * weights[j];
                t += vertices[j]->n.tc[1] * weights[j];
            }
            for (j = 0; j < 3; j++) {
                AddCorner(&round, &flat, &corners[j], weights[j]);
            }
            Normalize(&point->normal);
            point->pos.x = flat.x; // The bottom stays level.
            // Not at the waist, where it has to meet the rest of the dress.
            s = ROUNDNESS * CLAMP((flat.x - 800.0f) / 1500.0f, 0.0f, 1.0f);
            point->pos.y = LERPIMP(flat.y, round.y, s);
            point->pos.z = LERPIMP(flat.z, round.z, s);
            vertex->n = a->n;
            vertex->n.tc[0] = (s16)texture;
            vertex->n.tc[1] = (s16)t;
        }
    }
}

static s32 GetPointIndex(s32 row, s32 i) {
    return ((row * (row + 1)) / 2) + i;
}

// Has the same material as the original, but other corners.
static void MakeModel(DressModel* model, u8* object) {
    Gfx* from = (Gfx*)&object[model->list];
    Gfx* gfx = model->material;
    Vtx* source = NULL;
    s32 triangles = 0;
    s32 batch = 0;
    s32 i;

    model->pointCount = -1;
    for (i = 0; (from->words.w0 >> 24) != G_VTX; i++, from++) {
        if ((i >= HEAD_COMMANDS) || ((from->words.w0 >> 24) == G_ENDDL)) {
            return;
        }
        *gfx++ = *from;
    }
    gSPEndDisplayList(gfx++);
    source = (Vtx*)&object[from->words.w1 & 0xFFFFFF];
    model->pointCount = 0;
    for (from++; (from->words.w0 >> 24) != G_ENDDL; from++) {
        u32 code = from->words.w0 >> 24;
        s32 half;

        for (half = 0; half < ((code == G_TRI2) ? 2 : (code == G_TRI1) ? 1 : 0); half++) {
            u32 word = (half == 0) ? from->words.w0 : from->words.w1;
            s32 row;

            if (triangles >= MAX_TRIANGLES) {
                break;
            }
            SplitTriangle(model, &source[((word >> 16) & 0xFF) / 2], &source[((word >> 8) & 0xFF) / 2], &source[(word & 0xFF) / 2]);
            batch = triangles % BATCH;
            if (batch == 0) {
                gfx = model->triangles[triangles / BATCH];
            }
            triangles++;
            for (row = 0; row < SPLIT; row++) {
                for (i = 0; i <= row; i++) {
                    s32 first = batch * POINTS;
                    s32 top = first + GetPointIndex(row, i);
                    s32 left = first + GetPointIndex(row + 1, i);

                    gSP1Triangle(gfx++, top, left, left + 1, 0);
                    if (i < row) {
                        gSP1Triangle(gfx++, top, left + 1, top + 1, 0);
                    }
                }
            }
            gSPEndDisplayList(gfx); // Until the next one
        }
    }
}

// How far the cloth is pushed forwards by the legs in it
static f32 GetPush(DressModel* model, f32 x, f32 y, f32 z, f32 legs) {
    f32 down = CLAMP(x / model->length, 0.0f, 1.0f);
    f32 side = z / model->width;
    f32 push = legs * (side / (0.35f + fabsf(side))) * 1.35f;
    f32 front = CLAMP(0.5f + ((y - model->middle) / (2.0f * model->depth)), 0.0f, 1.0f);

    // The front only follows the leg that is ahead, and the back the one that stays behind.
    push *= 0.35f + (0.65f * ((push > 0.0f) ? front : (1.0f - front)));
    return push * down * (0.6f + (0.4f * down));
}

// The dress at this moment, or NULL if the original one will do.
Gfx* FolkDress_Make(PlayState* play, s16 objectId, u8* object, s32 id, s16 step, f32 stride, f32 shift) {
    DressModel* model = &sModels[0];
    s32 side = play->gameplayFrames & 1;
    Vtx* vertices;
    Gfx* gfx;
    f32 legs = Math_CosS(step) * stride;
    f32 swish = Math_SinS(step) * stride * 0.16f;
    s32 i;

    while (model->objectId != objectId) {
        if (++model >= &sModels[ARRAY_COUNT(sModels)]) {
            return NULL;
        }
    }
    if (model->pointCount == 0) {
        MakeModel(model, object);
    }
    if (sFrame != play->gameplayFrames) {
        sFrame = play->gameplayFrames;
        sUsed = 0;
    }
    if ((model->pointCount <= 0) || (sUsed >= MAX_DRESSES)) {
        return NULL;
    }
    vertices = sVertices[side][sUsed];
    gfx = sCommands[side][sUsed];
    sUsed++;

    for (i = 0; i < model->pointCount; i++) {
        DressPoint* point = &model->points[i];
        Vtx* vertex = &vertices[i];
        f32 x = point->pos.x;
        f32 y = point->pos.y;
        f32 z = point->pos.z;
        f32 down = CLAMP(x / model->length, 0.0f, 1.0f);
        f32 push = GetPush(model, x, y, z, legs);
        Vec3f normal = point->normal;

        *vertex = model->vertices[i];
        vertex->n.ob[0] = (s16)x;
        vertex->n.ob[1] = (s16)(y + push);
        vertex->n.ob[2] = (s16)(z + (((swish * down) - shift) * down));
        // The light shows where the legs are.
        normal.x -= point->normal.y * ((GetPush(model, x + 200.0f, y, z, legs) - push) / 200.0f);
        normal.z -= point->normal.y * ((GetPush(model, x, y, z + 200.0f, legs) - GetPush(model, x, y, z - 200.0f, legs)) / 400.0f);
        Normalize(&normal);
        vertex->n.n[0] = (s8)(normal.x * 120.0f);
        vertex->n.n[1] = (s8)(normal.y * 120.0f);
        vertex->n.n[2] = (s8)(normal.z * 120.0f);
    }

    // It changes 20 times a second. This lets the renderer fill in what is between that.
    {
        Gfx* start = gfx;

        gEXMatrixGroupSimple(gfx++, DRESS_MTX_ID + id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE,
                             G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP,
                             G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
        gSPMatrix(gfx++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_MODELVIEW);
        gSPDisplayList(gfx++, model->material);
        for (i = 0; i < model->pointCount; i += BATCH * POINTS) {
            gSPVertex(gfx++, &vertices[i], MIN(model->pointCount - i, BATCH * POINTS), 0);
            gSPDisplayList(gfx++, model->triangles[i / (BATCH * POINTS)]);
        }
        gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
        gSPEndDisplayList(gfx++);
        return start;
    }
}
