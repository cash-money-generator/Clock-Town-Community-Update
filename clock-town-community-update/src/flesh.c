#include "flesh.h"
#include "rt64_extended_gbi.h"

// The inside of people.
//
// To cut someone from top to bottom, what the game has just drawn of them is read again: every triangle, with the matrices,
// textures and colors it was drawn with. The triangles are divided over two new models along the blade, those in between are
// cut in two, and the outline of the cut is filled in with flesh. That works for anyone, whatever they are made of.
//
// Limbs come off at a joint instead. Those only need something to close the wound with.

#define MAX_CUTS 8
#define HALF_VERTS 1500
#define HALF_COMMANDS 2600
#define CAP_VERTS 2000
#define CAP_COMMANDS 1200
#define MAX_SEGMENTS 360
#define MAX_OUTLINE 40
#define LIFT_STEPS 16
#define CUT_SCALE 32.0f // Positions in a model are whole numbers
#define CUT_MTX_ID 0x00F1E500U
#define TEX_SIZE 32
#define TEX_UNITS 13.0f // How large the texture is
#define SLOTS 64
#define MAX_BATCH 32

typedef struct {
    Vec3f pos;
    f32 tc[2];
    f32 cn[4]; // A normal or a color
    s16 part;  // Which matrix it was placed with
    u8 isLit;
    u8 isUsed;
} Corner;

typedef struct {
    Vtx vtx[HALF_VERTS];
    Gfx gfx[HALF_COMMANDS];
    s32 vtxCount;
    s32 gfxCount;
    s32 batchStart;
    s32 triCount;
    s8 slots[SLOTS]; // Where a corner is in this batch, or -1
    u8 tris[MAX_BATCH * 2][3];
} Half;

typedef struct {
    Actor* actor; // NULL if it isn't used
    u32 age;
    Half halves[2];
    Vtx capVtx[CAP_VERTS];
    Gfx capGfx[CAP_COMMANDS];
    f32 lift[2][LIFT_STEPS + 1]; // How far it has to be raised to lie on the floor, for every angle
} Cut;

typedef struct {
    Vec3f pos[2];
    s16 part;
    s16 otherPart; // If it goes from one part of the body to the next, or -1
    u8 isBridge;   // The same, but this stays when the two are joined
} Segment;

typedef enum { READ_MEASURE, READ_CUT } ReadMode;

static Cut sCuts[MAX_CUTS];
static u32 sAge;
static u16 sTex[TEX_SIZE * TEX_SIZE] __attribute__((aligned(8)));
static s32 sHasTex;

// While reading
static ReadMode sMode;
static Corner sCorners[SLOTS];
static u32 sSegmentBase[16];
static f32 sMtx[4][4];
static f32 sMtxStack[8][4][4];
static s32 sMtxDepth;
static s32 sHasMtx;
static s32 sPart;
static u32 sGeometryMode;
static s32 sFailed;
static s32 sCommandsLeft;
static Cut* sCut;
static Vec3f sOrigin;
static Vec3f sNormal; // Of the blade
static f32 sPlaneDist;
static Segment sSegments[MAX_SEGMENTS];
static s32 sSegmentCount;
static s32 sHeadPart;
static Vec3f sHeadPos;
static Vec3f sJoint;
static Vec3f sJointDir;
static f32 sJointLength;
static f32 sMeasured;
static s32 sMeasureCount;

FleshType Flesh_GetType(Actor* actor) {
    switch (actor->id) {
        case ACTOR_PLAYER:
            return (((Player*)actor)->transformation == PLAYER_FORM_DEKU) ? FLESH_WOOD : FLESH_MEAT;
        case ACTOR_EN_AKINDONUTS:
        case ACTOR_EN_DNO:
        case ACTOR_EN_DNP:
        case ACTOR_EN_DNQ:
        case ACTOR_EN_DNS:
        case ACTOR_EN_GUARD_NUTS:
        case ACTOR_EN_LIFT_NUTS:
        case ACTOR_EN_LOOK_NUTS:
        case ACTOR_EN_SCOPENUTS:
        case ACTOR_EN_SELLNUTS:
        case ACTOR_EN_HIDDEN_NUTS:
        case ACTOR_EN_KAKASI: // Close enough to straw
            return FLESH_WOOD;
        default:
            return FLESH_MEAT;
    }
}

static f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

// Light and dark fibres, which get their color from the model
void Flesh_Init(void) {
    static u8 sNoise[TEX_SIZE][TEX_SIZE];
    u32 seed = 0x2F6E2B1;
    s32 x;
    s32 y;

    if (sHasTex) {
        return;
    }
    sHasTex = true;
    for (y = 0; y < TEX_SIZE; y++) {
        for (x = 0; x < TEX_SIZE; x++) {
            seed = (seed * 1664525) + 1013904223;
            sNoise[y][x] = seed >> 24;
        }
    }
    for (y = 0; y < TEX_SIZE; y++) {
        for (x = 0; x < TEX_SIZE; x++) {
            // Long along one direction, and wet spots
            s32 fibre = (sNoise[y][x] + sNoise[(y + 1) % TEX_SIZE][x] + sNoise[(y + 2) % TEX_SIZE][x] +
                         sNoise[(y + 3) % TEX_SIZE][(x + 1) % TEX_SIZE]) / 4;
            s32 blot = (sNoise[(y / 4) % TEX_SIZE][(x / 4) % TEX_SIZE] + sNoise[8 + ((y / 6) % 8)][8 + ((x / 6) % 8)]) / 2;
            s32 level = 215 + ((fibre - 128) * 2 / 5) + ((blot - 128) / 5);
            s32 value = CLAMP(level, 120, 255) >> 3;

            sTex[(y * TEX_SIZE) + x] = (value << 11) | (value << 6) | (value << 1) | 1;
        }
    }
}

static u8* ToPtr(u32 addr) {
    u32 base;

    if (addr >= 0x80000000U) {
        return (u8*)addr;
    }
    if ((addr >> 24) >= 16) {
        return NULL;
    }
    base = sSegmentBase[addr >> 24];
    return (base != 0) ? (u8*)(base + (addr & 0xFFFFFF)) : NULL;
}

static void SetSegment(s32 segment, u32 base) {
    sSegmentBase[segment & 15] = (base == 0) ? 0 : (base | 0x80000000U);
}

static void ReadMtx(const Mtx* mtx, s32 isLoad, s32 isPush) {
    f32 m[4][4];
    s32 i;
    s32 k;
    s32 n;

    if (isPush && (sMtxDepth < ARRAY_COUNT(sMtxStack))) {
        for (i = 0; i < 4; i++) {
            for (k = 0; k < 4; k++) {
                sMtxStack[sMtxDepth][i][k] = sMtx[i][k];
            }
        }
        sMtxDepth++;
    }
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 4; k++) {
            m[i][k] = (f32)(s16)mtx->intPart[i][k] + ((f32)(u16)mtx->fracPart[i][k] / 65536.0f);
        }
    }
    if (!isLoad && sHasMtx) {
        f32 result[4][4];

        for (i = 0; i < 4; i++) {
            for (k = 0; k < 4; k++) {
                result[i][k] = 0.0f;
                for (n = 0; n < 4; n++) {
                    result[i][k] += m[i][n] * sMtx[n][k];
                }
            }
        }
        for (i = 0; i < 4; i++) {
            for (k = 0; k < 4; k++) {
                m[i][k] = result[i][k];
            }
        }
    }
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 4; k++) {
            sMtx[i][k] = m[i][k];
        }
    }
    sHasMtx = true;
    sPart++;
    if ((sHeadPart < 0) && (fabsf(sMtx[3][0] - sHeadPos.x) < 0.3f) && (fabsf(sMtx[3][1] - sHeadPos.y) < 0.3f) &&
        (fabsf(sMtx[3][2] - sHeadPos.z) < 0.3f)) {
        sHeadPart = sPart;
    }
}

static void PopMtx(void) {
    s32 i;
    s32 k;

    if (sMtxDepth > 0) {
        sMtxDepth--;
        for (i = 0; i < 4; i++) {
            for (k = 0; k < 4; k++) {
                sMtx[i][k] = sMtxStack[sMtxDepth][i][k];
            }
        }
    }
}

static void LoadCorners(const Vtx* vtx, s32 first, s32 count) {
    s32 isJoint = (sMode == READ_MEASURE) && sHasMtx && (fabsf(sMtx[3][0] - sJoint.x) < 0.3f) &&
                  (fabsf(sMtx[3][1] - sJoint.y) < 0.3f) && (fabsf(sMtx[3][2] - sJoint.z) < 0.3f);
    s32 i;
    s32 k;

    for (i = 0; i < count; i++, vtx++) {
        Corner* corner;
        f32 x = vtx->v.ob[0];
        f32 y = vtx->v.ob[1];
        f32 z = vtx->v.ob[2];

        if (((first + i) < 0) || ((first + i) >= SLOTS)) {
            continue;
        }
        corner = &sCorners[first + i];
        corner->isUsed = true;
        corner->part = sPart;
        corner->pos.x = (x * sMtx[0][0]) + (y * sMtx[1][0]) + (z * sMtx[2][0]) + sMtx[3][0];
        corner->pos.y = (x * sMtx[0][1]) + (y * sMtx[1][1]) + (z * sMtx[2][1]) + sMtx[3][1];
        corner->pos.z = (x * sMtx[0][2]) + (y * sMtx[1][2]) + (z * sMtx[2][2]) + sMtx[3][2];
        if (isJoint) {
            Vec3f to = corner->pos;
            f32 along;

            to.x -= sJoint.x;
            to.y -= sJoint.y;
            to.z -= sJoint.z;
            along = Dot(&to, &sJointDir);
            if ((along > (sJointLength * -0.15f)) && (along < (sJointLength * 0.4f))) {
                sMeasured += sqrtf(MAX(Dot(&to, &to) - SQ(along), 0.0f));
                sMeasureCount++;
            }
        }
        if (sMode != READ_CUT) {
            continue;
        }
        sCut->halves[0].slots[first + i] = sCut->halves[1].slots[first + i] = -1;
        corner->tc[0] = vtx->v.tc[0];
        corner->tc[1] = vtx->v.tc[1];
        corner->cn[3] = vtx->v.cn[3];
        corner->isLit = (sGeometryMode & G_LIGHTING) != 0;
        if (corner->isLit) {
            f32 n[3];
            f32 length = 0.0f;

            for (k = 0; k < 3; k++) {
                n[k] = ((f32)vtx->n.n[0] * sMtx[0][k]) + ((f32)vtx->n.n[1] * sMtx[1][k]) + ((f32)vtx->n.n[2] * sMtx[2][k]);
                length += SQ(n[k]);
            }
            length = (length > 0.0000001f) ? (126.0f / sqrtf(length)) : 0.0f;
            for (k = 0; k < 3; k++) {
                corner->cn[k] = n[k] * length;
            }
        } else {
            for (k = 0; k < 3; k++) {
                corner->cn[k] = vtx->v.cn[k];
            }
        }
    }
}

// Writes what has been collected.
static void Flush(Half* half) {
    s32 count = half->vtxCount - half->batchStart;
    s32 i;

    if (half->triCount > 0) {
        if ((half->gfxCount + 3 + half->triCount) >= HALF_COMMANDS) {
            sFailed = true;
            return;
        }
        gSPVertex(&half->gfx[half->gfxCount++], &half->vtx[half->batchStart], count, 0);
        for (i = 0; (i + 1) < half->triCount; i += 2) {
            u8* a = half->tris[i];
            u8* b = half->tris[i + 1];

            gSP2Triangles(&half->gfx[half->gfxCount++], a[0], a[1], a[2], 0, b[0], b[1], b[2], 0);
        }
        if (i < half->triCount) {
            u8* a = half->tris[i];

            gSP1Triangle(&half->gfx[half->gfxCount++], a[0], a[1], a[2], 0);
        }
    }
    half->batchStart = half->vtxCount;
    half->triCount = 0;
    for (i = 0; i < SLOTS; i++) {
        half->slots[i] = -1;
    }
}

static s32 AddCorner(Half* half, const Corner* corner, s32 slot) {
    Vtx* vtx;
    s32 index;

    if ((slot >= 0) && (half->slots[slot] >= 0)) {
        return half->slots[slot];
    }
    if (half->vtxCount >= HALF_VERTS) {
        sFailed = true;
        return 0;
    }
    index = half->vtxCount - half->batchStart;
    vtx = &half->vtx[half->vtxCount++];
    vtx->v.ob[0] = (s16)CLAMP((corner->pos.x - sOrigin.x) * CUT_SCALE, -32000.0f, 32000.0f);
    vtx->v.ob[1] = (s16)CLAMP((corner->pos.y - sOrigin.y) * CUT_SCALE, -32000.0f, 32000.0f);
    vtx->v.ob[2] = (s16)CLAMP((corner->pos.z - sOrigin.z) * CUT_SCALE, -32000.0f, 32000.0f);
    vtx->v.flag = 0;
    vtx->v.tc[0] = (s16)CLAMP(corner->tc[0], -32768.0f, 32767.0f);
    vtx->v.tc[1] = (s16)CLAMP(corner->tc[1], -32768.0f, 32767.0f);
    vtx->v.cn[0] = (u8)(s32)corner->cn[0];
    vtx->v.cn[1] = (u8)(s32)corner->cn[1];
    vtx->v.cn[2] = (u8)(s32)corner->cn[2];
    vtx->v.cn[3] = (u8)(s32)corner->cn[3];
    if (slot >= 0) {
        half->slots[slot] = index;
    }
    return index;
}

// Up to four corners, in order
static void AddPolygon(Half* half, const Corner** corners, const s32* slots, s32 count) {
    s32 indices[4];
    s32 i;

    if (count < 3) {
        return;
    }
    if (((half->vtxCount - half->batchStart + count) > MAX_BATCH) || ((half->triCount + 2) > ARRAY_COUNT(half->tris))) {
        Flush(half);
    }
    for (i = 0; i < count; i++) {
        indices[i] = AddCorner(half, corners[i], slots[i]);
    }
    for (i = 2; i < count; i++) {
        half->tris[half->triCount][0] = indices[0];
        half->tris[half->triCount][1] = indices[i - 1];
        half->tris[half->triCount][2] = indices[i];
        half->triCount++;
    }
}

static void Mix(const Corner* a, const Corner* b, f32 k, Corner* mixed) {
    s32 i;

    mixed->pos.x = a->pos.x + ((b->pos.x - a->pos.x) * k);
    mixed->pos.y = a->pos.y + ((b->pos.y - a->pos.y) * k);
    mixed->pos.z = a->pos.z + ((b->pos.z - a->pos.z) * k);
    for (i = 0; i < 2; i++) {
        mixed->tc[i] = a->tc[i] + ((b->tc[i] - a->tc[i]) * k);
    }
    for (i = 0; i < 4; i++) {
        mixed->cn[i] = a->cn[i] + ((b->cn[i] - a->cn[i]) * k);
    }
    mixed->part = a->part;
    mixed->isLit = a->isLit;
    mixed->isUsed = true;
}

static void CutTriangle(u32 word) {
    static Corner sMixed[3];
    const Corner* corners[3];
    const Corner* polygon[2][4];
    s32 polygonSlots[2][4];
    s32 counts[2] = { 0, 0 };
    f32 dists[3];
    s32 slots[3];
    s32 above = 0;
    s32 below = 0;
    s32 mixedCount = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        slots[i] = (((word >> (16 - (i * 8))) & 0xFF) / 2) % SLOTS;
        corners[i] = &sCorners[slots[i]];
        if (!corners[i]->isUsed) {
            return;
        }
        dists[i] = Dot(&corners[i]->pos, &sNormal) - sPlaneDist;
        if (fabsf(dists[i]) < 0.02f) {
            dists[i] = 0.0f;
        }
        above += dists[i] > 0.0f;
        below += dists[i] < 0.0f;
    }
    // A limb that has come off is shrunk to nothing.
    if ((fabsf(corners[0]->pos.x - corners[1]->pos.x) + fabsf(corners[0]->pos.y - corners[1]->pos.y) +
         fabsf(corners[0]->pos.z - corners[1]->pos.z) + fabsf(corners[0]->pos.x - corners[2]->pos.x) +
         fabsf(corners[0]->pos.y - corners[2]->pos.y) + fabsf(corners[0]->pos.z - corners[2]->pos.z)) < 0.05f) {
        return;
    }
    if ((above == 0) || (below == 0)) {
        AddPolygon(&sCut->halves[(above > 0) ? 0 : 1], corners, slots, 3);
        return;
    }
    for (i = 0; i < 3; i++) {
        s32 next = (i + 1) % 3;

        if (dists[i] >= 0.0f) {
            polygon[0][counts[0]] = corners[i];
            polygonSlots[0][counts[0]++] = slots[i];
        }
        if (dists[i] <= 0.0f) {
            polygon[1][counts[1]] = corners[i];
            polygonSlots[1][counts[1]++] = slots[i];
        }
        if ((dists[i] * dists[next]) < 0.0f) {
            Corner* mixed = &sMixed[mixedCount++];

            Mix(corners[i], corners[next], dists[i] / (dists[i] - dists[next]), mixed);
            polygon[0][counts[0]] = mixed;
            polygonSlots[0][counts[0]++] = -1;
            polygon[1][counts[1]] = mixed;
            polygonSlots[1][counts[1]++] = -1;
        }
    }
    AddPolygon(&sCut->halves[0], polygon[0], polygonSlots[0], counts[0]);
    AddPolygon(&sCut->halves[1], polygon[1], polygonSlots[1], counts[1]);

    if (sSegmentCount < MAX_SEGMENTS) {
        Segment* segment = &sSegments[sSegmentCount];
        s32 found = 0;

        for (i = 0; (i < 3) && (found < 2); i++) {
            if (dists[i] == 0.0f) {
                segment->pos[found++] = corners[i]->pos;
            }
        }
        for (i = 0; (i < mixedCount) && (found < 2); i++) {
            segment->pos[found++] = sMixed[i].pos;
        }
        if (found == 2) {
            segment->part = corners[0]->part;
            segment->otherPart = -1;
            for (i = 1; i < 3; i++) {
                if (corners[i]->part != segment->part) {
                    segment->otherPart = corners[i]->part;
                }
            }
            segment->isBridge = segment->otherPart >= 0;
            sSegmentCount++;
        }
    }
}

// Colors, textures and other settings are the same for both halves.
static void AddState(u32 w0, u32 w1) {
    s32 i;

    if (sMode != READ_CUT) {
        return;
    }
    for (i = 0; i < 2; i++) {
        Half* half = &sCut->halves[i];

        Flush(half);
        if ((half->gfxCount + 2) >= HALF_COMMANDS) {
            sFailed = true;
            return;
        }
        half->gfx[half->gfxCount].words.w0 = w0;
        half->gfx[half->gfxCount].words.w1 = w1;
        half->gfxCount++;
    }
}

static void ReadList(Gfx* gfx, Gfx* end, s32 depth) {
    u32 branch = 0;

    if ((gfx == NULL) || (depth > 10)) {
        return;
    }
    for (; (gfx != end) && !sFailed; gfx++) {
        u32 w0 = gfx->words.w0;
        u32 w1 = gfx->words.w1;

        if (--sCommandsLeft <= 0) {
            sFailed = true;
            return;
        }
        switch (w0 >> 24) {
            case G_ENDDL:
                return;
            case G_DL:
                ReadList((Gfx*)ToPtr(w1), NULL, depth + 1);
                if ((w0 >> 16) & 1) {
                    return;
                }
                break;
            case G_RDPHALF_1:
                branch = w1;
                break;
            case G_BRANCH_Z:
                ReadList((Gfx*)ToPtr(branch), NULL, depth + 1);
                return;
            case G_MOVEWORD:
                if (((w0 >> 16) & 0xFF) == G_MW_SEGMENT) {
                    SetSegment((w0 & 0xFFFF) / 4, w1);
                }
                break;
            case G_MTX: {
                u32 params = (w0 & 0xFF) ^ G_MTX_PUSH;
                Mtx* mtx = (Mtx*)ToPtr(w1);

                if ((params & G_MTX_PROJECTION) || (mtx == NULL)) {
                    break;
                }
                ReadMtx(mtx, params & G_MTX_LOAD, params & G_MTX_PUSH);
                break;
            }
            case G_POPMTX:
                PopMtx();
                break;
            case G_VTX: {
                Vtx* vtx = (Vtx*)ToPtr(w1);
                s32 count = (w0 >> 12) & 0xFF;

                if (vtx != NULL) {
                    LoadCorners(vtx, ((w0 >> 1) & 0x7F) - count, count);
                }
                break;
            }
            case G_TRI1:
                if (sMode == READ_CUT) {
                    CutTriangle(w0);
                }
                break;
            case G_TRI2:
            case G_QUAD:
                if (sMode == READ_CUT) {
                    CutTriangle(w0);
                    CutTriangle(w1);
                }
                break;
            case G_GEOMETRYMODE:
                sGeometryMode = (sGeometryMode & (w0 & 0xFFFFFF)) | w1;
                AddState(w0, w1);
                break;
            case G_SETTIMG: {
                u8* image = ToPtr(w1);

                if (image == NULL) {
                    sFailed = true;
                    return;
                }
                AddState(w0, (u32)image);
                break;
            }
            case G_TEXTURE:
            case G_SETOTHERMODE_H:
            case G_SETOTHERMODE_L:
            case G_RDPSETOTHERMODE:
            case G_RDPLOADSYNC:
            case G_RDPPIPESYNC:
            case G_RDPTILESYNC:
            case G_LOADTLUT:
            case G_SETTILESIZE:
            case G_LOADBLOCK:
            case G_LOADTILE:
            case G_SETTILE:
            case G_SETFOGCOLOR:
            case G_SETBLENDCOLOR:
            case G_SETPRIMCOLOR:
            case G_SETENVCOLOR:
            case G_SETCOMBINE:
                AddState(w0, w1);
                break;
            case RT64_EXTENDED_OPCODE:
                // Some of the port's own commands take up more than one place.
                switch (w0 & 0xFFFFFF) {
                    case G_EX_SETVIEWPORT_V1:
                    case G_EX_SETSCISSOR_V1:
                    case G_EX_SETRECTALIGN_V1:
                    case G_EX_SETVIEWPORTALIGN_V1:
                    case G_EX_MATRIXGROUP_V1:
                    case G_EX_EDITGROUPBYADDRESS_V1:
                    case G_EX_VERTEX_V1:
                        gfx++;
                        break;
                    case G_EX_TEXRECT_V1:
                    case G_EX_SETSCISSORALIGN_V1:
                        gfx += 2;
                        break;
                    default:
                        break;
                }
                break;
            default:
                break;
        }
    }
}

static void Read(ReadMode mode, Gfx* start, Gfx* end) {
    s32 i;

    sMode = mode;
    sFailed = false;
    sCommandsLeft = 20000;
    sMtxDepth = 0;
    sHasMtx = false;
    sPart = 0;
    sHeadPart = -1;
    sGeometryMode = G_LIGHTING | G_SHADE | G_CULL_BACK;
    for (i = 0; i < 16; i++) {
        SetSegment(i, (u32)gSegments[i]);
    }
    sSegmentBase[0] = 0x80000000U;
    for (i = 0; i < SLOTS; i++) {
        sCorners[i].isUsed = false;
    }
    ReadList(start, end, 0);
}

// How thick someone is at a joint. Returns 0 if that can't be told.
f32 Flesh_Measure(Gfx* start, Gfx* end, const Vec3f* joint, const Vec3f* dir, f32 length) {
    sJoint = *joint;
    sJointDir = *dir;
    sJointLength = length;
    sMeasured = 0.0f;
    sMeasureCount = 0;
    Read(READ_MEASURE, start, end);
    return (sMeasureCount > 2) ? (sMeasured / sMeasureCount) : 0.0f;
}

typedef struct {
    f32 size; // Compared to the outline
    u8 color[3];
} Ring;

// From the outside in. The first one is the skin.
static const Ring sHeadRings[] = {
    { 1.0f, { 150, 28, 26 } }, { 0.88f, { 215, 60, 52 } }, { 0.84f, { 250, 236, 200 } }, { 0.73f, { 240, 220, 180 } },
    { 0.70f, { 120, 20, 26 } }, { 0.62f, { 240, 130, 130 } }, { 0.0f, { 225, 100, 108 } },
};
static const Ring sTorsoRings[] = {
    { 1.0f, { 140, 22, 20 } }, { 0.92f, { 235, 170, 110 } }, { 0.86f, { 205, 36, 34 } }, { 0.60f, { 175, 22, 26 } },
    { 0.54f, { 90, 8, 14 } },  { 0.46f, { 225, 105, 100 } }, { 0.0f, { 150, 26, 40 } },
};
static const Ring sLimbRings[] = {
    { 1.0f, { 140, 22, 20 } }, { 0.88f, { 220, 60, 50 } }, { 0.42f, { 180, 24, 26 } }, { 0.36f, { 250, 236, 205 } }, { 0.0f, { 240, 215, 175 } },
};
static const Ring sWoodRings[] = {
    { 1.0f, { 84, 46, 18 } },   { 0.90f, { 112, 64, 24 } }, { 0.87f, { 250, 192, 104 } }, { 0.64f, { 232, 166, 80 } },
    { 0.60f, { 160, 92, 36 } }, { 0.56f, { 250, 194, 108 } }, { 0.32f, { 232, 164, 80 } }, { 0.0f, { 138, 76, 30 } },
};

static s32 sCapVtxCount;
static s32 sCapGfxCount;

static void AddCapVtx(Cut* cut, const Vec3f* pos, const Vec3f* across, const u8* color) {
    Vtx* vtx = &cut->capVtx[sCapVtxCount++];

    vtx->v.ob[0] = (s16)((pos->x - sOrigin.x) * CUT_SCALE);
    vtx->v.ob[1] = (s16)((pos->y - sOrigin.y) * CUT_SCALE);
    vtx->v.ob[2] = (s16)((pos->z - sOrigin.z) * CUT_SCALE);
    vtx->v.flag = 0;
    vtx->v.tc[0] = (s16)(Dot(pos, across) * (TEX_SIZE * 32.0f / TEX_UNITS)) & 0x7FFF;
    vtx->v.tc[1] = (s16)((pos->y - sOrigin.y) * (TEX_SIZE * 32.0f / TEX_UNITS));
    vtx->v.cn[0] = color[0];
    vtx->v.cn[1] = color[1];
    vtx->v.cn[2] = color[2];
    vtx->v.cn[3] = 255;
}

// Umbrellas and other things people carry are loose, and often open on one side. Those have nothing inside.
static s32 IsHollow(s32 part, const Vec3f* middle, const Vec3f* across) {
    s32 walls = 0;
    s32 i;
    s32 k;

    for (k = 0; k < 8; k++) {
        f32 x = Math_CosS((k * 0x2000) + 0x700);
        f32 y = Math_SinS((k * 0x2000) + 0x700);

        for (i = 0; i < sSegmentCount; i++) {
            Segment* segment = &sSegments[i];
            f32 ax;
            f32 ay;
            f32 bx;
            f32 by;
            f32 sideA;
            f32 sideB;

            if ((segment->part != part) && (segment->otherPart != part)) {
                continue;
            }
            if (segment->isBridge) {
                return false;
            }
            ax = Dot(&segment->pos[0], across) - Dot(middle, across);
            ay = segment->pos[0].y - middle->y;
            bx = Dot(&segment->pos[1], across) - Dot(middle, across);
            by = segment->pos[1].y - middle->y;
            sideA = (x * ay) - (y * ax);
            sideB = (x * by) - (y * bx);
            if (((sideA * sideB) <= 0.0f) && (fabsf(sideA - sideB) > 0.0001f)) {
                f32 at = sideA / (sideA - sideB);

                if ((((ax + ((bx - ax) * at)) * x) + ((ay + ((by - ay) * at)) * y)) > 0.0f) {
                    walls++;
                    break;
                }
            }
        }
    }
    return walls < 6;
}

// Fills in the outline of one part of the body.
static void AddCap(Cut* cut, s32 part, FleshType type, const Vec3f* across) {
    static struct {
        Vec3f pos;
        f32 dist;
        s32 angle;
    } sOutline[MAX_OUTLINE + 1], sNew;
    const Ring* rings;
    s32 ringCount;
    Vec3f middle = { 0.0f, 0.0f, 0.0f };
    f32 total = 0.0f;
    f32 smallest = 10000.0f;
    f32 low[2] = { 10000.0f, 10000.0f };
    f32 high[2] = { -10000.0f, -10000.0f };
    s32 count = 0;
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < sSegmentCount; i++) {
        Segment* segment = &sSegments[i];

        if ((segment->part != part) && (segment->otherPart != part)) {
            continue;
        }
        for (k = 0; k < 2; k++) {
            f32 at[2] = { Dot(&segment->pos[k], across), segment->pos[k].y };

            for (n = 0; n < 2; n++) {
                low[n] = MIN(low[n], at[n]);
                high[n] = MAX(high[n], at[n]);
            }
        }
        total += 1.0f;
    }
    if (total < 2.0f) {
        return;
    }
    // The middle of its box, as seen from the side
    {
        f32 shift = ((low[0] + high[0]) * 0.5f);

        middle.x = (across->x * shift) + (sNormal.x * sPlaneDist);
        middle.z = (across->z * shift) + (sNormal.z * sPlaneDist);
        middle.y = (low[1] + high[1]) * 0.5f;
    }
    smallest = MIN(high[0] - low[0], high[1] - low[1]);
    if ((smallest < 0.6f) || IsHollow(part, &middle, across)) {
        return;
    }

    // All around the middle. Where there is more than one layer, the outer one counts.
    for (i = 0; i < sSegmentCount; i++) {
        if ((sSegments[i].part != part) && (sSegments[i].otherPart != part)) {
            continue;
        }
        for (k = 0; k < 2; k++) {
            f32 x;
            f32 y;
            s32 isMerged = false;

            sNew.pos = sSegments[i].pos[k];
            x = Dot(&sNew.pos, across) - Dot(&middle, across);
            y = sNew.pos.y - middle.y;
            sNew.dist = sqrtf(SQ(x) + SQ(y));
            sNew.angle = (u16)Math_Atan2S_XY(x, y);
            for (n = 0; n < count; n++) {
                s16 between = (s16)(sOutline[n].angle - sNew.angle);

                if (ABS_ALT(between) < 0x280) {
                    isMerged = true;
                    if (sNew.dist > sOutline[n].dist) {
                        sOutline[n] = sNew;
                    }
                    break;
                }
            }
            if (!isMerged && (count < MAX_OUTLINE)) {
                sOutline[count++] = sNew;
            }
        }
    }
    if (count < 3) {
        return;
    }
    // Points on the inside, like the back of a mouth, are moved out to the edge. They would leave a dent otherwise.
    for (i = 0; i < count; i++) {
        f32 x = (Dot(&sOutline[i].pos, across) - Dot(&middle, across));
        f32 y = sOutline[i].pos.y - middle.y;
        f32 most = sOutline[i].dist;

        if (most < 0.01f) {
            continue;
        }
        x /= most;
        y /= most;
        for (k = 0; k < sSegmentCount; k++) {
            f32 ax;
            f32 ay;
            f32 bx;
            f32 by;
            f32 sideA;
            f32 sideB;
            f32 dist;

            if ((sSegments[k].part != part) && (sSegments[k].otherPart != part)) {
                continue;
            }
            ax = Dot(&sSegments[k].pos[0], across) - Dot(&middle, across);
            ay = sSegments[k].pos[0].y - middle.y;
            bx = Dot(&sSegments[k].pos[1], across) - Dot(&middle, across);
            by = sSegments[k].pos[1].y - middle.y;
            sideA = (x * ay) - (y * ax);
            sideB = (x * by) - (y * bx);
            if (((sideA * sideB) > 0.0f) || (fabsf(sideA - sideB) < 0.0001f)) {
                continue;
            }
            sideA /= sideA - sideB;
            dist = ((ax + ((bx - ax) * sideA)) * x) + ((ay + ((by - ay) * sideA)) * y);
            most = MAX(most, dist);
        }
        if (most > sOutline[i].dist) {
            sOutline[i].dist = most;
            sOutline[i].pos.x = middle.x + (across->x * x * most);
            sOutline[i].pos.y = middle.y + (y * most);
            sOutline[i].pos.z = middle.z + (across->z * x * most);
        }
    }
    for (i = 1; i < count; i++) {
        sNew = sOutline[i];
        for (k = i; (k > 0) && (sOutline[k - 1].angle > sNew.angle); k--) {
            sOutline[k] = sOutline[k - 1];
        }
        sOutline[k] = sNew;
    }
    sOutline[count] = sOutline[0];

    if (type == FLESH_WOOD) {
        rings = sWoodRings;
        ringCount = ARRAY_COUNT(sWoodRings);
    } else if (part == sHeadPart) {
        rings = sHeadRings;
        ringCount = ARRAY_COUNT(sHeadRings);
    } else if (smallest > 7.0f) {
        rings = sTorsoRings;
        ringCount = ARRAY_COUNT(sTorsoRings);
    } else {
        rings = sLimbRings;
        ringCount = ARRAY_COUNT(sLimbRings);
    }

    // Slices of cake, each in rings
    for (i = 0; i < count; i++) {
        s32 first = sCapVtxCount;

        if (((sCapVtxCount + (ringCount * 2)) > CAP_VERTS) || ((sCapGfxCount + ringCount + 2) > CAP_COMMANDS)) {
            return;
        }
        for (k = 0; k < ringCount; k++) {
            for (n = 0; n < 2; n++) {
                Vec3f pos;
                f32 size = rings[k].size;

                if ((k > 0) && (k < (ringCount - 1)) && (type == FLESH_MEAT)) {
                    // Nobody is perfectly round inside.
                    size *= 1.0f + (0.06f * Math_SinS((sOutline[i + n].angle * 3) + (k * 0x2A00)));
                }
                pos.x = middle.x + ((sOutline[i + n].pos.x - middle.x) * size);
                pos.y = middle.y + ((sOutline[i + n].pos.y - middle.y) * size);
                pos.z = middle.z + ((sOutline[i + n].pos.z - middle.z) * size);
                AddCapVtx(cut, &pos, across, rings[k].color);
            }
        }
        gSPVertex(&cut->capGfx[sCapGfxCount++], &cut->capVtx[first], ringCount * 2, 0);
        for (k = 0; k < (ringCount - 1); k++) {
            s32 a = k * 2;

            gSP2Triangles(&cut->capGfx[sCapGfxCount++], a, a + 1, a + 3, 0, a, a + 3, a + 2, 0);
        }
    }
}

// The largest size of a part, or of what is between two of them, as seen from the side
static f32 GetExtent(s32 part, s32 otherPart, const Vec3f* across) {
    f32 low[2] = { 10000.0f, 10000.0f };
    f32 high[2] = { -10000.0f, -10000.0f };
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < sSegmentCount; i++) {
        Segment* segment = &sSegments[i];
        s32 isBetween = ((segment->part == part) && (segment->otherPart == otherPart)) ||
                        ((segment->part == otherPart) && (segment->otherPart == part));

        if ((otherPart >= 0) ? !isBetween : (segment->part != part)) {
            continue;
        }
        for (k = 0; k < 2; k++) {
            f32 at[2] = { Dot(&segment->pos[k], across), segment->pos[k].y };

            for (n = 0; n < 2; n++) {
                low[n] = MIN(low[n], at[n]);
                high[n] = MAX(high[n], at[n]);
            }
        }
    }
    return MAX(MAX(high[0] - low[0], high[1] - low[1]), 0.0f);
}

// Hips, waist and chest are separate parts, but they have one inside. Arms and legs keep their own.
static void JoinParts(const Vec3f* across) {
    s32 i;
    s32 k;

    for (i = 0; i < sSegmentCount; i++) {
        s32 part = sSegments[i].part;
        s32 other = sSegments[i].otherPart;

        if ((other < 0) || (GetExtent(part, other, across) < (0.45f * MAX(GetExtent(part, -1, across), GetExtent(other, -1, across))))) {
            continue;
        }
        if (other == sHeadPart) {
            other = part;
            part = sHeadPart;
        }
        for (k = 0; k < sSegmentCount; k++) {
            if (sSegments[k].part == other) {
                sSegments[k].part = part;
            }
            if (sSegments[k].otherPart == other) {
                sSegments[k].otherPart = part;
            }
            if (sSegments[k].otherPart == sSegments[k].part) {
                sSegments[k].otherPart = -1;
            }
        }
    }
}

static void FindLift(Cut* cut, s32 side) {
    Half* half = &cut->halves[side];
    f32 sign = (side == 0) ? 1.0f : -1.0f;
    s32 step;
    s32 i;

    for (step = 0; step <= LIFT_STEPS; step++) {
        s16 angle = step * (0x4000 / LIFT_STEPS);
        f32 sin = Math_SinS(angle) * sign / CUT_SCALE;
        f32 cos = Math_CosS(angle) / CUT_SCALE;
        f32 lowest = 10000.0f;

        for (i = 0; i < half->vtxCount; i++) {
            Vtx* vtx = &half->vtx[i];
            f32 out = (vtx->v.ob[0] * sNormal.x) + (vtx->v.ob[1] * sNormal.y) + (vtx->v.ob[2] * sNormal.z);

            lowest = MIN(lowest, (vtx->v.ob[1] * cos) - (out * sin));
        }
        cut->lift[side][step] = (half->vtxCount > 0) ? -lowest : 0.0f;
    }
}

static Cut* FindCut(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_CUTS; i++) {
        if (sCuts[i].actor == actor) {
            return &sCuts[i];
        }
    }
    return NULL;
}

void Flesh_Reset(void) {
    s32 i;

    for (i = 0; i < MAX_CUTS; i++) {
        sCuts[i].actor = NULL;
    }
}

s32 Flesh_HasCut(Actor* actor) {
    return FindCut(actor) != NULL;
}

void Flesh_ForgetCut(Actor* actor) {
    Cut* cut = FindCut(actor);

    if (cut != NULL) {
        cut->actor = NULL;
    }
}

// Divides what was just drawn, along the plane in data->cutYaw. Returns false if there is nothing to cut.
s32 Flesh_Cut(Actor* actor, NpcData* data, Gfx* start, Gfx* end, const Vec3f* origin, const Vec3f* head) {
    Cut* cut = FindCut(actor);
    Vec3f across;
    static s32 isDone[64];
    s32 doneCount = 0;
    s32 i;
    s32 k;

    if (cut == NULL) {
        cut = &sCuts[0];
        for (i = 0; i < MAX_CUTS; i++) {
            if (sCuts[i].actor == NULL) {
                cut = &sCuts[i];
                break;
            }
            if (sCuts[i].age < cut->age) {
                cut = &sCuts[i];
            }
        }
    }
    cut->actor = NULL;
    Flesh_Init();

    across.x = Math_SinS(data->cutYaw);
    across.y = 0.0f;
    across.z = Math_CosS(data->cutYaw);
    sNormal.x = across.z;
    sNormal.y = 0.0f;
    sNormal.z = -across.x;
    sPlaneDist = Dot(head, &sNormal);
    sHeadPos = *head;
    // The middle of the cut, on the floor
    sOrigin.x = (sNormal.x * sPlaneDist) + (across.x * Dot(head, &across));
    sOrigin.y = origin->y;
    sOrigin.z = (sNormal.z * sPlaneDist) + (across.z * Dot(head, &across));

    sCut = cut;
    sSegmentCount = 0;
    for (i = 0; i < 2; i++) {
        cut->halves[i].vtxCount = cut->halves[i].gfxCount = 0;
        cut->halves[i].triCount = 0;
        Flush(&cut->halves[i]);
    }
    Read(READ_CUT, start, end);
    for (i = 0; i < 2; i++) {
        Flush(&cut->halves[i]);
        gSPEndDisplayList(&cut->halves[i].gfx[cut->halves[i].gfxCount++]);
    }
    if (sFailed || (cut->halves[0].vtxCount < 12) || (cut->halves[1].vtxCount < 12) || (sSegmentCount < 3)) {
        return false;
    }

    JoinParts(&across);
    sCapVtxCount = sCapGfxCount = 0;
    for (i = 0; i < sSegmentCount; i++) {
        s32 isNew = true;

        for (k = 0; k < doneCount; k++) {
            isNew &= isDone[k] != sSegments[i].part;
        }
        if (isNew && (doneCount < ARRAY_COUNT(isDone))) {
            isDone[doneCount++] = sSegments[i].part;
            AddCap(cut, sSegments[i].part, Flesh_GetType(actor), &across);
        }
    }
    gSPEndDisplayList(&cut->capGfx[MIN(sCapGfxCount, CAP_COMMANDS - 1)]);
    FindLift(cut, 0);
    FindLift(cut, 1);
    data->cutPos[0] = data->cutPos[1] = sOrigin;
    cut->age = ++sAge;
    cut->actor = actor;
    return true;
}

f32 Flesh_GetLift(Actor* actor, s32 side, s32 angle) {
    Cut* cut = FindCut(actor);
    f32 at = (f32)CLAMP(angle, 0, 0x4000) * LIFT_STEPS / 0x4000;
    s32 step = MIN((s32)at, LIFT_STEPS - 1);

    if (cut == NULL) {
        return 0.0f;
    }
    return cut->lift[side][step] + ((cut->lift[side][step + 1] - cut->lift[side][step]) * (at - step));
}

static f32 GetBrightness(PlayState* play) {
    CurrentEnvLightSettings* light = &play->envCtx.lightSettings;
    f32 sum = light->ambientColor[0] + light->ambientColor[1] + light->ambientColor[2];

    sum += (light->light1Color[0] + light->light1Color[1] + light->light1Color[2]) * 0.6f;
    sum /= 3.0f * 255.0f;
    return CLAMP(sum, 0.35f, 1.0f);
}

void Flesh_Setup(PlayState* play) {
    u8 level = (u8)(255.0f * GetBrightness(play));

    Flesh_Init();
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gSPTexture(POLY_OPA_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPLoadTextureBlock(POLY_OPA_DISP++, sTex, G_IM_FMT_RGBA, G_IM_SIZ_16b, TEX_SIZE, TEX_SIZE, 0, G_TX_WRAP | G_TX_NOMIRROR,
                        G_TX_WRAP | G_TX_NOMIRROR, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, SHADE, 0, 0, 0, 0, 1, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_FOG_SHADE_A, G_RM_AA_ZB_OPA_SURF2);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, level, level, level, 255);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_FOG);
    CLOSE_DISPS(play->state.gfxCtx);
}

void Flesh_DrawHalves(PlayState* play, Actor* actor, NpcData* data) {
    Cut* cut = FindCut(actor);
    s32 side;

    if (cut == NULL) {
        return;
    }
    cut->age = ++sAge;
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    for (side = 0; side < 2; side++) {
        // Side 0 is on the side the normal of the blade points to.
        s16 yaw = data->cutYaw + ((side == 0) ? 0x4000 : -0x4000);
        Vec3f middle = data->cutPos[side];
        Mtx* mtx;

        middle.y += 20.0f;
        if (!Camera_CanSee(play, &middle, 110.0f, 3000.0f)) {
            continue;
        }
        Matrix_Translate(data->cutPos[side].x, data->cutPos[side].y, data->cutPos[side].z, MTXMODE_NEW);
        Matrix_RotateYS(yaw, MTXMODE_APPLY);
        Matrix_RotateXS(data->cutAngle[side], MTXMODE_APPLY);
        Matrix_RotateYS(-yaw, MTXMODE_APPLY);
        Matrix_Scale(1.0f / CUT_SCALE, 1.0f / CUT_SCALE, 1.0f / CUT_SCALE, MTXMODE_APPLY);
        mtx = Matrix_Finalize(play->state.gfxCtx);
        Gfx_SetupDL25_Opa(play->state.gfxCtx);
        gEXMatrixGroupDecomposed(POLY_OPA_DISP++, CUT_MTX_ID + ((cut - sCuts) * 2) + side, G_EX_PUSH, G_MTX_MODELVIEW,
                                 G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP,
                                 G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
                                 G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
        gSPMatrix(POLY_OPA_DISP++, mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPDisplayList(POLY_OPA_DISP++, cut->halves[side].gfx);
        Flesh_Setup(play);
        gSPDisplayList(POLY_OPA_DISP++, cut->capGfx);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    }
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}

// Torn, with a bit of bone. Points up, and is 100 wide on each side.
#define STUMP_POINTS 8
static Vtx sStumpVtx[FLESH_TYPES][(STUMP_POINTS * 5) + 2];
static Gfx sStumpGfx[FLESH_TYPES][(STUMP_POINTS * 4) + 8];

static void SetStumpVtx(Vtx* vtx, f32 radius, f32 height, s16 angle, const u8* color) {
    vtx->v.ob[0] = (s16)(Math_SinS(angle) * radius);
    vtx->v.ob[1] = (s16)height;
    vtx->v.ob[2] = (s16)(Math_CosS(angle) * radius);
    vtx->v.flag = 0;
    vtx->v.tc[0] = (s16)(Math_SinS(angle) * radius * 7.0f) + 1024;
    vtx->v.tc[1] = (s16)(Math_CosS(angle) * radius * 7.0f) + (s16)(height * 4.0f) + 1024;
    vtx->v.cn[0] = color[0];
    vtx->v.cn[1] = color[1];
    vtx->v.cn[2] = color[2];
    vtx->v.cn[3] = 255;
}

static void MakeStumps(void) {
    static const u8 sColors[FLESH_TYPES][5][3] = {
        { { 105, 12, 14 }, { 200, 36, 34 }, { 160, 16, 20 }, { 238, 214, 180 }, { 252, 240, 214 } },
        { { 84, 52, 26 }, { 225, 178, 112 }, { 170, 116, 62 }, { 214, 164, 98 }, { 244, 204, 140 } },
    };
    s32 type;
    s32 i;
    s32 k;

    for (type = 0; type < FLESH_TYPES; type++) {
        const u8(*colors)[3] = sColors[type];
        Vtx* vtx = sStumpVtx[type];
        Gfx* gfx = sStumpGfx[type];
        s32 isWood = type == FLESH_WOOD;

        for (i = 0; i < STUMP_POINTS; i++) {
            s16 angle = i * (0x10000 / STUMP_POINTS);
            f32 torn = ((i * 5) % 7) - 3;

            SetStumpVtx(&vtx[i], 98.0f, -34.0f, angle, colors[0]);
            // Wood splinters, flesh hangs.
            SetStumpVtx(&vtx[STUMP_POINTS + i], 84.0f + (torn * 3.0f), (isWood ? 30.0f : 12.0f) + (torn * (isWood ? 15.0f : 5.0f)),
                        angle, colors[1]);
            SetStumpVtx(&vtx[(STUMP_POINTS * 2) + i], (isWood ? 26.0f : 20.0f), isWood ? 6.0f : 18.0f, angle + 0x900, colors[2]);
            SetStumpVtx(&vtx[(STUMP_POINTS * 3) + i], isWood ? 30.0f : 25.0f, isWood ? 8.0f : 14.0f, angle, colors[3]);
            SetStumpVtx(&vtx[(STUMP_POINTS * 4) + i], isWood ? 12.0f : 21.0f, (isWood ? 60.0f : 46.0f) + (torn * 3.0f), angle, colors[4]);
        }
        SetStumpVtx(&vtx[STUMP_POINTS * 5], 0.0f, isWood ? 66.0f : 38.0f, 0, colors[4]);

        for (k = 0; k < 2; k++) {
            // Three rings of the flesh, and then two of the bone
            s32 rings = (k == 0) ? 2 : 1;
            s32 ring;

            gSPVertex(gfx++, &vtx[k * STUMP_POINTS * 3], (k == 0) ? (STUMP_POINTS * 3) : ((STUMP_POINTS * 2) + 1), 0);
            for (ring = 0; ring < rings; ring++) {
                for (i = 0; i < STUMP_POINTS; i++) {
                    s32 a = (ring * STUMP_POINTS) + i;
                    s32 b = (ring * STUMP_POINTS) + ((i + 1) % STUMP_POINTS);

                    gSP2Triangles(gfx++, a, b, b + STUMP_POINTS, 0, a, b + STUMP_POINTS, a + STUMP_POINTS, 0);
                }
            }
            if (k == 1) {
                for (i = 0; i < STUMP_POINTS; i += 2) {
                    s32 a = STUMP_POINTS + i;

                    gSP2Triangles(gfx++, a, a + 1, STUMP_POINTS * 2, 0, a + 1, STUMP_POINTS + ((i + 2) % STUMP_POINTS), STUMP_POINTS * 2, 0);
                }
            }
        }
        gSPEndDisplayList(gfx++);
    }
}

// Closes a wound. The direction is away from the body. Every wound of the same person needs another index, below 32.
void Flesh_DrawStump(PlayState* play, Actor* actor, const Vec3f* pos, const Vec3f* dir, f32 radius, s32 index) {
    static s32 sIsReady;
    FleshType type = Flesh_GetType(actor);
    f32 flat = sqrtf(SQ(dir->x) + SQ(dir->z));
    f32 scale = radius * 0.01f;

    if (!sIsReady) {
        sIsReady = true;
        MakeStumps();
    }
    if (radius < 0.3f) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Matrix_Translate(pos->x, pos->y, pos->z, MTXMODE_NEW);
    Matrix_RotateYS(Math_Atan2S(dir->x, dir->z), MTXMODE_APPLY);
    Matrix_RotateXS(Math_Atan2S(flat, dir->y), MTXMODE_APPLY);
    Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
    Gfx_SetupDL25_Opa(play->state.gfxCtx);
    Flesh_Setup(play);
    // Without this, the renderer compares all of them with each other to find out which one moved where. After a few
    // explosions there are hundreds, and that took longer than everything else together. No two people are this close in memory.
    gEXMatrixGroupDecomposed(POLY_OPA_DISP++, (u32)actor + (index * 8), G_EX_PUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE,
                             G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
                             G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, sStumpGfx[type]);
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}
