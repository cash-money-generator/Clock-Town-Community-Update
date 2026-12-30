#include "base.h"
#include "link.h"
#include "props.h"
#include "sneakers.h"

// A tall, pitch-black shape with a wide hat and glowing red eyes. He turns up in the distance at night, watches Link and walks
// off when he comes closer, faster and faster the closer Link gets. If there's no way out, he walks right through the wall.

#define GONE_DIST 130.0f // Should anyone get this close after all, nothing of him is left.
#define FADE_DIST 90.0f // All of him is there this much further away.
#define WALK_SPEED 5.0f
#define RUN_SPEED 26.0f
#define TOP_SPEED 50.0f // Only to get away from a vehicle
#define HURRY_DIST 700.0f // He starts to hurry when Link is this close,
#define RUN_DIST 280.0f // and runs as fast as he can at this distance.
#define STRIDE 52.0f // For two steps
#define MAX_DROP 220.0f // He jumps down from this height.
#define EYE_TEX_SIZE 32

typedef enum {
    HAT_AWAY,
    HAT_WATCH,
    HAT_LEAVE,
} HatState;

typedef struct {
    Vec3f pos;
    s16 yaw;
    s16 leaveYaw;
    s16 headYaw;
    s16 headTilt;
    f32 speed;
    f32 stride;
    f32 alpha;
    f32 leaveDist; // He leaves when Link gets this close.
    f32 hurry; // 0 to 1
    Vec3f linkPos;
    f32 linkSpeed;
    s16 pathTime;
    f32 fallSpeed;
    s16 time;
    s16 seenTime;
    s16 hiddenTime;
    u8 state;
    u8 isVanishing;
    u8 isInSight;
    u8 isInWall;
} HatMan;

static HatMan sHat;
static HatMan sTheirHats[LINK_PEERS]; // Only one of him, wherever the players are
#define sTheirHat sTheirHats[gLinkPeer]

static HatMan* FindTheirs(void) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if (sTheirHats[i].state != HAT_AWAY) {
            return &sTheirHats[i];
        }
    }
    return NULL;
}
static s16 sWait;
static s16 sTries;
static u8 sWantsView;

static s32 HasLine(PlayState* play, Vec3f* a, f32 aHeight, Vec3f* b, f32 bHeight) {
    CollisionPoly* poly;
    Vec3f from = *a;
    Vec3f to = *b;
    Vec3f hit;
    s32 bgId;

    from.y += aHeight;
    to.y += bHeight;
    return !BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId);
}

static f32 FindFloor(PlayState* play, Vec3f* pos, f32 above) {
    CollisionPoly* poly;
    WaterBox* waterBox;
    Vec3f from = *pos;
    f32 waterY;
    f32 floorY;

    from.y += above;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    if ((floorY <= BGCHECK_Y_MIN) || (COLPOLY_GET_NORMAL(poly->normal.y) < 0.75f)) {
        return BGCHECK_Y_MIN;
    }
    if (WaterBox_GetSurface1(play, &play->colCtx, pos->x, pos->z, &waterY, &waterBox) && (waterY > (floorY + 8.0f))) {
        return BGCHECK_Y_MIN;
    }
    return floorY;
}

// Not on top of a stall or a crate
static s32 IsOpenGround(PlayState* play, Vec3f* pos) {
    s32 i;

    for (i = 0; i < 6; i++) {
        s16 yaw = i * (0x10000 / 6);
        Vec3f side = *pos;

        side.x += Math_SinS(yaw) * 45.0f;
        side.z += Math_CosS(yaw) * 45.0f;
        if (fabsf(FindFloor(play, &side, 40.0f) - pos->y) > 16.0f) {
            return false;
        }
    }
    return true;
}

static s32 IsInPicture(PlayState* play, Vec3f* pos);

static s32 IsVisible(PlayState* play, Player* player) {
    return HasLine(play, &sHat.pos, 74.0f, &player->actor.world.pos, 45.0f) ||
           (IsInPicture(play, &sHat.pos) && HasLine(play, &sHat.pos, 74.0f, &play->view.eye, 0.0f));
}

static s32 IsInPicture(PlayState* play, Vec3f* pos) {
    Vec3f middle = *pos;

    middle.y += 45.0f;
    return Camera_CanSee(play, &middle, 20.0f, 5000.0f);
}

static void Appear(PlayState* play, Player* player) {
    f32 dist = MAX(1250.0f - (sTries * 5.0f), 560.0f) + (Rand_ZeroOne() * 90.0f);
    s16 yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    Vec3f pos = player->actor.world.pos;
    f32 floorY;

    if (sTries == 0) {
        sWantsView = Rand_ZeroOne() < 0.6f;
    }
    if (++sTries > 320) {
        // No room for him here
        sTries = 0;
        sWait = 200;
        return;
    }
    pos.x += Math_SinS(yaw) * dist;
    pos.z += Math_CosS(yaw) * dist;
    if ((sTries < 200) && (IsInPicture(play, &pos) != sWantsView)) {
        return;
    }
    floorY = FindFloor(play, &pos, 150.0f);
    if ((floorY <= BGCHECK_Y_MIN) || (fabsf(floorY - player->actor.world.pos.y) > 260.0f)) {
        return;
    }
    pos.y = floorY;
    if (!HasLine(play, &pos, 74.0f, &player->actor.world.pos, 45.0f) || !IsOpenGround(play, &pos)) {
        return;
    }

    bzero(&sHat, sizeof(sHat));
    sTries = 0;
    sHat.state = HAT_WATCH;
    sHat.pos = pos;
    sHat.yaw = yaw + 0x8000;
    sHat.headTilt = (Rand_ZeroOne() < 0.5f) ? 0x600 : -0x600;
    sHat.leaveDist = CLAMP(dist - 110.0f, 480.0f, 800.0f);
    sHat.linkPos = player->actor.world.pos;
    sHat.isInSight = true;
}

static void Disappear(void) {
    sHat.state = HAT_AWAY;
    sWait = 600 + (s16)(Rand_ZeroOne() * 900.0f); // 30 to 75 seconds
}

static s32 IsWalkable(PlayState* play, Vec3f* from, Vec3f* to, f32 climb) {
    f32 floorY = FindFloor(play, to, climb);

    // Over the edge, if there is one
    to->y = MAX(floorY, from->y);
    if ((floorY <= BGCHECK_Y_MIN) || ((floorY - from->y) > climb) || ((from->y - floorY) > MAX_DROP) ||
        !HasLine(play, from, 35.0f, to, 35.0f)) {
        return false;
    }
    to->y = floorY;
    return true;
}

// Away from Link, along a free path, and out of sight if possible
static s32 FindPath(PlayState* play, Player* player) {
    s16 away = Math_Vec3f_Yaw(&player->actor.world.pos, &sHat.pos);
    f32 reach = MAX(130.0f, sHat.speed * 8.0f);
    f32 best = -1.0f;
    s32 i;

    for (i = -7; i <= 7; i++) {
        s16 yaw = away + (i * 0xA00);
        s16 turn = yaw - sHat.leaveYaw;
        Vec3f half = sHat.pos;
        Vec3f end = sHat.pos;
        f32 score = 8.0f - ABS_ALT(i);

        if (sHat.pathTime > 0) {
            score += 4.0f - (ABS_ALT(turn) * (4.0f / 0x8000)); // No zigzagging
        }
        half.x += Math_SinS(yaw) * reach;
        half.z += Math_CosS(yaw) * reach;
        end.x += Math_SinS(yaw) * reach * 2.2f;
        end.z += Math_CosS(yaw) * reach * 2.2f;
        if (!IsWalkable(play, &sHat.pos, &half, 60.0f)) {
            continue;
        }
        if (IsWalkable(play, &half, &end, 90.0f)) {
            score += 6.0f;
            if (!HasLine(play, &end, 60.0f, &player->actor.world.pos, 45.0f)) {
                score += 6.0f;
            }
        }
        if (score > best) {
            best = score;
            sHat.leaveYaw = yaw;
        }
    }
    sHat.pathTime = 1;
    return best >= 0.0f;
}

// Nowhere left to go: he just walks on, wall or not.
static void EnterWall(Player* player) {
    sHat.isInWall = true;
    sHat.leaveYaw = Math_Vec3f_Yaw(&player->actor.world.pos, &sHat.pos);
}

static void Leave(PlayState* play, Player* player) {
    sHat.state = HAT_LEAVE;
    sHat.time = 0;
    sHat.pathTime = 0;
    if (!FindPath(play, player)) {
        EnterWall(player);
    }
}

static f32 GetRunning(void) {
    return CLAMP((sHat.speed - WALK_SPEED) / (RUN_SPEED - WALK_SPEED), 0.0f, 1.0f);
}

static void Walk(PlayState* play, Player* player, f32 dist) {
    f32 climb = 30.0f + sHat.speed;
    f32 speed;
    f32 floorY;
    s16 turn;
    Vec3f next;
    Vec3f ahead;

    Math_StepToF(&sHat.hurry, CLAMP((HURRY_DIST - dist) / (HURRY_DIST - RUN_DIST), 0.0f, 1.0f), 0.1f);
    speed = WALK_SPEED + (sHat.hurry * (RUN_SPEED - WALK_SPEED));
    if (dist < 450.0f) {
        speed = MAX(speed, MIN((sHat.linkSpeed * 1.1f) + 2.0f, TOP_SPEED));
    }

    if (!sHat.isInWall && (++sHat.pathTime > 3)) {
        s16 fromLink = sHat.leaveYaw - Math_Vec3f_Yaw(&player->actor.world.pos, &sHat.pos);
        f32 reach = MAX(70.0f, sHat.speed * 5.0f);

        ahead = sHat.pos;
        ahead.x += Math_SinS(sHat.leaveYaw) * reach;
        ahead.z += Math_CosS(sHat.leaveYaw) * reach;
        if ((ABS_ALT(fromLink) > 0x4C00) || !IsWalkable(play, &sHat.pos, &ahead, MAX(climb, 45.0f))) {
            if (!FindPath(play, player)) {
                EnterWall(player);
            }
        } else {
            sHat.pathTime = 1;
        }
    }

    turn = sHat.leaveYaw - sHat.yaw;
    Math_SmoothStepToS(&sHat.yaw, sHat.leaveYaw, 4, 0x800 + (s16)(sHat.hurry * 0x1000), 0x100);
    if (ABS_ALT(turn) > 0x3800) {
        speed = 0.0f;
    } else if (ABS_ALT(turn) > 0x1800) {
        speed *= 0.6f;
    }
    Math_StepToF(&sHat.speed, speed, (speed > sHat.speed) ? 0.5f + (sHat.hurry * 1.5f) + (sHat.linkSpeed * 0.06f) : 2.5f);

    next = sHat.pos;
    next.x += Math_SinS(sHat.yaw) * sHat.speed;
    next.z += Math_CosS(sHat.yaw) * sHat.speed;
    floorY = FindFloor(play, &next, climb);
    if ((floorY <= BGCHECK_Y_MIN) || ((floorY - sHat.pos.y) > climb) || ((sHat.pos.y - floorY) > (MAX_DROP * 1.5f))) {
        if (!sHat.isInWall) {
            // The next step leads nowhere. Try another way, and otherwise the wall.
            sHat.speed *= 0.5f;
            if (!FindPath(play, player)) {
                EnterWall(player);
            }
            return;
        }
        floorY = sHat.pos.y;
    }
    next.y = sHat.pos.y;
    if ((sHat.fallSpeed > 0.0f) || ((next.y - floorY) > climb)) {
        sHat.fallSpeed += 3.0f;
        next.y -= sHat.fallSpeed;
        if (next.y <= floorY) {
            next.y = floorY;
            sHat.fallSpeed = 0.0f;
        }
    } else {
        Math_SmoothStepToF(&next.y, floorY, 0.5f, 12.0f + sHat.speed, 0.5f);
    }
    if (!sHat.isInWall && !HasLine(play, &sHat.pos, 35.0f, &next, 35.0f)) {
        EnterWall(player);
    }
    sHat.pos = next;
    sHat.stride += MIN(sHat.speed / (STRIDE + (GetRunning() * 52.0f)), 0.27f);
}

void HatMan_Update(PlayState* play, s32 isHaunting) {
    Player* player = (Player*)Link_GetNearest(play, &sHat.pos);
    s16 toLink;
    s16 look;
    f32 dist;
    f32 most;

    isHaunting = isHaunting && gSaveContext.save.isNight && Army_HasSky(play) && (play->csCtx.state == CS_STATE_IDLE) &&
                 (play->transitionTrigger == TRANS_TRIGGER_OFF);
    if (sHat.state == HAT_AWAY) {
        if (isHaunting && (FindTheirs() == NULL) && (DECR(sWait) == 0)) {
            Appear(play, player);
        }
        return;
    }

    dist = Math_Vec3f_DistXZ(&sHat.pos, &player->actor.world.pos);
    sHat.linkSpeed = Math_Vec3f_DistXZ(&sHat.linkPos, &player->actor.world.pos);
    sHat.linkPos = player->actor.world.pos;
    sHat.time++;
    if (((sHat.time % 4) == 0) || !sHat.isInSight) {
        sHat.isInSight = IsVisible(play, player);
    }
    if (sHat.isInSight) {
        sHat.hiddenTime = 0;
        if (IsInPicture(play, &sHat.pos)) {
            sHat.seenTime++;
        }
    } else {
        sHat.hiddenTime++;
    }

    toLink = Math_Vec3f_Yaw(&sHat.pos, &player->actor.world.pos);
    if (sHat.state == HAT_WATCH) {
        Math_SmoothStepToS(&sHat.yaw, toLink, 12, 0x200, 0x20);
        if ((dist < sHat.leaveDist) || (sHat.seenTime > 180) || (sHat.time > 800) || (sHat.hiddenTime > 200) || !isHaunting) {
            Leave(play, player);
        }
    } else {
        Walk(play, player, dist);
        if (sHat.hiddenTime > 10) {
            Disappear(); // Gone, when nobody was looking
            return;
        }
        if ((dist > 1700.0f) || (sHat.time > 500)) {
            sHat.isVanishing = true;
        }
    }
    // He keeps his eyes on Link for as long as his neck lets him.
    look = toLink - sHat.yaw;
    look = (ABS_ALT(look) < 0x5800) ? CLAMP(look, -0x3800, 0x3800) : 0;
    Math_SmoothStepToS(&sHat.headYaw, look, 5, 0x600, 0x40);

    Math_StepToF(&sHat.alpha, sHat.isVanishing ? 0.0f : 255.0f, sHat.isVanishing ? 16.0f : 9.0f);
    // However fast Link comes
    most = ((dist - GONE_DIST) / FADE_DIST) * 255.0f;
    sHat.alpha = CLAMP(sHat.alpha, 0.0f, MAX(most, 0.0f));
    if ((sHat.alpha <= 0.0f) && (sHat.isVanishing || (most <= 0.0f))) {
        Disappear();
    }
}

void HatMan_Describe(void) {
    if (sHat.state != HAT_AWAY) {
        Link_AddShow(SHOW_HATMAN, 0, &sHat, sizeof(sHat));
    }
}

void HatMan_See(u32* words, s32 size) {
    if (size == ((s32)sizeof(HatMan) / 4)) {
        Link_Copy(&sTheirHat, words, size);
    }
}

void HatMan_Unsee(void) {
    sTheirHat.state = HAT_AWAY;
}

void HatMan_Reset(void) {

    bzero(&sHat, sizeof(sHat));
    sTries = 0;
    sWait = 200 + (s16)(Rand_ZeroOne() * 500.0f);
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

            // A round eye with a soft glow around it
            sEyeTex[(y * EYE_TEX_SIZE) + x] = (near > 0.6f) ? 255 : (u8)(near * near * 420.0f);
        }
    }
}

static void DrawPart(GraphicsContext* gfxCtx, s32 isSolid, Gfx* dl) {
    Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
    OPEN_DISPS(gfxCtx);
    if (isSolid) {
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, dl);
    } else {
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
        gSPDisplayList(POLY_XLU_DISP++, dl);
    }
    CLOSE_DISPS(gfxCtx);
}

static Gfx* SetBlack(Gfx* gfx, s32 alpha) {
    // No light and no fog: he stays black, whatever is around him.
    gDPPipeSync(gfx++);
    gSPClearGeometryMode(gfx++, G_CULL_BACK | G_LIGHTING | G_FOG | G_TEXTURE_GEN);
    gSPTexture(gfx++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gDPSetCombineLERP(gfx++, 0, 0, 0, PRIMITIVE, 0, 0, 0, PRIMITIVE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(gfx++, 0, 0, 0, 0, 0, alpha);
    if (alpha == 255) {
        gDPSetRenderMode(gfx++, G_RM_PASS, G_RM_AA_ZB_OPA_SURF2);
    } else {
        gDPSetRenderMode(gfx++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2 | Z_UPD);
    }
    return gfx;
}

static void DrawEyes(PlayState* play, Vec3f* eyes, f32 facing) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    f32 dist = Math_Vec3f_DistXYZ(&play->view.eye, &eyes[0]);
    // Still two red dots from far away
    f32 size = CLAMP(dist * 0.0032f, 1.9f, 3.0f) * (1.0f + (Math_SinS(play->gameplayFrames * 0x500) * 0.06f));
    s32 alpha = sHat.alpha * CLAMP(facing * 3.0f, 0.0f, 1.0f);
    s32 i;

    if (alpha <= 0) {
        return;
    }
    MakeEyeTexture();
    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL25_Xlu(gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG | G_TEXTURE_GEN);
    gSPTexture(POLY_XLU_DISP++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPLoadTextureBlock(POLY_XLU_DISP++, sEyeTex, G_IM_FMT_I, G_IM_SIZ_8b, EYE_TEX_SIZE, EYE_TEX_SIZE, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
    gDPSetCombineLERP(POLY_XLU_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0,
                      COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 45, 30, alpha);
    gDPSetEnvColor(POLY_XLU_DISP++, 210, 0, 0, 255);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    for (i = 0; i < 2; i++) {
        Matrix_Translate(eyes[i].x, eyes[i].y, eyes[i].z, MTXMODE_NEW);
        Matrix_ReplaceRotation(&play->billboardMtxF);
        Matrix_Translate(0.0f, 0.0f, 1.5f, MTXMODE_APPLY); // In front of his face
        Matrix_Scale(size * 0.1f, size * 0.1f, size * 0.1f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
        gSPVertex(POLY_XLU_DISP++, sEyeVtx, 4, 0);
        gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
    }
    gDPPipeSync(POLY_XLU_DISP++);
    CLOSE_DISPS(gfxCtx);
}

static void DrawHatMan(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Vec3f middle = sHat.pos;
    s32 alpha = sHat.alpha;
    s32 isSolid = alpha >= 255;
    f32 walking = CLAMP(sHat.speed / WALK_SPEED, 0.0f, 1.0f);
    f32 running = GetRunning();
    f32 swing = Math_SinF(sHat.stride * 2.0f * M_PIf) * walking;
    f32 legs = swing * (0.33f + (running * 0.35f));
    f32 breath = Math_SinS(play->gameplayFrames * 0x300);
    Vec3f eyes[2];
    Vec3f facing;
    Vec3f toCamera;
    f32 length;
    s32 side;

    middle.y += 45.0f;
    if ((sHat.state == HAT_AWAY) || (alpha <= 0) || !Camera_CanSee(play, &middle, 50.0f, 20000.0f)) {
        return;
    }

    Matrix_Push();
    OPEN_DISPS(gfxCtx);
    if (isSolid) {
        Gfx_SetupDL25_Opa(gfxCtx);
        POLY_OPA_DISP = SetBlack(POLY_OPA_DISP, 255);
    } else {
        Gfx_SetupDL25_Xlu(gfxCtx);
        POLY_XLU_DISP = SetBlack(POLY_XLU_DISP, alpha);
    }

    Matrix_Translate(sHat.pos.x, sHat.pos.y + 39.2f - (SQ(legs) * 11.0f), sHat.pos.z, MTXMODE_NEW);
    Matrix_RotateYS(sHat.yaw, MTXMODE_APPLY);
    for (side = -1; side <= 1; side += 2) {
        Matrix_Push();
        Matrix_Translate(side * 5.2f, 0.0f, 0.0f, MTXMODE_APPLY);
        Matrix_RotateXFApply(legs * side);
        DrawPart(gfxCtx, isSolid, light_hatman_leg_dl);
        Matrix_Pop();
    }
    Matrix_Push();
    Matrix_RotateXFApply(swing * 0.05f);
    DrawPart(gfxCtx, isSolid, light_hatman_skirt_dl);
    Matrix_Pop();

    Matrix_RotateXFApply((walking * 0.06f) + (running * 0.2f));
    Matrix_Push();
    DrawPart(gfxCtx, isSolid, light_hatman_body_dl);
    Matrix_Pop();
    for (side = -1; side <= 1; side += 2) {
        Matrix_Push();
        Matrix_Translate(side * 12.0f, 20.6f + (breath * 0.12f), -0.4f, MTXMODE_APPLY);
        Matrix_RotateXFApply(swing * side * -(0.2f + (running * 0.35f)));
        Matrix_Push();
        DrawPart(gfxCtx, isSolid, light_hatman_arm_dl);
        Matrix_Pop();
        Matrix_Translate(side * 0.8f, -14.4f, 0.0f, MTXMODE_APPLY);
        Matrix_RotateXFApply(-0.08f);
        DrawPart(gfxCtx, isSolid, light_hatman_forearm_dl);
        Matrix_Pop();
    }
    Matrix_Translate(0.0f, 28.6f, 0.0f, MTXMODE_APPLY);
    Matrix_RotateYS(sHat.headYaw, MTXMODE_APPLY);
    Matrix_RotateZS((sHat.state == HAT_WATCH) ? sHat.headTilt : 0, MTXMODE_APPLY);
    for (side = 0; side < 2; side++) {
        // From far away they would run together.
        f32 apart = CLAMP(Math_Vec3f_DistXYZ(&play->view.eye, &sHat.pos) * 0.0034f, 2.2f, 3.4f);
        Vec3f eye = { side ? apart : -apart, 7.4f, 5.4f };

        Matrix_MultVec3f(&eye, &eyes[side]);
    }
    {
        Vec3f origin = { 0.0f, 8.2f, 0.0f };
        Vec3f front = { 0.0f, 8.2f, 1.0f };
        Vec3f a;

        Matrix_MultVec3f(&origin, &a);
        Matrix_MultVec3f(&front, &facing);
        Math_Vec3f_Diff(&facing, &a, &facing);
        Math_Vec3f_Diff(&play->view.eye, &a, &toCamera);
    }
    DrawPart(gfxCtx, isSolid, light_hatman_head_dl);
    if (isSolid) {
        gDPPipeSync(POLY_OPA_DISP++);
    } else {
        gDPPipeSync(POLY_XLU_DISP++);
    }
    length = sqrtf(SQ(toCamera.x) + SQ(toCamera.y) + SQ(toCamera.z)) + 0.01f;
    DrawEyes(play, eyes, ((facing.x * toCamera.x) + (facing.y * toCamera.y) + (facing.z * toCamera.z)) / length);
    CLOSE_DISPS(gfxCtx);
    Matrix_Pop();
}

void HatMan_Draw(PlayState* play) {
    static HatMan sOwn;
    HatMan* theirs = FindTheirs();

    DrawHatMan(play);
    if ((theirs != NULL) && (sHat.state == HAT_AWAY)) {
        sOwn = sHat;
        sHat = *theirs;
        DrawHatMan(play);
        sHat = sOwn;
    }
}
