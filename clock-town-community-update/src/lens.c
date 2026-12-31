#include "base.h"
#include "lens.h"
#include "lens_models.h"

// Whoever switches the Lens of Truth on and off quickly, a few times in a row, isn't alone the next time. Black shapes stand
// in the red part of the picture and stare. The lens itself doesn't show them, and nobody sees them arrive. They get closer
// the longer it stays on. The time after that everything is normal again.

#define FAST_TIME 40 // On for at most this long, and off for at most this long, is quick.
#define MIN_TOGGLES 3
#define MAX_TOGGLES 6
#define MAX_SHAPES 8
#define FIRST_SHAPES 2
#define GONE_DIST 60.0f
#define FADE_DIST 35.0f
#define CIRCLE_COS 0.891f // The clear circle reaches this far from the middle (27 degrees).
#define EYE_TEX_SIZE 32
#define MIX(from, to, part) ((from) + (((to) - (from)) * (part)))

void Actor_DrawLensOverlay(Gfx** gfxP, s32 lensMaskSize);

typedef struct {
    Vec3f pos;
    Vec3f head;
    f32 height;
    f32 alpha;
    s16 yaw;
    s16 headYaw;
    s16 headPitch;
    s8 mirror;
    u8 shape;
    u8 exists;
} Shape;

#define FIRST_USE_CHANCE 0.5f

static Shape sShapes[MAX_SHAPES];
static s32 sToggles;
static s32 sNeeded;
static s32 sTicks; // Since the lens was last switched on or off
static s32 sTime; // Since they turned up
static s32 sNextTime;
static s32 sCount;
static s16 sSceneId = -1;
static u8 sWasActive;
static u8 sIsHaunted;
static u8 sWasUsed; // At least once since the game was started

static s32 Pick(s32 min, s32 max) {
    s32 pick = min + (s32)(Rand_ZeroOne() * ((max - min) + 1));

    return MIN(pick, max);
}

static void Clear(void) {
    s32 i;

    for (i = 0; i < MAX_SHAPES; i++) {
        sShapes[i].exists = false;
    }
    sIsHaunted = false;
}

static void GetView(PlayState* play, Vec3f* forward) {
    f32 length;

    Math_Vec3f_Diff(&play->view.at, &play->view.eye, forward);
    length = sqrtf(SQ(forward->x) + SQ(forward->y) + SQ(forward->z)) + 0.001f;
    forward->x /= length;
    forward->y /= length;
    forward->z /= length;
}

// In the picture, and not in the clear circle
static s32 IsSeen(PlayState* play, Vec3f* pos, f32 height) {
    Vec3f middle = *pos;
    Vec3f forward;
    Vec3f to;
    f32 dist;

    middle.y += height * 0.5f;
    if (!Camera_CanSee(play, &middle, fabsf(height) * 0.6f, 5000.0f)) {
        return false;
    }
    GetView(play, &forward);
    Math_Vec3f_Diff(&middle, &play->view.eye, &to);
    dist = sqrtf(SQ(to.x) + SQ(to.y) + SQ(to.z)) + 0.001f;
    // All of it has to be in the circle.
    return (((to.x * forward.x) + (to.y * forward.y) + (to.z * forward.z)) / dist) <
           (CIRCLE_COS + CLAMP((fabsf(height) * 0.25f) / dist, 0.0f, 0.1f));
}

static s32 HasLine(PlayState* play, Vec3f* from, Vec3f* to) {
    CollisionPoly* poly;
    Vec3f a = *from;
    Vec3f b = *to;
    Vec3f hit;
    s32 bgId;

    return !BgCheck_EntityLineTest1(&play->colCtx, &a, &b, &hit, &poly, true, false, false, true, &bgId);
}

static s32 FindCeiling(PlayState* play, Vec3f* pos, f32 height, f32* ceilingY) {
    CollisionPoly* poly;
    Vec3f from = *pos;
    Vec3f to = *pos;
    Vec3f hit;
    s32 bgId;

    from.y += 20.0f;
    to.y += height;
    if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, false, false, true, true, &bgId)) {
        return false;
    }
    *ceilingY = hit.y;
    return true;
}

static s32 HasRoom(PlayState* play, Vec3f* pos, f32 height) {
    Vec3f middle = *pos;
    s32 i;

    middle.y += height * 0.6f;
    for (i = 0; i < 4; i++) {
        Vec3f side = middle;

        side.x += Math_SinS(i * 0x4000) * 24.0f;
        side.z += Math_CosS(i * 0x4000) * 24.0f;
        if (!HasLine(play, &middle, &side)) {
            return false;
        }
    }
    for (i = 0; i < MAX_SHAPES; i++) {
        if (sShapes[i].exists && (Math_Vec3f_DistXZ(&sShapes[i].pos, pos) < 70.0f)) {
            return false;
        }
    }
    return true;
}

static s32 Place(PlayState* play, Player* player, Shape* shape, s32 isFirst, f32 closer) {
    f32 near = CLAMP(sCount * 0.14f, 0.0f, 1.0f);
    f32 dist = (MIX(420.0f, 170.0f, near) + (Rand_ZeroOne() * MIX(550.0f, 260.0f, near))) * closer;
    CollisionPoly* poly;
    Vec3f head;
    Vec3f from;
    f32 ceilingY;
    s16 yaw;

    if (isFirst) {
        // Right away, one on each side of the circle
        yaw = Camera_GetCamDirYaw(GET_ACTIVE_CAM(play)) + (((sCount & 1) ? -1 : 1) * Pick(0x1480, 0x1B00));
    } else {
        yaw = Rand_ZeroOne() * 0x10000;
    }
    shape->shape = Pick(0, LENS_SHAPE_HANGING);
    if (shape->shape == LENS_SHAPE_HANGING) {
        shape->shape = LENS_SHAPE_BIG_HEAD; // Only a ceiling makes one hang.
    }
    shape->height = 92.0f + (Rand_ZeroOne() * 55.0f);
    shape->mirror = (Rand_ZeroOne() < 0.5f) ? -1 : 1;
    from = play->view.eye;
    from.x += Math_SinS(yaw) * dist;
    from.z += Math_CosS(yaw) * dist;
    from.y = player->actor.world.pos.y + 70.0f;
    shape->pos = from;
    shape->pos.y = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    if ((shape->pos.y <= BGCHECK_Y_MIN) || (fabsf(shape->pos.y - player->actor.world.pos.y) > 180.0f) ||
        (COLPOLY_GET_NORMAL(poly->normal.y) < 0.75f)) {
        return false;
    }
    if ((Rand_ZeroOne() < 0.5f) && FindCeiling(play, &shape->pos, 280.0f, &ceilingY) &&
        ((ceilingY - shape->pos.y) > 110.0f)) {
        shape->shape = LENS_SHAPE_HANGING;
        shape->pos.y = ceilingY;
        shape->height = MIN(shape->height, (ceilingY - from.y) + 40.0f);
    }
    head = shape->pos;
    head.y += shape->height * ((shape->shape == LENS_SHAPE_HANGING) ? -0.9f : 0.9f);
    if ((Math_Vec3f_DistXZ(&shape->pos, &player->actor.world.pos) < (GONE_DIST + FADE_DIST + 10.0f)) ||
        !HasRoom(play, &shape->pos, (shape->shape == LENS_SHAPE_HANGING) ? -shape->height : shape->height) ||
        !HasLine(play, &play->view.eye, &head)) {
        return false;
    }
    if (!isFirst && IsSeen(play, &shape->pos, (shape->shape == LENS_SHAPE_HANGING) ? -shape->height : shape->height)) {
        return false;
    }
    shape->yaw = Math_Vec3f_Yaw(&shape->pos, &play->view.eye) + Pick(-0x1800, 0x1800);
    shape->alpha = isFirst ? 0.0f : 255.0f;
    shape->headYaw = 0;
    shape->headPitch = 0;
    shape->exists = true;
    sCount++;
    return true;
}

static void Add(PlayState* play, Player* player, s32 isFirst) {
    s32 tries;
    s32 i;

    for (i = 0; i < MAX_SHAPES; i++) {
        if (!sShapes[i].exists) {
            for (tries = 0; tries < (isFirst ? 20 : 12); tries++) {
                // Closer and closer, for small rooms
                if (Place(play, player, &sShapes[i], isFirst, 1.0f - (tries * (isFirst ? 0.04f : 0.065f)))) {
                    return;
                }
            }
            return;
        }
    }
}

static void Stare(PlayState* play, Shape* shape) {
    LensShape* model = &gLensShapes[shape->shape];
    f32 scale = shape->height * 0.001f;
    f32 sin = Math_SinS(shape->yaw);
    f32 cos = Math_CosS(shape->yaw);
    f32 x = model->headPos.x * scale * shape->mirror;
    f32 z = model->headPos.z * scale;
    s16 yaw;

    shape->head.x = shape->pos.x + (x * cos) + (z * sin);
    shape->head.y = shape->pos.y + (model->headPos.y * scale);
    shape->head.z = shape->pos.z + (z * cos) - (x * sin);
    yaw = Math_Vec3f_Yaw(&shape->head, &play->view.eye) - shape->yaw;
    shape->headYaw = CLAMP(yaw, -0x5000, 0x5000);
    // From the head up to the camera is a turn up, whichever side the head is on.
    shape->headPitch = CLAMP(Math_Vec3f_Pitch(&shape->head, &play->view.eye), -0x1C00, 0x1C00);
}

static void UpdateShapes(PlayState* play, Player* player) {
    s32 i;

    for (i = 0; i < MAX_SHAPES; i++) {
        Shape* shape = &sShapes[i];
        f32 sign = (shape->shape == LENS_SHAPE_HANGING) ? -1.0f : 1.0f;
        f32 dist;

        if (!shape->exists) {
            continue;
        }
        Math_StepToF(&shape->alpha, 255.0f, 24.0f);
        dist = Math_Vec3f_DistXZ(&shape->pos, &player->actor.world.pos);
        shape->alpha = MIN(shape->alpha, ((dist - GONE_DIST) / FADE_DIST) * 255.0f);
        if (dist <= GONE_DIST) {
            shape->exists = false;
            continue;
        }
        if (!IsSeen(play, &shape->pos, shape->height * sign)) {
            // Whenever nobody looks, he turns around with Link.
            s16 yaw = Math_Vec3f_Yaw(&shape->pos, &play->view.eye) - shape->yaw;

            if (ABS_ALT(yaw) > 0x2800) {
                shape->yaw += yaw;
            }
        }
        Stare(play, shape);
    }
}

static void CountToggles(PlayState* play, Player* player) {
    s32 isActive = play->actorCtx.lensActive;
    s32 i;

    sTicks++;
    if (sNeeded == 0) {
        sNeeded = Pick(MIN_TOGGLES, MAX_TOGGLES);
    }
    if (isActive && !sWasActive) {
        Clear();
        if (sTicks > FAST_TIME) {
            sToggles = 0;
        }
        // They may also be there the very first time.
        if ((sToggles >= sNeeded) || (!sWasUsed && (Rand_ZeroOne() < FIRST_USE_CHANCE))) {
            sToggles = 0;
            sNeeded = 0;
            sIsHaunted = true;
            sTime = 0;
            sCount = 0;
            sNextTime = Pick(50, 90);
            for (i = 0; i < FIRST_SHAPES; i++) {
                Add(play, player, true);
                sCount = i + 1;
            }
        }
        sWasUsed = true;
        sTicks = 0;
    } else if (!isActive && sWasActive) {
        // The time with them in it doesn't count, so the next one is always a normal one.
        if ((sTicks <= FAST_TIME) && !sIsHaunted) {
            sToggles++;
        } else {
            sToggles = 0;
        }
        sTicks = 0;
    }
    sWasActive = isActive;
}

void Lens_Update(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    if (sSceneId != play->sceneId) {
        sSceneId = play->sceneId;
        Clear();
    }
    CountToggles(play, player);
    if (!sIsHaunted) {
        return;
    }
    if (!play->actorCtx.lensActive) {
        if (play->actorCtx.lensMaskSize == 0) {
            Clear();
        }
        return;
    }
    sTime++;
    if (sTime >= sNextTime) {
        Add(play, player, false);
        sNextTime = sTime + ((sCount > 5) ? Pick(70, 160) : Pick(35, 90));
    }
    UpdateShapes(play, player);
}

// Drawing

static u8 sEyeTex[EYE_TEX_SIZE * EYE_TEX_SIZE] __attribute__((aligned(8)));
static Vtx sEyeVtx[] = {
    VTX(-10, -10, 0, 0, 1024, 0, 0, 0, 255),
    VTX(10, -10, 0, 1024, 1024, 0, 0, 0, 255),
    VTX(10, 10, 0, 1024, 0, 0, 0, 0, 255),
    VTX(-10, 10, 0, 0, 0, 0, 0, 0, 255),
};

static void MakeEyeTexture(void) {
    s32 x;
    s32 y;

    if (sEyeTex[(EYE_TEX_SIZE / 2) * (EYE_TEX_SIZE + 1)] != 0) {
        return;
    }
    for (y = 0; y < EYE_TEX_SIZE; y++) {
        for (x = 0; x < EYE_TEX_SIZE; x++) {
            f32 dx = (x - 15.5f) / 15.0f;
            f32 dy = (y - 15.5f) / 15.0f;
            f32 near = MAX(1.0f - sqrtf(SQ(dx) + SQ(dy)), 0.0f);

            sEyeTex[(y * EYE_TEX_SIZE) + x] = (near > 0.6f) ? 255 : (u8)(near * near * 420.0f);
        }
    }
}

// The way the game does it for things that the lens hides: what's in the circle counts as covered by something very close.
static void CoverCircle(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* gfx;

    OPEN_DISPS(gfxCtx);
    gfx = POLY_XLU_DISP;
    gDPPipeSync(gfx++);
    gDPSetPrimDepth(gfx++, 0, 0);
    gDPSetOtherMode(gfx++,
                    G_AD_DISABLE | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                        G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                    G_AC_THRESHOLD | G_ZS_PRIM | Z_UPD | IM_RD | CVG_DST_SAVE | ZMODE_OPA | FORCE_BL |
                        GBL_c1(G_BL_CLR_BL, G_BL_0, G_BL_CLR_MEM, G_BL_1MA) |
                        GBL_c2(G_BL_CLR_BL, G_BL_0, G_BL_CLR_MEM, G_BL_1MA));
    gDPSetBlendColor(gfx++, 255, 255, 255, 128);
    gDPSetPrimColor(gfx++, 0, 0, 0, 0, 0, 255);
    gDPSetCombineMode(gfx++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    Actor_DrawLensOverlay(&gfx, play->actorCtx.lensMaskSize);
    gDPPipeSync(gfx++);
    gDPSetBlendColor(gfx++, 255, 255, 255, 8);
    POLY_XLU_DISP = gfx;
    CLOSE_DISPS(gfxCtx);
}

static void DrawBlack(PlayState* play, Shape* shape, Vec3f* eyes) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    LensShape* model = &gLensShapes[shape->shape];
    f32 scale = shape->height * 0.001f;

    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_XLU_DISP++);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 0, 0, 0, (s32)shape->alpha);
    if (shape->alpha >= 255.0f) {
        gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_OPA_SURF2);
    } else {
        gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2 | Z_UPD);
    }
    Matrix_Translate(shape->pos.x, shape->pos.y, shape->pos.z, MTXMODE_NEW);
    Matrix_RotateYS(shape->yaw, MTXMODE_APPLY);
    Matrix_Scale(scale * shape->mirror, scale, scale, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
    gSPDisplayList(POLY_XLU_DISP++, model->body);
    Matrix_Translate(model->headPos.x, model->headPos.y, model->headPos.z, MTXMODE_APPLY);
    Matrix_RotateYS(shape->headYaw * shape->mirror, MTXMODE_APPLY);
    Matrix_RotateXS(-shape->headPitch, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
    gSPDisplayList(POLY_XLU_DISP++, model->head);
    Matrix_MultVec3f(&model->eyes[0], &eyes[0]);
    Matrix_MultVec3f(&model->eyes[1], &eyes[1]);
    CLOSE_DISPS(gfxCtx);
}

static void DrawEyes(PlayState* play, Shape* shape, Vec3f* eyes) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    f32 dist = Math_Vec3f_DistXYZ(&play->view.eye, &eyes[0]);
    // The core is less than half of the picture, and the rest glow.
    f32 size = MAX(gLensShapes[shape->shape].eyeSize * shape->height * 0.001f * 2.4f, dist * 0.0055f);
    s32 i;

    OPEN_DISPS(gfxCtx);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 45, 30, (s32)shape->alpha);
    for (i = 0; i < 2; i++) {
        f32 eyeSize = size * 0.1f * (i ? 0.88f : 1.1f);

        Matrix_Translate(eyes[i].x, eyes[i].y, eyes[i].z, MTXMODE_NEW);
        Matrix_ReplaceRotation(&play->billboardMtxF);
        Matrix_Translate(0.0f, 0.0f, size * 0.7f, MTXMODE_APPLY); // In front of the face
        Matrix_Scale(eyeSize, eyeSize, eyeSize, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
        gSPVertex(POLY_XLU_DISP++, sEyeVtx, 4, 0);
        gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
    }
    CLOSE_DISPS(gfxCtx);
}

void Lens_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Vec3f eyes[MAX_SHAPES][2];
    Shape* shapes[MAX_SHAPES];
    s32 count = 0;
    s32 i;

    if (!sIsHaunted || (play->actorCtx.lensMaskSize == 0) || (sSceneId != play->sceneId)) {
        return;
    }
    for (i = 0; i < MAX_SHAPES; i++) {
        Vec3f middle = sShapes[i].pos;

        middle.y += sShapes[i].height * ((sShapes[i].shape == LENS_SHAPE_HANGING) ? -0.5f : 0.5f);
        if (sShapes[i].exists && (sShapes[i].alpha >= 1.0f) &&
            Camera_CanSee(play, &middle, sShapes[i].height * 0.7f, 20000.0f)) {
            shapes[count++] = &sShapes[i];
        }
    }
    if (count == 0) {
        return;
    }

    MakeEyeTexture();
    CoverCircle(play);
    Matrix_Push();
    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL25_Xlu(gfxCtx);
    // No light and no fog: they stay black, whatever is around them.
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG | G_TEXTURE_GEN);
    gSPTexture(POLY_XLU_DISP++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, PRIMITIVE, 0, 0, 0, PRIMITIVE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    for (i = 0; i < count; i++) {
        DrawBlack(play, shapes[i], eyes[i]);
    }
    gDPPipeSync(POLY_XLU_DISP++);
    gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPLoadTextureBlock(POLY_XLU_DISP++, sEyeTex, G_IM_FMT_I, G_IM_SIZ_8b, EYE_TEX_SIZE, EYE_TEX_SIZE, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
    gDPSetCombineLERP(POLY_XLU_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0,
                      COMBINED, 0, 0, 0, COMBINED);
    gDPSetEnvColor(POLY_XLU_DISP++, 210, 0, 0, 255);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    for (i = 0; i < count; i++) {
        DrawEyes(play, shapes[i], eyes[i]);
    }
    gDPPipeSync(POLY_XLU_DISP++);
    CLOSE_DISPS(gfxCtx);
    Matrix_Pop();
}
