#include "base.h"
#include "z64quake.h"

// A second camera that temporarily takes over. The normal one keeps following the player in the background.

static s16 sCamId = CAM_ID_NONE;

void ModCamera_Reset(void) {
    sCamId = CAM_ID_NONE;
}

// A new area can start with a view of its own, which lasts until the player walks. Telling the game to skip it doesn't do
// anything while this camera is in the way, and once it's gone the view may never end. So end it here.
void ModCamera_SkipEntrance(PlayState* play) {
    Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);
    s16 next;

    if ((camera->setting != CAM_SET_START0) && (camera->setting != CAM_SET_START1) && (camera->setting != CAM_SET_START2)) {
        return;
    }
    next = camera->prevSetting;
    if ((next <= CAM_SET_NONE) || (next == CAM_SET_START0) || (next == CAM_SET_START1) || (next == CAM_SET_START2)) {
        next = CAM_SET_NORMAL0;
    }
    Camera_SetStateFlag(camera, CAM_STATE_0 | CAM_STATE_2);
    Camera_UnsetStateFlag(camera, CAM_STATE_10);
    Camera_ChangeSettingFlags(camera, next, 1);
    // The area can still choose another one for this place.
    Camera_SetStateFlag(camera, CAM_STATE_2);
}

void ModCamera_Start(PlayState* play) {
    if (sCamId != CAM_ID_NONE) {
        return;
    }
    sCamId = Play_CreateSubCamera(play);
    if (sCamId == CAM_ID_NONE) {
        return;
    }
    // When a cutscene starts, the game makes a copy of the current camera and lets it follow the same actor. Without one,
    // that crashes.
    Camera_InitFocalActorSettings(Play_GetCamera(play, sCamId), &GET_PLAYER(play)->actor);
    Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STATUS_WAIT);
    Play_ChangeCameraStatus(play, sCamId, CAM_STATUS_ACTIVE);
}

void ModCamera_Set(PlayState* play, Vec3f* at, Vec3f* eye, f32 fov) {
    CollisionPoly* poly;
    Vec3f hit;
    Vec3f pos = *eye;
    s32 bgId;

    if ((sCamId == CAM_ID_NONE) || (play->activeCamId != sCamId)) {
        return;
    }

    // Don't look through walls.
    if (BgCheck_EntityLineTest1(&play->colCtx, at, eye, &hit, &poly, true, true, true, true, &bgId)) {
        pos.x = hit.x + ((at->x - hit.x) * 0.08f);
        pos.y = hit.y + ((at->y - hit.y) * 0.08f);
        pos.z = hit.z + ((at->z - hit.z) * 0.08f);
    }
    // Looking straight down would leave the camera without a direction.
    if ((fabsf(pos.x - at->x) + fabsf(pos.z - at->z)) < 1.0f) {
        pos.x += 1.0f;
    }
    Play_SetCameraAtEye(play, sCamId, at, &pos);
    Play_SetCameraFov(play, sCamId, fov);
}

// The game's own shaking is for its own camera, and wouldn't be seen through this one. It also works while everything else is
// frozen.
void ModCamera_Shake(PlayState* play, s32 up, s32 side, s32 roll, s32 time) {
    s16 quake;

    if ((sCamId == CAM_ID_NONE) || (play->activeCamId != sCamId)) {
        return;
    }
    quake = Quake_Request(Play_GetCamera(play, sCamId), QUAKE_TYPE_3);
    Quake_SetSpeed(quake, 25000);
    Quake_SetPerturbations(quake, up, side, 0, roll);
    Quake_SetDuration(quake, time);
}

// The same for whichever camera is used right now
void ModCamera_ShakeAny(PlayState* play, s32 up, s32 side, s32 roll, s32 time) {
    s16 quake = Quake_Request(GET_ACTIVE_CAM(play), QUAKE_TYPE_3);

    Quake_SetSpeed(quake, 25000);
    Quake_SetPerturbations(quake, up, side, 0, roll);
    Quake_SetDuration(quake, time);
}

void ModCamera_End(PlayState* play) {
    if (sCamId == CAM_ID_NONE) {
        return;
    }
    if (play->activeCamId == sCamId) {
        ModCamera_SkipEntrance(play);
        Play_CopyCamera(play, CAM_ID_MAIN, sCamId);
        Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STATUS_ACTIVE);
    } else {
        // A cutscene has already taken over, and would return to this camera when it's done.
        CutsceneManager_SetReturnCamera(CAM_ID_MAIN);
    }
    Play_ClearCamera(play, sCamId);
    sCamId = CAM_ID_NONE;
}
