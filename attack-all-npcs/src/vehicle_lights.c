#include "attack_all_npcs.h"
#include "carve.h"
#include "vehicle_lights.h"

// The game's scenery has its light painted on, so a light can't brighten it. The headlights lay a soft sheet of light
// over the ground instead, and a real light in the middle of it falls on people.

#define BEAM_ROWS 21
#define BEAM_COLUMNS 7
#define BEAM_STEP 20.5f
#define BEAM_SCALE 8.0f

static LightNode* sLightNode;
static LightInfo sLightInfo;
static f32 sLevel; // 0 to 1: how far the lamps have come on
static s32 sIsBeamShown;

static f32 GetGround(PlayState* play, f32 x, f32 y, f32 z, f32* slopeX, f32* slopeZ) {
    CollisionPoly* poly = NULL;
    s32 bgId = BGCHECK_SCENE;
    Vec3f pos;
    f32 found;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    found = BgCheck_EntityRaycastFloor5(&play->colCtx, &poly, &bgId, &GET_PLAYER(play)->actor, &pos);
    *slopeX = *slopeZ = 0.0f;
    if ((poly != NULL) && (poly->normal.y > 0x1000)) {
        *slopeX = -(f32)poly->normal.x / poly->normal.y;
        *slopeZ = -(f32)poly->normal.z / poly->normal.y;
    }
    return found;
}

static s32 HitsWall(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit) {
    CollisionPoly* poly = NULL;
    s32 bgId;

    return BgCheck_EntityLineTest1(&play->colCtx, from, to, hit, &poly, true, false, false, true, &bgId);
}

// beam begin
typedef struct BeamPoint {
    Vec3f pos; // In the world, on the ground or a wall
    f32 dist;  // Ahead of the lamp
    f32 side;  // To the left of it
    f32 up;    // Up a wall
    f32 slopeX;
    f32 slopeZ;
    f32 alpha; // 0 to 1
} BeamPoint;

static BeamPoint sBeam[BEAM_ROWS][BEAM_COLUMNS];
static f32 sBeamRaise[BEAM_ROWS][BEAM_COLUMNS];
static f32 sBeamAlpha[BEAM_ROWS][BEAM_COLUMNS];

static const f32 sColumnSide[BEAM_COLUMNS] = { 1.0f, 0.7f, 0.36f, 0.0f, -0.36f, -0.7f, -1.0f };
static const f32 sColumnAlpha[BEAM_COLUMNS] = { 0.0f, 0.45f, 0.87f, 1.0f, 0.87f, 0.45f, 0.0f };

#define BEAM_REACH ((BEAM_ROWS * BEAM_STEP * 1.1f) + 60.0f) // As far as it can look

static f32 GetRowAlpha(f32 dist) {
    static const f32 sDist[] = { 0.0f, 25.0f, 60.0f, 110.0f, 170.0f, 240.0f, 320.0f, 410.0f };
    static const f32 sAlpha[] = { 0.0f, 0.75f, 1.0f, 0.95f, 0.75f, 0.48f, 0.2f, 0.0f };
    s32 i;

    for (i = 1; i < 8; i++) {
        if (dist <= sDist[i]) {
            return sAlpha[i - 1] +
                   ((sAlpha[i] - sAlpha[i - 1]) * (dist - sDist[i - 1]) / (sDist[i] - sDist[i - 1]));
        }
    }
    return 0.0f;
}

// How far a point has to be raised, so that no edge between it and its neighbor sticks out. Each of the two lies on a
// flat piece of ground; where the neighbor's piece would be higher over here, the edge may be right next to the point.
static f32 GetRaise(const BeamPoint* point, const BeamPoint* other) {
    f32 raise = (other->pos.y + (other->slopeX * (point->pos.x - other->pos.x)) +
                 (other->slopeZ * (point->pos.z - other->pos.z))) -
                point->pos.y;

    // Up a wall or beyond an edge there is nothing to stay above.
    if ((other->up > 0.0f) || (other->alpha < 0.0f)) {
        return 0.0f;
    }
    return CLAMP(raise, 0.0f, 25.0f);
}

// Follows the ground away from the lamp in small steps, column by column, and climbs the first wall it meets.
static void BuildBeam(PlayState* play, const Vec3f* lamp, f32 floorY, s16 yaw, f32 halfWidth, s32 isNew) {
    f32 sin = Math_SinS(yaw);
    f32 cos = Math_CosS(yaw);
    s32 column;
    s32 row;

    for (column = 0; column < BEAM_COLUMNS; column++) {
        f32 startX = sColumnSide[column] * halfWidth;
        f32 slope = sColumnSide[column] * 0.42f; // How fast the beam spreads
        f32 wallDist = 10000.0f;
        f32 slopeX = 0.0f;
        f32 slopeZ = 0.0f;
        f32 y = floorY;
        Vec3f from = *lamp;
        s32 isLost = false;

        for (row = 0; row < BEAM_ROWS; row++) {
            BeamPoint* point = &sBeam[row][column];
            f32 dist = row * BEAM_STEP;
            f32 up = 0.0f;
            f32 fade = 1.0f;

            if (dist < wallDist) {
                f32 side = startX + (slope * dist);

                point->pos.x = lamp->x + (cos * side) + (sin * dist);
                point->pos.z = lamp->z - (sin * side) + (cos * dist);
                if (!isLost) {
                    f32 found = GetGround(play, point->pos.x, y + 35.0f, point->pos.z, &slopeX, &slopeZ);

                    // Nothing to shine on past an edge
                    if (found < (y - 40.0f)) {
                        isLost = true;
                    } else {
                        y = found;
                    }
                }
                // Look for walls above the ground, or every step of a staircase would be one.
                if (!isLost && ((row & 1) == 0)) {
                    Vec3f to = point->pos;
                    f32 hitDist;

                    to.y = y + 28.0f;
                    if (row == 0) {
                        to.y = lamp->y;
                    }
                    if (HitsWall(play, &from, &to, &point->pos)) {
                        hitDist = ((point->pos.x - lamp->x) * sin) + ((point->pos.z - lamp->z) * cos) - 2.0f;
                        wallDist = CLAMP(hitDist, 1.0f, dist);
                    }
                    from = to;
                }
            }
            if (dist > wallDist) {
                up = (dist - wallDist) * 0.6f;
                dist = wallDist;
                // Too high for the beam
                fade = CLAMP_MIN(1.0f - (up / 90.0f), 0.0f);
                up = CLAMP_MAX(up, 90.0f);
            }
            point->dist = dist;
            point->side = startX + (slope * dist);
            point->pos.x = lamp->x + (cos * point->side) + (sin * dist);
            point->pos.y = y + up;
            point->pos.z = lamp->z - (sin * point->side) + (cos * dist);
            point->up = up;
            point->slopeX = slopeX;
            point->slopeZ = slopeZ;
            point->alpha = isLost ? -1.0f : (GetRowAlpha(row * BEAM_STEP) * sColumnAlpha[column] * fade);
        }
        // The wall was found one step late
        for (row = 1; row < BEAM_ROWS; row++) {
            BeamPoint* point = &sBeam[row][column];

            if (point->dist > wallDist) {
                point->dist = wallDist;
                point->side = startX + (slope * wallDist);
                point->pos.x = lamp->x + (cos * point->side) + (sin * wallDist);
                point->pos.z = lamp->z - (sin * point->side) + (cos * wallDist);
            }
        }
    }

    for (row = 0; row < BEAM_ROWS; row++) {
        for (column = 0; column < BEAM_COLUMNS; column++) {
            BeamPoint* point = &sBeam[row][column];
            f32* raise = &sBeamRaise[row][column];
            f32* alpha = &sBeamAlpha[row][column];
            f32 target = 0.0f;

            if (row > 0) {
                target = MAX(target, GetRaise(point, &sBeam[row - 1][column]));
            }
            if (row < (BEAM_ROWS - 1)) {
                target = MAX(target, GetRaise(point, &sBeam[row + 1][column]));
            }
            if (column > 0) {
                target = MAX(target, GetRaise(point, &sBeam[row][column - 1]));
            }
            if (column < (BEAM_COLUMNS - 1)) {
                target = MAX(target, GetRaise(point, &sBeam[row][column + 1]));
            }
            // Up at once, but down slowly
            *raise = (isNew || (target > *raise)) ? target : (*raise + ((target - *raise) * 0.3f));
            // No sudden changes in the light either
            target = CLAMP_MIN(point->alpha, 0.0f);
            *alpha = isNew ? target : (*alpha + ((target - *alpha) * 0.5f));
        }
    }
}
// beam end


// 1 from an hour after nightfall until an hour before morning, and 0 by day
static f32 GetNight(void) {
    f32 fromMidnight = ABS_ALT((s16)gSaveContext.save.time);

    return CLAMP((16384.0f - fromMidnight) / 2731.0f, 0.0f, 1.0f);
}

static void DrawBeam(PlayState* play, const Vec3f* lamp, s16 yaw, f32 halfWidth, f32 level) {
    f32 slopeX;
    f32 slopeZ;
    f32 floorY = GetGround(play, lamp->x, lamp->y + 5.0f, lamp->z, &slopeX, &slopeZ);
    f32 height = lamp->y - floorY;
    f32 sin = Math_SinS(yaw);
    f32 cos = Math_CosS(yaw);
    Vtx* vtx;
    s32 row;
    s32 column;

    // Weaker the higher the lamps are above the ground, such as during a jump
    if (height > 160.0f) {
        sIsBeamShown = false;
        return;
    }
    level *= 1.0f - (CLAMP_MIN(height - 40.0f, 0.0f) / 120.0f);
    Carve_BeginNear(play, lamp, BEAM_REACH);
    BuildBeam(play, lamp, floorY, yaw, halfWidth, !sIsBeamShown);
    Carve_EndNear(play);
    sIsBeamShown = true;

    vtx = GRAPH_ALLOC(play->state.gfxCtx, BEAM_ROWS * BEAM_COLUMNS * sizeof(Vtx));
    for (row = 0; row < BEAM_ROWS; row++) {
        for (column = 0; column < BEAM_COLUMNS; column++) {
            BeamPoint* point = &sBeam[row][column];
            Vtx* v = &vtx[(row * BEAM_COLUMNS) + column];
            f32 x = point->pos.x;
            f32 y = point->pos.y + sBeamRaise[row][column] + 0.6f;
            f32 z = point->pos.z;
            f32 dx = play->view.eye.x - x;
            f32 dy = play->view.eye.y - y;
            f32 dz = play->view.eye.z - z;
            f32 eyeDist = CLAMP_MIN(sqrtf(SQ(dx) + SQ(dy) + SQ(dz)), 1.0f);
            // Straight towards the camera, where it looks just the same but the ground can't get in front of it
            f32 pull = CLAMP_MAX((8.0f + (eyeDist * 0.08f)) / eyeDist, 0.3f);

            x += (dx * pull) - lamp->x;
            y += (dy * pull) - floorY;
            z += (dz * pull) - lamp->z;
            v->v.ob[0] = ((x * cos) - (z * sin)) * BEAM_SCALE;
            v->v.ob[1] = y * BEAM_SCALE;
            v->v.ob[2] = ((x * sin) + (z * cos)) * BEAM_SCALE;
            v->v.flag = 0;
            v->v.tc[0] = v->v.tc[1] = 0;
            v->v.cn[0] = 255;
            v->v.cn[1] = 240;
            v->v.cn[2] = 200;
            v->v.cn[3] = sBeamAlpha[row][column] * level * 105.0f;
        }
    }

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Translate(lamp->x, floorY, lamp->z, MTXMODE_NEW);
    Matrix_RotateYS(yaw, MTXMODE_APPLY);
    Matrix_Scale(1.0f / BEAM_SCALE, 1.0f / BEAM_SCALE, 1.0f / BEAM_SCALE, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    for (row = 0; row < (BEAM_ROWS - 1); row++) {
        gSPVertex(POLY_XLU_DISP++, &vtx[row * BEAM_COLUMNS], BEAM_COLUMNS * 2, 0);
        for (column = 0; column < (BEAM_COLUMNS - 1); column++) {
            gSP2Triangles(POLY_XLU_DISP++, column, column + 1, column + BEAM_COLUMNS, 0, column + 1,
                          column + BEAM_COLUMNS + 1, column + BEAM_COLUMNS, 0);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

// A round glow around a lamp, for whoever looks into it
static void DrawGlow(PlayState* play, const Vec3f* pos, const Vec3f* ahead, f32 size, u8 r, u8 g, u8 b, f32 level) {
    f32 dx = play->view.eye.x - pos->x;
    f32 dy = play->view.eye.y - pos->y;
    f32 dz = play->view.eye.z - pos->z;
    f32 dist = sqrtf(SQ(dx) + SQ(dy) + SQ(dz));
    f32 facing;
    Vtx* vtx;
    s32 i;

    if (dist < 1.0f) {
        return;
    }
    facing = ((dx * ahead->x) + (dy * ahead->y) + (dz * ahead->z)) / dist;
    if (facing <= 0.05f) {
        return;
    }
    vtx = GRAPH_ALLOC(play->state.gfxCtx, 9 * sizeof(Vtx));
    for (i = 0; i < 9; i++) {
        s16 angle = i * 0x2000;

        vtx[i].v.ob[0] = (i == 8) ? 0 : (Math_CosS(angle) * 100.0f);
        vtx[i].v.ob[1] = (i == 8) ? 0 : (Math_SinS(angle) * 100.0f);
        vtx[i].v.ob[2] = 0;
        vtx[i].v.flag = 0;
        vtx[i].v.tc[0] = vtx[i].v.tc[1] = 0;
        vtx[i].v.cn[0] = r;
        vtx[i].v.cn[1] = g;
        vtx[i].v.cn[2] = b;
        vtx[i].v.cn[3] = (i == 8) ? (CLAMP_MAX(facing * 1.5f, 1.0f) * level * 190.0f) : 0;
    }
    OPEN_DISPS(play->state.gfxCtx);
    // Towards the camera, so the lamp itself doesn't cut through it
    Matrix_Translate(pos->x + (dx / dist * 5.0f), pos->y + (dy / dist * 5.0f), pos->z + (dz / dist * 5.0f),
                     MTXMODE_NEW);
    Matrix_ReplaceRotation(&play->billboardMtxF);
    Matrix_Scale(size * 0.01f, size * 0.01f, size * 0.01f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPVertex(POLY_XLU_DISP++, vtx, 9, 0);
    for (i = 0; i < 8; i++) {
        gSP1Triangle(POLY_XLU_DISP++, 8, i, (i + 1) & 7, 0);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void VehicleLights_Stop(PlayState* play) {
    sLevel = 0.0f;
    sIsBeamShown = false;
    if (sLightNode != NULL) {
        LightContext_RemoveLight(play, &play->lightCtx, sLightNode);
        sLightNode = NULL;
    }
}

void VehicleLights_OnPlayDestroy(void) {
    sLightNode = NULL;
}

void VehicleLights_Draw(PlayState* play, s32 isBike, s32 isOn, f32 steer, s32 braking) {
    f32 lampX = isBike ? (Math_SinF(steer) * 11.1f) : 0.0f;
    f32 lampZ = isBike ? (9.5f + (Math_CosF(steer) * 11.1f)) : 66.5f;
    Vec3f local;
    Vec3f lamp;
    Vec3f origin;
    Vec3f ahead;
    Vec3f behind;
    Vec3f lamps[2];
    Vec3f tails[2];
    s32 count = isBike ? 1 : 2;
    f32 level;
    s16 yaw;
    s32 i;

    Math_StepToF(&sLevel, isOn ? 1.0f : 0.0f, 0.2f);
    level = sLevel * GetNight();
    if (level < 0.01f) {
        sIsBeamShown = false;
        if (sLightNode != NULL) {
            LightContext_RemoveLight(play, &play->lightCtx, sLightNode);
            sLightNode = NULL;
        }
        return;
    }

    local.x = local.y = local.z = 0.0f;
    Matrix_MultVec3f(&local, &origin);
    // Only as far as the handlebars are turned
    local.x = isBike ? Math_SinF(steer) : 0.0f;
    local.z = isBike ? Math_CosF(steer) : 1.0f;
    Matrix_MultVec3f(&local, &ahead);
    ahead.x -= origin.x;
    ahead.y -= origin.y;
    ahead.z -= origin.z;
    local.x = 0.0f;
    local.z = -1.0f;
    Matrix_MultVec3f(&local, &behind);
    behind.x -= origin.x;
    behind.y -= origin.y;
    behind.z -= origin.z;
    local.x = lampX;
    local.y = isBike ? 24.5f : 19.5f;
    local.z = lampZ;
    Matrix_MultVec3f(&local, &lamp);
    for (i = 0; i < count; i++) {
        f32 side = (i == 0) ? 1.0f : -1.0f;

        local.x = isBike ? lampX : (side * 26.0f);
        local.y = isBike ? 24.5f : 19.5f;
        local.z = lampZ;
        Matrix_MultVec3f(&local, &lamps[i]);
        local.x = isBike ? 0.0f : (side * 24.0f);
        local.y = isBike ? 27.9f : 27.0f;
        local.z = isBike ? -22.0f : -72.5f;
        Matrix_MultVec3f(&local, &tails[i]);
    }
    yaw = Math_Atan2S_XY(ahead.z, ahead.x);

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);

    // Not on the back wheel or the nose, when the lamps point at the sky or the ground
    if (fabsf(ahead.y) < 0.6f) {
        DrawBeam(play, &lamp, yaw, isBike ? 12.0f : 34.0f, level);
        if (sLightNode == NULL) {
            sLightNode = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
        }
        Lights_PointNoGlowSetInfo(&sLightInfo, lamp.x + (ahead.x * 110.0f), lamp.y + 25.0f,
                                  lamp.z + (ahead.z * 110.0f), 255.0f * level, 240.0f * level, 200.0f * level, 220);
    } else {
        sIsBeamShown = false;
        if (sLightNode != NULL) {
            LightContext_RemoveLight(play, &play->lightCtx, sLightNode);
            sLightNode = NULL;
        }
    }
    for (i = 0; i < count; i++) {
        DrawGlow(play, &lamps[i], &ahead, 17.0f, 255, 245, 215, level);
        DrawGlow(play, &tails[i], &behind, braking ? 15.0f : 9.0f, 255, 30, 20, level * (braking ? 1.0f : 0.6f));
    }
    gDPPipeSync(POLY_XLU_DISP++);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}
