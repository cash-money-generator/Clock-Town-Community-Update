#include "attack_all_npcs.h"

// A second camera that temporarily takes over. The normal one keeps following the player in the background.

static s16 sCamId = CAM_ID_NONE;

void ModCamera_Reset(void) {
    sCamId = CAM_ID_NONE;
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

void ModCamera_End(PlayState* play) {
    if (sCamId == CAM_ID_NONE) {
        return;
    }
    if (play->activeCamId == sCamId) {
        Play_CopyCamera(play, CAM_ID_MAIN, sCamId);
        Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STATUS_ACTIVE);
    } else {
        // A cutscene has already taken over, and would return to this camera when it's done.
        CutsceneManager_SetReturnCamera(CAM_ID_MAIN);
    }
    Play_ClearCamera(play, sCamId);
    sCamId = CAM_ID_NONE;
}
