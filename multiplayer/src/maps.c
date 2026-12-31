#include "global.h"
#include "modding.h"
#include "looks.h"
#include "share.h"
#include "maps.h"

// The others on the small map and on the one in the inventory, each in their own color.

extern MapDisp sMapDisp;
extern u64 gQuestIconLinkHumanFaceTex[];
extern Gfx gCompassArrowDL[];
extern u16 gSceneIdsPerRegion[REGION_MAX][27];
void MapDisp_GetMapTexDim(MapDataRoom* mapDataRoom, s32* width, s32* height);
void MapDisp_GetMapOffset(MapDataRoom* mapDataRoom, s32* offsetX, s32* offsetY);
void MapDisp_GetMapScale(MapDataRoom* mapDataRoom, s32* scale);
s32 MapDisp_IsDataRotated(PlayState* play);

#define NOWHERE (-1)
#define FACE 16

typedef struct {
    s32 scene;
    s32 region; // Of the big map. In a building or a cave it's still the one he came from.
    Vec3f pos;
    s16 yaw;
} Place;

static Place sPlaces[MAX_PLAYERS];
static s32 sOwnRegion = NOWHERE;

static s32 FindRegion(s32 scene) {
    s32 i;
    s32 k;

    for (i = 0; i < REGION_MAX; i++) {
        for (k = 0; (k < 27) && (gSceneIdsPerRegion[i][k] != 0xFFFF); k++) {
            if (gSceneIdsPerRegion[i][k] == scene) {
                return i;
            }
        }
    }
    return NOWHERE;
}

void Maps_SetOwn(s32 scene) {
    s32 region = FindRegion(scene);

    if (region != NOWHERE) {
        sOwnRegion = region;
    }
}

void Maps_SetPlace(s32 peer, s32 scene, f32 x, f32 y, f32 z, s16 yaw) {
    static u8 sIsReady;
    Place* place = &sPlaces[peer];
    s32 i;

    if (!sIsReady) {
        for (i = 0; i < MAX_PLAYERS; i++) {
            sPlaces[i].scene = sPlaces[i].region = NOWHERE;
        }
        sIsReady = true;
    }
    if (scene < 0) {
        if (!IS_THERE(peer)) {
            place->region = NOWHERE; // He left. Otherwise he is only between two areas.
        }
        place->scene = NOWHERE;
        return;
    }
    if (place->scene != scene) {
        s32 region = FindRegion(scene);

        if (region != NOWHERE) {
            place->region = region;
        }
    }
    place->scene = scene;
    place->pos.x = x;
    place->pos.y = y;
    place->pos.z = z;
    place->yaw = yaw;
}

// ---- The small map ----

// The same arrow as our own, which is drawn like this by the game.
static void DrawArrow(PlayState* play, s32 peer) {
    Place* place = &sPlaces[peer];
    MapDataRoom* room = &sMapDisp.mapDataScene->rooms[sMapDisp.curRoom];
    Color_RGBA8 color = Looks_GetTextColor(gLooks[peer].color);
    s32 alpha = play->interfaceCtx.minimapAlpha;
    s32 sign = MapDisp_IsDataRotated(play) ? -1 : 1;
    s32 scale = sMapDisp.mapDataScene->scale;
    s32 offsetX;
    s32 offsetY;
    s32 width;
    s32 height;
    s32 x;
    s32 y;
    s16 rot;

    if (room->mapId == MAP_DATA_NO_MAP) {
        return;
    }
    MapDisp_GetMapOffset(room, &offsetX, &offsetY);
    MapDisp_GetMapTexDim(room, &width, &height);
    if (scale == 0) {
        scale = 20;
    } else if (scale == -1) {
        MapDisp_GetMapScale(room, &scale);
    }
    if (scale == 0) {
        return;
    }
    x = (sign * (s32)((place->pos.x - room->centerX) / scale)) + offsetX;
    y = (sign * (s32)((place->pos.z - room->centerZ) / scale)) + offsetY;
    // Another room can lie outside of the picture. Then he is at the edge of it.
    x = CLAMP(x, -2, width + 2) + sMapDisp.minimapCurX;
    y = CLAMP(y, -2, height + 2) + sMapDisp.minimapCurY;
    if ((x <= 0) || (x >= 0x3FF) || (y <= 0) || (y >= 0x3FF)) {
        return;
    }

    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL42_Overlay(play->state.gfxCtx);
    gSPMatrix(OVERLAY_DISP++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetRenderMode(OVERLAY_DISP++, G_RM_AA_DEC_LINE, G_RM_NOOP2);
    Matrix_Translate(x - 160.0f, 120.0f - y, 0.0f, MTXMODE_NEW);
    Matrix_RotateXFApply(-1.6f);
    rot = (s32)(0x7FFF - place->yaw) / 1024;
    if (sign < 0) {
        rot += 0x7FFF;
    }
    Matrix_RotateYF(rot / 10.0f, MTXMODE_APPLY);
    Matrix_Scale(0.4f, 0.4f, 0.4f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(OVERLAY_DISP++, play->state.gfxCtx);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, color.r, color.g, color.b, alpha);
    gSPDisplayList(OVERLAY_DISP++, gCompassArrowDL);
    CLOSE_DISPS(play->state.gfxCtx);
}

// First, so our own arrow is always on top.
RECOMP_HOOK("MapDisp_Minimap_DrawActors") void Maps_BeforeMiniActors(PlayState* play) {
    s32 i;

    if ((play->roomCtx.curRoom.num == -1) || (sMapDisp.mapDataScene == NULL)) {
        return;
    }
    for (i = 0; i < MAX_PLAYERS; i++) {
        if (IS_THERE(i) && (sPlaces[i].scene == play->sceneId)) {
            DrawArrow(play, i);
        }
    }
}

// ---- The map in the inventory ----

// A face with an edge in his color
static void DrawFace(PlayState* play, s32 peer, s32 x, s32 y) {
    static const s8 sEdge[8][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { -2, 0 }, { 2, 0 }, { 0, -2 }, { 0, 2 } };
    Color_RGBA8 color = Looks_GetTextColor(gLooks[peer].color);
    s32 alpha = play->pauseCtx.alpha;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL39_Opa(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, color.r, color.g, color.b, alpha);
    // Only the shape of the face
    gDPLoadTextureBlock(POLY_OPA_DISP++, gQuestIconLinkHumanFaceTex, G_IM_FMT_RGBA, G_IM_SIZ_16b, FACE, FACE, 0,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    for (i = 0; i < 8; i++) {
        s32 left = x + sEdge[i][0];
        s32 top = y + sEdge[i][1];

        gSPTextureRectangle(POLY_OPA_DISP++, left << 2, top << 2, (left + FACE) << 2, (top + FACE) << 2, G_TX_RENDERTILE,
                            0, 0, 1 << 10, 1 << 10);
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, alpha);
    gSPTextureRectangle(POLY_OPA_DISP++, x << 2, y << 2, (x + FACE) << 2, (y + FACE) << 2, G_TX_RENDERTILE, 0, 0, 1 << 10,
                        1 << 10);
    gDPPipeSync(POLY_OPA_DISP++);
    Gfx_SetupDL42_Opa(play->state.gfxCtx);
    CLOSE_DISPS(play->state.gfxCtx);
}

// While the pages turn, our own face isn't there either.
static s32 IsMapStill(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;

    return (pauseCtx->pageIndex == PAUSE_MAP) && (pauseCtx->mainState == PAUSE_MAIN_STATE_IDLE) &&
           (pauseCtx->state == PAUSE_STATE_MAIN);
}

static PlayState* sWorldPlay;
static PlayState* sDungeonPlay;

RECOMP_HOOK("KaleidoScope_DrawWorldMap") void Maps_BeforeWorldMap(PlayState* play) {
    sWorldPlay = play;
}

RECOMP_HOOK_RETURN("KaleidoScope_DrawWorldMap") void Maps_AfterWorldMap(void) {
    // Where the game puts our own face
    static const u8 sLeft[REGION_MAX] = { 86, 104, 145, 153, 163, 159, 157, 199, 208, 210, 218 };
    static const u8 sTop[REGION_MAX] = { 127, 153, 138, 171, 146, 119, 77, 106, 120, 73, 99 };
    PlayState* play = sWorldPlay;
    u8 counts[REGION_MAX];
    s32 i;

    if ((play == NULL) || !IsMapStill(play)) {
        return;
    }
    bzero(counts, sizeof(counts));
    if (sOwnRegion != NOWHERE) {
        counts[sOwnRegion] = 1;
    }
    for (i = 0; i < MAX_PLAYERS; i++) {
        s32 region = sPlaces[i].region;

        // Next to each other when they are at the same place
        if (IS_THERE(i) && (region != NOWHERE)) {
            DrawFace(play, i, sLeft[region] + (counts[region] * 15), sTop[region]);
            counts[region]++;
        }
    }
}

RECOMP_HOOK("KaleidoScope_DrawDungeonMap") void Maps_BeforeDungeonMap(PlayState* play) {
    sDungeonPlay = play;
}

// Next to the floor that he is on
RECOMP_HOOK_RETURN("KaleidoScope_DrawDungeonMap") void Maps_AfterDungeonMap(void) {
    static const u8 sTop[] = { 67, 81, 95, 109, 123 };
    PlayState* play = sDungeonPlay;
    s32 count = 1;
    s32 i;

    if ((play == NULL) || !IsMapStill(play)) {
        return;
    }
    for (i = 0; i < MAX_PLAYERS; i++) {
        s32 row;

        if (!IS_THERE(i) || (sPlaces[i].scene != play->sceneId)) {
            continue;
        }
        row = FLOOR_INDEX_MAX - MapDisp_GetPlayerStorey((s16)sPlaces[i].pos.y);
        if ((row >= 0) && (row < ARRAY_COUNT(sTop))) {
            DrawFace(play, i, 62 - (count * 15), sTop[row]);
            count++;
        }
    }
}

