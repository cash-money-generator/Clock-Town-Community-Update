#include "gore.h"
#include "link.h"
#include "blood_textures.h"
#include "flesh.h"
#include "rt64_extended_gbi.h"

// Pieces of flesh and bone. They fly, bounce, and stay where they come to rest. Wet ones stick to walls and ceilings, slide
// down slowly with a smear behind them, and some of them let go again.

#define MAX_GORE 160
#define MAX_PUFFS 40
#define GORE_ID 0x00F1E800U
#define FLY_FRAMES 140
#define RINGS 5
#define SIDES 6
#define PIECE_VERTS (RINGS * SIDES)

typedef enum {
    GORE_LIVER,
    GORE_MUSCLE,
    GORE_FAT,
    GORE_GUT,
    GORE_BONE,
    GORE_RIB,
    GORE_EYE,
    GORE_WOOD,
    GORE_KINDS,
} GoreKind;

typedef enum { GORE_NONE, GORE_FLY, GORE_STUCK, GORE_REST } GoreState;

typedef struct {
    Vec3f pos;
    Vec3f checkedPos; // Everything up to here is known to be free of walls
    Vec3f velocity;
    Vec3f n; // Of the surface it is on
    Vec3f z; // Along that surface
    f32 size;
    f32 slide; // How far it can still go down
    f32 slideSpeed;
    s16 spin;
    s16 spinSpeed;
    s16 timer;
    s16 scene;
    u32 time;
    u8 kind;
    u8 state;
    u8 bounces;
    u8 generation;
    u8 isTemporary;
    u8 known; // See link.h
    u8 wasTold; // To another player, who also has to hear it if it moves or disappears after all
} Gore;

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    f32 size;
    s16 spin;
    u8 life;
    u8 maxLife;
} Puff;

static Gore sGore[MAX_GORE];
static s32 sNextGore;
static s32 sMax = MAX_GORE;
static s16 sScene;
static Puff sPuffs[MAX_PUFFS];
static s32 sNextPuff;

static Vtx sPieceVtx[GORE_KINDS][PIECE_VERTS];
static Gfx sPieceDL[GORE_KINDS][((RINGS - 1) * SIDES) + 2 + SIDES];
static s32 sIsMade;

static Vtx sPuffVtx[] = {
    VTX(-100, -100, 0, 0, 1024, 255, 255, 255, 255),
    VTX(100, -100, 0, 1024, 1024, 255, 255, 255, 255),
    VTX(100, 100, 0, 1024, 0, 255, 255, 255, 255),
    VTX(-100, 100, 0, 0, 0, 255, 255, 255, 255),
};

static f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static s32 Normalize(Vec3f* v) {
    f32 length = sqrtf(Dot(v, v));

    if (length < 0.001f) {
        return false;
    }
    v->x /= length;
    v->y /= length;
    v->z /= length;
    return true;
}

static void SetPieceVtx(Vtx* vtx, f32 x, f32 y, f32 z, f32 light, const u8* color) {
    s32 i;

    vtx->v.ob[0] = (s16)x;
    vtx->v.ob[1] = (s16)y;
    vtx->v.ob[2] = (s16)z;
    vtx->v.flag = 0;
    vtx->v.tc[0] = (s16)((x + (y * 0.5f)) * 8.0f);
    vtx->v.tc[1] = (s16)((z + (y * 0.5f)) * 8.0f);
    for (i = 0; i < 3; i++) {
        vtx->v.cn[i] = (u8)CLAMP(color[i] * light, 0.0f, 255.0f);
    }
    vtx->v.cn[3] = 255;
}

// A row of rings, from one end to the other
static void MakePiece(s32 kind, const f32* along, const f32* width, f32 bend, f32 uneven, const u8 colors[RINGS][3]) {
    Vtx* vtx = sPieceVtx[kind];
    Gfx* gfx = sPieceDL[kind];
    s32 ring;
    s32 i;

    for (ring = 0; ring < RINGS; ring++) {
        // Bent sideways like a part of a circle
        f32 angle = along[ring] * bend;
        f32 centerX = 0.0f;
        f32 centerZ = along[ring];
        f32 sideX = 1.0f;
        f32 sideZ = 0.0f;

        if (bend != 0.0f) {
            centerX = (1.0f - Math_CosS((s16)(angle * 10430.0f))) / bend;
            centerZ = Math_SinS((s16)(angle * 10430.0f)) / bend;
            sideX = Math_CosS((s16)(angle * 10430.0f));
            sideZ = -Math_SinS((s16)(angle * 10430.0f));
        }
        for (i = 0; i < SIDES; i++) {
            s16 turn = (s16)((i * 0x10000) / SIDES);
            f32 rough = 1.0f + ((Texture_Hash((ring * 7) + i, kind, 5) - 0.5f) * uneven);
            f32 out = Math_SinS(turn) * width[ring] * rough;
            f32 up = Math_CosS(turn) * width[ring] * rough;
            // Lit from above, with a wet shine on some of the corners
            f32 light = 0.78f + (0.26f * Math_CosS(turn)) + ((Texture_Hash(i, ring + 40, kind) > 0.82f) ? 0.35f : 0.0f);

            SetPieceVtx(&vtx[(ring * SIDES) + i], centerX + (sideX * out), up, centerZ + (sideZ * out), light, colors[ring]);
        }
    }
    gSPVertex(gfx++, vtx, PIECE_VERTS, 0);
    for (ring = 0; ring < (RINGS - 1); ring++) {
        for (i = 0; i < SIDES; i++) {
            s32 a = (ring * SIDES) + i;
            s32 b = (ring * SIDES) + ((i + 1) % SIDES);

            gSP2Triangles(gfx++, a, b, a + SIDES, 0, b, b + SIDES, a + SIDES, 0);
        }
    }
    // Both ends
    for (i = 1; i < (SIDES - 1); i++) {
        s32 last = (RINGS - 1) * SIDES;

        gSP2Triangles(gfx++, 0, i, i + 1, 0, last, last + i, last + i + 1, 0);
    }
    gSPEndDisplayList(gfx++);
}

static void MakePieces(void) {
    static const f32 sLumpAlong[RINGS] = { -96.0f, -62.0f, 0.0f, 58.0f, 92.0f };
    static const f32 sLumpWidth[RINGS] = { 26.0f, 70.0f, 84.0f, 62.0f, 22.0f };
    static const f32 sTornWidth[RINGS] = { 40.0f, 58.0f, 74.0f, 46.0f, 34.0f };
    static const f32 sGutAlong[RINGS] = { -190.0f, -95.0f, 0.0f, 95.0f, 190.0f };
    static const f32 sGutWidth[RINGS] = { 16.0f, 34.0f, 30.0f, 36.0f, 18.0f };
    static const f32 sBoneAlong[RINGS] = { -150.0f, -118.0f, -60.0f, 104.0f, 142.0f };
    static const f32 sBoneWidth[RINGS] = { 24.0f, 40.0f, 19.0f, 21.0f, 12.0f };
    static const f32 sRibWidth[RINGS] = { 10.0f, 17.0f, 18.0f, 15.0f, 6.0f };
    static const f32 sEyeAlong[RINGS] = { -78.0f, -48.0f, 20.0f, 64.0f, 80.0f };
    static const f32 sEyeWidth[RINGS] = { 18.0f, 64.0f, 78.0f, 48.0f, 22.0f };
    static const f32 sWoodAlong[RINGS] = { -150.0f, -90.0f, 0.0f, 80.0f, 160.0f };
    static const f32 sWoodWidth[RINGS] = { 8.0f, 30.0f, 34.0f, 26.0f, 6.0f };
    static const u8 sLiver[RINGS][3] = { { 92, 6, 8 }, { 128, 12, 14 }, { 146, 18, 18 }, { 120, 10, 12 }, { 84, 4, 6 } };
    static const u8 sMuscle[RINGS][3] = { { 150, 36, 32 }, { 160, 20, 18 }, { 136, 10, 10 }, { 152, 18, 16 }, { 104, 6, 6 } };
    static const u8 sFat[RINGS][3] = { { 176, 112, 74 }, { 186, 96, 66 }, { 160, 34, 28 }, { 138, 12, 12 }, { 100, 6, 6 } };
    static const u8 sGut[RINGS][3] = { { 140, 26, 26 }, { 206, 104, 96 }, { 192, 82, 78 }, { 210, 110, 98 }, { 130, 18, 18 } };
    static const u8 sBone[RINGS][3] = { { 214, 196, 160 }, { 226, 210, 176 }, { 218, 200, 164 }, { 190, 110, 88 }, { 130, 14, 12 } };
    static const u8 sEye[RINGS][3] = { { 14, 12, 14 }, { 226, 224, 214 }, { 236, 232, 222 }, { 206, 120, 108 }, { 150, 16, 14 } };
    static const u8 sWood[RINGS][3] = { { 236, 190, 122 }, { 196, 142, 84 }, { 170, 116, 62 }, { 206, 152, 92 }, { 240, 200, 140 } };

    if (sIsMade) {
        return;
    }
    sIsMade = true;
    MakePiece(GORE_LIVER, sLumpAlong, sLumpWidth, 0.004f, 0.35f, sLiver);
    MakePiece(GORE_MUSCLE, sLumpAlong, sTornWidth, 0.0f, 0.75f, sMuscle);
    MakePiece(GORE_FAT, sLumpAlong, sTornWidth, -0.003f, 0.6f, sFat);
    MakePiece(GORE_GUT, sGutAlong, sGutWidth, 0.0115f, 0.2f, sGut);
    MakePiece(GORE_BONE, sBoneAlong, sBoneWidth, 0.0f, 0.3f, sBone);
    MakePiece(GORE_RIB, sGutAlong, sRibWidth, 0.0072f, 0.15f, sBone);
    MakePiece(GORE_EYE, sEyeAlong, sEyeWidth, 0.0f, 0.0f, sEye);
    MakePiece(GORE_WOOD, sWoodAlong, sWoodWidth, 0.0f, 0.5f, sWood);
}

static s32 IsWet(Gore* gore) {
    return gore->kind <= GORE_GUT;
}

static Gore* AddGore(Vec3f* pos, s32 isWood) {
    Gore* gore = &sGore[sNextGore];
    f32 roll = Rand_ZeroOne();
    s32 generation = gore->generation + 1;

    sNextGore = (sNextGore + 1) % sMax;
    bzero(gore, sizeof(Gore));
    gore->generation = generation;
    gore->known = Link_GetKnown();
    gore->pos = gore->checkedPos = *pos;
    gore->scene = sScene;
    gore->time = Respawn_GetTime();
    gore->isTemporary = !Respawn_KeepsBodies();
    gore->state = GORE_FLY;
    gore->timer = FLY_FRAMES;
    gore->spin = (s16)(Rand_ZeroOne() * 65535.0f);
    gore->spinSpeed = 0x900 + (s16)(Rand_ZeroOne() * 0x1400);
    gore->size = 2.4f + (Rand_ZeroOne() * 2.6f);
    if (isWood) {
        gore->kind = GORE_WOOD;
    } else if (roll < 0.27f) {
        gore->kind = GORE_LIVER;
    } else if (roll < 0.56f) {
        gore->kind = GORE_MUSCLE;
    } else if (roll < 0.70f) {
        gore->kind = GORE_FAT;
    } else if (roll < 0.83f) {
        gore->kind = GORE_GUT;
    } else if (roll < 0.92f) {
        gore->kind = GORE_BONE;
    } else if (roll < 0.985f) {
        gore->kind = GORE_RIB;
    } else {
        gore->kind = GORE_EYE;
        gore->size = 2.2f + (Rand_ZeroOne() * 0.01f); // Never quite the same, see Gore_Learn
    }
    return gore;
}

void Gore_Throw(Vec3f* pos, s32 count, f32 speed, s32 isWood) {
    s32 i;

    for (i = 0; i < count; i++) {
        s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
        f32 xz = speed * (0.3f + (Rand_ZeroOne() * 0.7f));
        Gore* gore = AddGore(pos, isWood);

        gore->velocity.x = Math_SinS(angle) * xz;
        gore->velocity.y = 5.0f + (Rand_ZeroOne() * 11.0f);
        gore->velocity.z = Math_CosS(angle) * xz;
    }
}

// How far it can go down without leaving the wall
static f32 GetSlide(PlayState* play, Vec3f* pos, Vec3f* n, Vec3f* down, f32 wanted) {
    f32 tried;

    for (tried = wanted; tried > 2.0f; tried *= 0.55f) {
        CollisionPoly* poly;
        Vec3f from;
        Vec3f to;
        Vec3f hit;
        s32 isDrawn;
        s32 bgId;

        from.x = pos->x + (down->x * tried) + (n->x * 8.0f);
        from.y = pos->y + (down->y * tried) + (n->y * 8.0f);
        from.z = pos->z + (down->z * tried) + (n->z * 8.0f);
        to.x = from.x - (n->x * 11.0f);
        to.y = from.y - (n->y * 11.0f);
        to.z = from.z - (n->z * 11.0f);
        if (Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn) && isDrawn && (bgId == BGCHECK_SCENE) &&
            (fabsf(COLPOLY_GET_NORMAL(poly->normal.y)) < 0.6f)) {
            return tried;
        }
    }
    return 0.0f;
}

static void Attach(PlayState* play, Gore* gore, Vec3f* pos, Vec3f* n) {
    s32 isWall = fabsf(n->y) < 0.6f;
    s16 angle = (s16)(Rand_ZeroOne() * 65535.0f);
    f32 dot;

    gore->n = *n;
    gore->z.x = isWall ? 0.0f : Math_SinS(angle);
    gore->z.y = isWall ? -1.0f : 0.0f;
    gore->z.z = isWall ? 0.0f : Math_CosS(angle);
    dot = Dot(&gore->z, n);
    gore->z.x -= n->x * dot;
    gore->z.y -= n->y * dot;
    gore->z.z -= n->z * dot;
    if (!Normalize(&gore->z)) {
        gore->state = GORE_NONE;
        return;
    }
    gore->velocity.x = gore->velocity.y = gore->velocity.z = 0.0f;
    gore->pos = gore->checkedPos = *pos;
    gore->state = (n->y > 0.6f) ? GORE_REST : GORE_STUCK;
    if (gore->state == GORE_REST) {
        return;
    }
    gore->timer = 14 + (s16)(Rand_ZeroOne() * 70.0f);
    gore->slideSpeed = 0.0f;
    gore->slide = 0.0f;
    if (isWall) {
        gore->slide = GetSlide(play, pos, n, &gore->z, 5.0f + (Rand_ZeroOne() * Rand_ZeroOne() * 55.0f));
    }
}

void Gore_Stick(PlayState* play, Vec3f* pos, Vec3f* n, s32 count, f32 spread) {
    s32 i;

    for (i = 0; i < count; i++) {
        CollisionPoly* poly;
        Gore* gore;
        Vec3f from;
        Vec3f to;
        Vec3f hit;
        Vec3f normal;
        f32 dot;
        s32 isDrawn;
        s32 bgId;

        from.x = Rand_CenteredFloat(2.0f);
        from.y = Rand_CenteredFloat(2.0f);
        from.z = Rand_CenteredFloat(2.0f);
        dot = Dot(&from, n);
        from.x = pos->x + ((from.x - (n->x * dot)) * spread) + (n->x * 10.0f);
        from.y = pos->y + ((from.y - (n->y * dot)) * spread) + (n->y * 10.0f);
        from.z = pos->z + ((from.z - (n->z * dot)) * spread) + (n->z * 10.0f);
        to.x = from.x - (n->x * 16.0f);
        to.y = from.y - (n->y * 16.0f);
        to.z = from.z - (n->z * 16.0f);
        if (!Surface_LineTest(play, &from, &to, &hit, &poly, &bgId, false, &isDrawn) || !isDrawn || (bgId != BGCHECK_SCENE)) {
            continue;
        }
        gore = AddGore(&hit, false);
        gore->kind = (u8)(Rand_ZeroOne() * 2.99f); // Only soft ones
        gore->size *= 0.75f + (Rand_ZeroOne() * 0.5f);
        CollisionPoly_GetNormalF(poly, &normal.x, &normal.y, &normal.z);
        Attach(play, gore, &hit, &normal);
    }
}

void Gore_Mist(Vec3f* pos, f32 size, f32 speed, const Vec3f* dir) {
    Puff* puff = &sPuffs[sNextPuff];

    sNextPuff = (sNextPuff + 1) % MAX_PUFFS;
    puff->pos = *pos;
    puff->velocity.x = Rand_CenteredFloat(speed);
    puff->velocity.y = Rand_CenteredFloat(speed) + (speed * 0.25f);
    puff->velocity.z = Rand_CenteredFloat(speed);
    if (dir != NULL) {
        puff->velocity.x += dir->x * speed;
        puff->velocity.y += dir->y * speed;
        puff->velocity.z += dir->z * speed;
    }
    puff->size = size;
    puff->spin = (s16)(Rand_ZeroOne() * 65535.0f);
    puff->life = puff->maxLife = 9 + (u8)(Rand_ZeroOne() * 8.0f);
}

static void UpdateFlying(PlayState* play, Gore* gore, s32 index) {
    CollisionPoly* poly;
    Vec3f next;
    Vec3f hit;
    Vec3f n;
    f32 dot;
    f32 speed;
    s32 isDrawn;
    s32 bgId;

    if (--gore->timer <= 0) {
        gore->state = GORE_NONE;
        return;
    }
    gore->spin += gore->spinSpeed;
    gore->velocity.y = MAX(gore->velocity.y - 1.1f, -24.0f);
    next.x = gore->pos.x + gore->velocity.x;
    next.y = gore->pos.y + gore->velocity.y;
    next.z = gore->pos.z + gore->velocity.z;
    if (IsWet(gore) && (gore->bounces == 0) && (((play->gameplayFrames + index) % 4) == 0)) {
        Vec3f velocity;

        velocity.x = gore->velocity.x * 0.35f;
        velocity.y = gore->velocity.y * 0.35f;
        velocity.z = gore->velocity.z * 0.35f;
        Splatter_Drip(&gore->pos, &velocity, 3.5f + (Rand_ZeroOne() * 2.5f));
    }
    // Every other frame, for both frames at once
    if ((index + play->gameplayFrames) & 1) {
        gore->pos = next;
        return;
    }
    if (!Surface_LineTest(play, &gore->checkedPos, &next, &hit, &poly, &bgId, false, &isDrawn)) {
        gore->pos = gore->checkedPos = next;
        return;
    }
    if ((gore->kind != GORE_WOOD) && Water_Bleed(play, &hit, gore->size * 0.006f, false)) {
        gore->state = GORE_NONE;
        return;
    }
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    speed = sqrtf(Dot(&gore->velocity, &gore->velocity));
    isDrawn = isDrawn && (bgId == BGCHECK_SCENE);
    if (isDrawn && (gore->kind != GORE_WOOD) && (gore->bounces < 2)) {
        Splatter_Stain(play, &hit, poly, IsWet(gore) ? (4.0f + (gore->size * 1.4f)) : 4.0f, &gore->velocity);
    }
    if (isDrawn && IsWet(gore) && (n.y < 0.6f) && (gore->bounces < 2) && (speed > 4.0f) &&
        (Rand_ZeroOne() < ((n.y < -0.6f) ? 0.45f : 0.65f))) {
        Attach(play, gore, &hit, &n);
        return;
    }
    dot = Dot(&gore->velocity, &n);
    if ((n.y > 0.6f) && ((dot > -4.0f) || (gore->bounces >= 3))) {
        if (isDrawn) {
            Attach(play, gore, &hit, &n);
        } else {
            gore->state = GORE_NONE; // It can't move along with what it is on.
        }
        return;
    }
    // Flesh hardly bounces, bones do.
    gore->velocity.x = (gore->velocity.x - (n.x * dot * (IsWet(gore) ? 1.25f : 1.5f))) * 0.6f;
    gore->velocity.y = (gore->velocity.y - (n.y * dot * (IsWet(gore) ? 1.25f : 1.5f))) * 0.6f;
    gore->velocity.z = (gore->velocity.z - (n.z * dot * (IsWet(gore) ? 1.25f : 1.5f))) * 0.6f;
    gore->pos.x = hit.x + n.x;
    gore->pos.y = hit.y + n.y;
    gore->pos.z = hit.z + n.z;
    gore->checkedPos = gore->pos;
    gore->bounces++;
}

static void LetGo(Gore* gore, f32 push) {
    gore->known = Link_GetKnown();
    gore->state = GORE_FLY;
    gore->timer = FLY_FRAMES;
    gore->bounces = 2;
    gore->pos.x += gore->n.x * 2.0f;
    gore->pos.y += gore->n.y * 2.0f;
    gore->pos.z += gore->n.z * 2.0f;
    gore->checkedPos = gore->pos;
    gore->velocity.x = gore->n.x * push;
    gore->velocity.y = gore->n.y * push;
    gore->velocity.z = gore->n.z * push;
    gore->spinSpeed = 0x500;
}

static void UpdateStuck(PlayState* play, Gore* gore) {
    if (gore->timer > 0) {
        gore->timer--;
        if ((gore->timer % 26) == 9) {
            Vec3f velocity = { 0.0f, -0.5f, 0.0f };
            Vec3f pos;

            pos.x = gore->pos.x + (gore->n.x * 1.5f);
            pos.y = gore->pos.y + (gore->n.y * 1.5f) - gore->size;
            pos.z = gore->pos.z + (gore->n.z * 1.5f);
            Splatter_Drip(&pos, &velocity, 3.0f);
        }
        if ((gore->timer == 0) && (gore->slide > 2.0f)) {
            Splatter_Smear(play, &gore->pos, &gore->n, gore->size * 0.75f, gore->slide);
        }
        return;
    }
    if (gore->slide > 0.0f) {
        f32 step;

        // It sticks, gives way a little, and sticks again.
        Math_StepToF(&gore->slideSpeed, 0.12f + (gore->size * 0.05f * (1.0f + Math_SinS(play->gameplayFrames * 0x700))), 0.02f);
        step = MIN(gore->slideSpeed, gore->slide);
        gore->slide -= step;
        gore->pos.x += gore->z.x * step;
        gore->pos.y += gore->z.y * step;
        gore->pos.z += gore->z.z * step;
        if ((gore->slide <= 0.0f) && (Rand_ZeroOne() < 0.45f)) {
            LetGo(gore, 0.7f);
        }
        return;
    }
    if ((gore->n.y < -0.6f) && (gore->timer == 0)) {
        LetGo(gore, 0.5f); // From the ceiling
    }
}

// Whoever walks through it takes some of it along.
static void Kick(Player* player, Gore* gore) {
    f32 dx = gore->pos.x - player->actor.world.pos.x;
    f32 dy = gore->pos.y - player->actor.world.pos.y;
    f32 dz = gore->pos.z - player->actor.world.pos.z;

    if ((fabsf(dx) > 13.0f) || (fabsf(dz) > 13.0f) || (fabsf(dy) > 12.0f) || (player->speedXZ < 4.0f)) {
        return;
    }
    LetGo(gore, 1.8f + (Rand_ZeroOne() * 1.6f));
    gore->bounces = 1;
    gore->velocity.x += (Math_SinS(player->yaw) * player->speedXZ * 0.55f) + (dx * 0.12f);
    gore->velocity.z += (Math_CosS(player->yaw) * player->speedXZ * 0.55f) + (dz * 0.12f);
}

void Gore_Update(PlayState* play, s32 max) {
    Player* player = GET_PLAYER(play);
    s32 i;

    sScene = play->sceneId;
    sMax = CLAMP(max, 1, MAX_GORE);
    sNextGore %= sMax;
    for (i = 0; i < MAX_GORE; i++) {
        Gore* gore = &sGore[i];

        if (i >= sMax) {
            gore->state = GORE_NONE;
        }
        if ((gore->state == GORE_NONE) || (gore->scene != sScene)) {
            continue;
        }
        if (gore->state == GORE_FLY) {
            UpdateFlying(play, gore, i);
        } else if (gore->state == GORE_STUCK) {
            UpdateStuck(play, gore);
        } else if (player != NULL) {
            Kick(player, gore);
        }
    }
    for (i = 0; i < MAX_PUFFS; i++) {
        Puff* puff = &sPuffs[i];

        if (puff->life == 0) {
            continue;
        }
        puff->life--;
        puff->pos.x += puff->velocity.x;
        puff->pos.y += puff->velocity.y;
        puff->pos.z += puff->velocity.z;
        puff->velocity.x *= 0.8f;
        puff->velocity.y = (puff->velocity.y * 0.8f) - 0.12f;
        puff->velocity.z *= 0.8f;
        puff->size += (puff->size * 0.05f) + 0.35f;
        puff->spin += 0x90;
    }
}

static void DrawPuffs(PlayState* play, f32 brightness, f32 distance) {
    s32 isSetUp = false;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_PUFFS; i++) {
        Puff* puff = &sPuffs[i];
        f32 left;

        if ((puff->life == 0) || !Camera_CanSee(play, &puff->pos, puff->size * 2.0f, distance)) {
            continue;
        }
        if (!isSetUp) {
            isSetUp = true;
            Gfx_SetupDL25_Xlu(play->state.gfxCtx);
            gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
            gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
            gSPDisplayList(POLY_XLU_DISP++, BloodTextures_GetPuff());
            gDPSetCombineLERP(POLY_XLU_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0,
                              COMBINED, 0, 0, 0, COMBINED);
            gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
            gDPSetEnvColor(POLY_XLU_DISP++, (u8)(58.0f * brightness), 0, 0, 255);
        }
        left = (f32)puff->life / puff->maxLife;
        gDPPipeSync(POLY_XLU_DISP++);
        gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, (u8)(168.0f * brightness), (u8)(12.0f * brightness), (u8)(10.0f * brightness),
                        (u8)(150.0f * left));
        Matrix_Translate(puff->pos.x, puff->pos.y, puff->pos.z, MTXMODE_NEW);
        Matrix_ReplaceRotation(&play->billboardMtxF);
        Matrix_RotateZS(puff->spin, MTXMODE_APPLY);
        Matrix_Scale(puff->size * 0.01f, puff->size * 0.01f, 1.0f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
        gSPVertex(POLY_XLU_DISP++, sPuffVtx, 4, 0);
        gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
    }
    if (isSetUp) {
        gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void PutOnSurface(Gore* gore) {
    f32 size = gore->size * 0.01f;
    s32 isFlat = IsWet(gore) && (gore->kind != GORE_GUT);
    f32 lift = gore->size * (isFlat ? 0.28f : 0.18f);
    MtxF mf;

    mf.xx = (gore->n.y * gore->z.z) - (gore->n.z * gore->z.y);
    mf.yx = (gore->n.z * gore->z.x) - (gore->n.x * gore->z.z);
    mf.zx = (gore->n.x * gore->z.y) - (gore->n.y * gore->z.x);
    mf.wx = 0.0f;
    mf.xy = gore->n.x;
    mf.yy = gore->n.y;
    mf.zy = gore->n.z;
    mf.wy = 0.0f;
    mf.xz = gore->z.x;
    mf.yz = gore->z.y;
    mf.zz = gore->z.z;
    mf.wz = 0.0f;
    mf.xw = gore->pos.x + (gore->n.x * lift);
    mf.yw = gore->pos.y + (gore->n.y * lift);
    mf.zw = gore->pos.z + (gore->n.z * lift);
    mf.ww = 1.0f;
    Matrix_Put(&mf);
    if (gore->state == GORE_STUCK) {
        Matrix_RotateYS(gore->spin, MTXMODE_APPLY); // Not all the same way around
    }
    if (isFlat) {
        // Soft things don't keep their shape.
        Matrix_Scale(size * 1.25f, size * ((gore->state == GORE_STUCK) ? 0.5f : 0.62f), size * 1.2f, MTXMODE_APPLY);
    } else {
        Matrix_Scale(size, size, size, MTXMODE_APPLY);
    }
}

void Gore_Draw(PlayState* play, f32 brightness, f32 distance) {
    s32 isSetUp = false;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_GORE; i++) {
        Gore* gore = &sGore[i];

        if ((gore->state == GORE_NONE) || (gore->scene != play->sceneId) ||
            !Camera_CanSee(play, &gore->pos, 12.0f, MIN(distance, 1500.0f))) {
            continue;
        }
        if (!isSetUp) {
            isSetUp = true;
            MakePieces();
            Gfx_SetupDL25_Opa(play->state.gfxCtx);
            Flesh_Setup(play);
        }
        if (gore->state == GORE_FLY) {
            Matrix_Translate(gore->pos.x, gore->pos.y, gore->pos.z, MTXMODE_NEW);
            Matrix_RotateYS(gore->spin, MTXMODE_APPLY);
            Matrix_RotateXS(gore->spin * 2, MTXMODE_APPLY);
            Matrix_Scale(gore->size * 0.01f, gore->size * 0.01f, gore->size * 0.01f, MTXMODE_APPLY);
        } else {
            PutOnSurface(gore);
        }
        gEXMatrixGroupDecomposed(POLY_OPA_DISP++, GORE_ID + (i * 2) + (gore->generation & 1), G_EX_PUSH, G_MTX_MODELVIEW,
                                 G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
                                 G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR,
                                 G_EX_EDIT_NONE);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, sPieceDL[gore->kind]);
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    }
    if (isSetUp) {
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    }
    CLOSE_DISPS(play->state.gfxCtx);
    DrawPuffs(play, brightness, distance);
}

// Another area
void Gore_Reset(void) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        if (sGore[i].isTemporary || !Respawn_KeepsBodies() || (sGore[i].state == GORE_FLY)) {
            sGore[i].state = GORE_NONE;
        }
    }
    bzero(sPuffs, sizeof(sPuffs));
}

void Gore_Forget(u32 time) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        if (sGore[i].time > time) {
            sGore[i].state = GORE_NONE;
        }
    }
}

void Gore_Tell(void) {
    s32 keepsBodies = Respawn_KeepsBodies();
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        Gore* gore = &sGore[i];

        if (((gore->state == GORE_REST) || (gore->state == GORE_STUCK) || ((gore->state == GORE_NONE) && gore->wasTold)) &&
            Link_CanTell(gore->known) &&
            (keepsBodies || Link_IsAlong(gore->scene))) {
            gore->known |= gLinkTell;
            gore->wasTold = true;
            Link_Tell(MEM_GORE, gore->time, gore, sizeof(Gore));
        }
    }
}

void Gore_Learn(void* data, s32 bytes) {
    Gore* news = data;
    Gore* gore = NULL;
    s32 generation;
    s32 i;

    if (!MEM_IS(Gore, bytes) || (news->kind >= GORE_KINDS)) {
        return;
    }
    for (i = 0; i < MAX_GORE; i++) {
        if ((sGore[i].size == news->size) && (sGore[i].time == news->time) && (sGore[i].scene == news->scene)) {
            gore = &sGore[i]; // The same piece, which moved since
            break;
        }
    }
    if (gore == NULL) {
        if (news->state == GORE_NONE) {
            return;
        }
        gore = &sGore[sNextGore];
        sNextGore = (sNextGore + 1) % sMax;
    }
    generation = gore->generation + 1;
    *gore = *news;
    gore->generation = generation;
    gore->isTemporary = !Respawn_KeepsBodies();
    gore->known = 0xFF;
}

void Gore_MarkKnown(u8 set, u8 clear) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        LINK_MARK(sGore[i].known, set, clear);
    }
}

void Gore_ForgetAll(void) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        sGore[i].state = GORE_NONE;
    }
}

// What they were on is gone, so they fall.
// What was lying there falls down.
void Gore_OnHole(Vec3f* pos, f32 radius) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        Gore* gore = &sGore[i];

        if (((gore->state == GORE_REST) || (gore->state == GORE_STUCK)) && (gore->scene == sScene) && (Math_Vec3f_DistXYZ(&gore->pos, pos) < (radius * 1.15f))) {
            LetGo(gore, 1.0f);
            gore->bounces = 1;
        }
    }
}

void Gore_RemoveInside(Vec3f* min, Vec3f* max) {
    s32 i;

    for (i = 0; i < MAX_GORE; i++) {
        Gore* gore = &sGore[i];

        if (((gore->state == GORE_STUCK) || (gore->state == GORE_REST)) && (gore->scene == sScene) && (gore->pos.x > min->x) &&
            (gore->pos.x < max->x) && (gore->pos.y > min->y) && (gore->pos.y < max->y) && (gore->pos.z > min->z) &&
            (gore->pos.z < max->z)) {
            LetGo(gore, 1.0f);
        }
    }
}
