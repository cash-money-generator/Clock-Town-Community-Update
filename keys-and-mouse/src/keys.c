#include "modding.h"
#include "global.h"
#include "recompconfig.h"
#include "recomputils.h"

// Keys of your own for everything that otherwise takes a combination of buttons, and a camera that follows the mouse.
// Works with and without Clock Town Community Update.

RECOMP_IMPORT(".", s32 keys_set(s32 action, const char* name));
RECOMP_IMPORT(".", u32 keys_get(void));
RECOMP_IMPORT(".", u32 triggers_get(void));
RECOMP_IMPORT("*", void recomp_get_mouse_deltas(f32* x, f32* y));
RECOMP_IMPORT("*", void recomp_get_camera_inputs(f32* x, f32* y));

RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SetMouseButtons(u32 buttons));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SetTriggers(u32 triggers));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", u32 AttackNpcs_GetMode(void));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SwitchGun(s32 step));
RECOMP_IMPORT("mm_recomp_attack_all_npcs", void AttackNpcs_SetMouseLook(s32 x, s32 y));

#define NPC_MOD "mm_recomp_attack_all_npcs"
#define TWO_PLAYER_MOD "mm_recomp_multiplayer"

// What AttackNpcs_GetMode says
#define MODE_DRIVING 1
#define MODE_GUN 2
#define MODE_AIMING 4
#define MODE_WHEEL 8
#define MODE_FLYING 16
#define MODE_PASSENGER 32 // Together with driving. He can shoot, and somebody else steers.

typedef enum {
    KEY_ATTACK,
    KEY_AIM,
    KEY_USE,
    KEY_WHEEL,
    KEY_NEXT_GUN,
    KEY_PREV_GUN,
    KEY_RELOAD,
    KEY_CALL,
    KEY_GAS,
    KEY_BRAKE,
    KEY_HANDBRAKE,
    KEY_LOOK_BACK,
    KEY_STARS_UP,
    KEY_STARS_DOWN,
    KEY_STARS_CLEAR,
    KEY_DEBUG,
    KEY_FRIEND,
    KEY_FORWARD,
    KEY_BACK,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_STEER_LEFT,
    KEY_STEER_RIGHT,
    KEY_RISE,
    KEY_SINK,
    KEY_STRAFE,
    KEY_EMOTE,
    KEY_MAX
} Key;

static const char* sSettings[KEY_MAX] = {
    "key_attack",    "key_aim",       "key_use",      "key_wheel",      "key_next_gun", "key_prev_gun",
    "key_reload",    "key_call",      "key_gas",      "key_brake",      "key_handbrake", "key_look_back",
    "key_stars_up",  "key_stars_down", "key_stars_clear", "key_debug",  "key_friend",
    "key_forward",   "key_back",      "key_left",     "key_right",      "key_steer_left", "key_steer_right",
    "key_rise",      "key_sink",      "key_strafe",     "key_emote",
};

static s32 sHasNpcMod;
static s32 sHasFriendMod;
static u32 sHeld;
static u32 sPrevHeld;
static u16 sComboHold; // Both buttons of a combination, one update after the other
static u16 sComboPress;
static s16 sComboStep;
static s16 sEmoteTime; // Updates that its key has been held

#define IS_ON(id) (recomp_get_config_u32(id) == 0)
#define HELD(key) ((sHeld >> (key)) & 1)
#define PRESSED(key) (((sHeld & ~sPrevHeld) >> (key)) & 1)

// One at a time, so that a change in the settings works at once without asking for all of them in every update
static void ReadSetting(s32 key) {
    char* name = recomp_get_config_string(sSettings[key]);

    if (name != NULL) {
        keys_set(key, name);
        recomp_free_config_string(name);
    }
}

static void Hold(Input* input, u16 buttons, s32 isPressed) {
    input->cur.button |= buttons;
    if (isPressed) {
        input->press.button |= buttons;
    }
}

// The game's own keys may send this button for the same key.
static void Release(Input* input, u16 buttons) {
    input->cur.button &= ~buttons;
    input->press.button &= ~buttons;
}

#define STICK_FULL 60
#define STICK_DIAGONAL 43
#define STICK_DEAD 7 // What the game takes off

// As if the stick is pushed that way, unless it already is
static void Push(Input* input, s32 x, s32 y) {
    s32 most = ((x != 0) && (y != 0)) ? STICK_DIAGONAL : STICK_FULL;

    if ((x != 0) && (ABS_ALT(input->cur.stick_x) < most)) {
        input->rel.stick_x = x * most;
        input->cur.stick_x = x * (most + STICK_DEAD);
    }
    if ((y != 0) && (ABS_ALT(input->cur.stick_y) < most)) {
        input->rel.stick_y = y * most;
        input->cur.stick_y = y * (most + STICK_DEAD);
    }
}

static void Combine(u16 hold, u16 press) {
    if (sComboStep == 0) {
        sComboHold = hold;
        sComboPress = press;
        sComboStep = 1;
    }
}

static void UpdateCombo(Input* input) {
    switch (sComboStep) {
        case 0:
            return;
        case 1:
            Hold(input, sComboHold, true);
            break;
        case 2:
            Hold(input, sComboHold, false);
            Hold(input, sComboPress, true);
            break;
        case 3:
            Hold(input, sComboHold, false);
            break;
        default:
            sComboStep = 0;
            return;
    }
    sComboStep++;
}

static void UpdateKeys(PlayState* play, Input* input, u32 mode) {
    s32 isText = Message_GetState(&play->msgCtx) != TEXT_STATE_NONE;
    s32 isPaused = play->pauseCtx.state != PAUSE_STATE_OFF;
    s32 isReload;
    s32 isSteering = (mode & MODE_DRIVING) && !(mode & MODE_PASSENGER);
    u32 mouse = 0;

    if (PRESSED(KEY_DEBUG)) {
        Combine(BTN_L, BTN_START);
    }
    if (sHasFriendMod && PRESSED(KEY_FRIEND)) {
        Combine(BTN_L, BTN_R);
    }
    if (!isSteering) {
        Push(input, HELD(KEY_RIGHT) - HELD(KEY_LEFT), HELD(KEY_FORWARD) - HELD(KEY_BACK));
    }
    if (isPaused) {
        return;
    }
    // R fires a gun and is gas, but its key is the one that reloads. With L it still opens the multiplayer menu.
    isReload = HELD(KEY_RELOAD) && !(input->cur.button & BTN_L);
    if (isReload && (mode & (MODE_DRIVING | MODE_GUN))) {
        Release(input, BTN_R);
    }
    if (isSteering) {
        s32 gas = HELD(KEY_GAS);
        s32 brake = HELD(KEY_BRAKE);

        s32 lean = 0;

        if (mode & MODE_FLYING) {
            // Here those two lean forward and back, and others go up and down.
            lean = gas - brake;
            gas = HELD(KEY_RISE);
            brake = HELD(KEY_SINK);
            if (gas || brake) {
                Release(input, BTN_A);
            }
            if (HELD(KEY_STRAFE)) {
                Release(input, BTN_B);
                Hold(input, BTN_CDOWN, PRESSED(KEY_STRAFE));
            }
        } else if (HELD(KEY_HANDBRAKE)) {
            Hold(input, BTN_CDOWN, PRESSED(KEY_HANDBRAKE));
        }
        Push(input, HELD(KEY_STEER_RIGHT) - HELD(KEY_STEER_LEFT), lean);
        if (gas) {
            Hold(input, BTN_R, PRESSED(KEY_GAS));
        }
        if (brake) {
            Hold(input, BTN_Z, PRESSED(KEY_BRAKE));
        }
        if (HELD(KEY_LOOK_BACK)) {
            Hold(input, BTN_B, PRESSED(KEY_LOOK_BACK));
        }
        if (HELD(KEY_ATTACK)) {
            Hold(input, BTN_CRIGHT, PRESSED(KEY_ATTACK));
        }
        if (PRESSED(KEY_USE)) {
            Hold(input, BTN_CLEFT, true);
        }
    } else {
        if (mode & MODE_PASSENGER) {
            if (PRESSED(KEY_USE)) {
                Hold(input, BTN_CLEFT, true);
            }
            if (HELD(KEY_LOOK_BACK) && !(mode & MODE_GUN)) {
                Hold(input, BTN_B, PRESSED(KEY_LOOK_BACK));
            }
        } else if (HELD(KEY_USE)) {
            Hold(input, BTN_A, PRESSED(KEY_USE));
        }
        if (isText) {
            // Neither the sword nor anything else
        } else if (mode & MODE_GUN) {
            mouse = HELD(KEY_ATTACK) | (HELD(KEY_AIM) << 1);
            if (isReload) { // Held as long as the key, for the executions
                Hold(input, BTN_B, PRESSED(KEY_RELOAD));
            }
            if (PRESSED(KEY_NEXT_GUN)) {
                AttackNpcs_SwitchGun(1);
            } else if (PRESSED(KEY_PREV_GUN)) {
                AttackNpcs_SwitchGun(-1);
            }
        } else if (IS_ON("mouse_sword") && !(mode & MODE_PASSENGER)) {
            if (HELD(KEY_ATTACK)) {
                Hold(input, BTN_B, PRESSED(KEY_ATTACK));
            }
            if (HELD(KEY_AIM)) {
                Hold(input, BTN_Z, PRESSED(KEY_AIM));
            }
        }
        if (sHasNpcMod && HELD(KEY_EMOTE)) {
            // L, and then B as well, opens the wheel with emotes. It closes when this key is let go.
            sEmoteTime = PRESSED(KEY_EMOTE) ? 1 : MIN(sEmoteTime + 1, 10);
            Hold(input, BTN_L, sEmoteTime == 1);
            if (sEmoteTime == 2) {
                Hold(input, BTN_B, true);
            }
        } else if (HELD(KEY_WHEEL)) {
            Hold(input, BTN_L, PRESSED(KEY_WHEEL));
        }
        if (sHasNpcMod && !isText && PRESSED(KEY_CALL)) {
            Combine(BTN_L, BTN_CDOWN);
        }
    }
    if (sHasNpcMod) {
        if (PRESSED(KEY_STARS_UP)) {
            Combine(BTN_L, BTN_DRIGHT);
        } else if (PRESSED(KEY_STARS_DOWN)) {
            Combine(BTN_L, BTN_DLEFT);
        } else if (PRESSED(KEY_STARS_CLEAR)) {
            Combine(BTN_L, BTN_DDOWN);
        }
        AttackNpcs_SetMouseButtons(mouse);
    }
}

// The camera. The game puts it behind him again and again, so where the mouse has pointed it is kept here instead.

#define PITCH_LOWEST -0x0C00
#define PITCH_HIGHEST 0x3400

static u8 sIsWheel;
static Camera* sFreeCamera; // Only when it's the ordinary one, that follows him
static s32 sIsTurned;
static f32 sYaw;
static f32 sPitch;

RECOMP_HOOK("Camera_Normal1") void Keys_OnNormalCamera(Camera* camera) {
    sFreeCamera = camera;
}

RECOMP_HOOK("Camera_Jump2") void Keys_OnJumpCamera(Camera* camera) {
    sFreeCamera = camera;
}

static f32 Wrap(f32 angle) {
    if (angle > 32768.0f) {
        return angle - 65536.0f;
    }
    if (angle < -32768.0f) {
        return angle + 65536.0f;
    }
    return angle;
}

static void TurnCamera(Camera* camera) {
    PlayState* play = camera->play;
    Player* player = GET_PLAYER(play);
    CollisionPoly* poly;
    Vec3f up = { 0.0f, 1.0f, 0.0f };
    Vec3f at = camera->at;
    Vec3f eye;
    Vec3f hit;
    Vec3f view;
    f32 mouseX;
    f32 mouseY;
    f32 stickX;
    f32 stickY;
    f32 x = camera->eyeNext.x - at.x;
    f32 y = camera->eyeNext.y - at.y;
    f32 z = camera->eyeNext.z - at.z;
    f32 flat = sqrtf(SQ(x) + SQ(z));
    f32 dist = sqrtf(SQ(flat) + SQ(y));
    f32 speed = recomp_get_config_double("camera_speed") * 0.01f;
    s16 yaw;
    s16 pitch;
    s32 bgId;

    recomp_get_mouse_deltas(&mouseX, &mouseY);
    recomp_get_camera_inputs(&stickX, &stickY);
    if ((dist < 1.0f) || (fabsf(stickX) > 0.1f) || (fabsf(stickY) > 0.1f) || (player->focusActor != NULL) ||
        (player->stateFlags1 & (PLAYER_STATE1_PARALLEL | PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_100000))) {
        sIsTurned = false;
        return;
    }
    if (!sIsTurned) {
        if ((fabsf(mouseX) + fabsf(mouseY)) < 0.5f) {
            return;
        }
        sIsTurned = true;
        sYaw = Math_Atan2S_XY(z, x);
        sPitch = Math_Atan2S_XY(flat, y);
    }
    if (recomp_get_config_u32("camera_invert") != 0) {
        mouseY = -mouseY;
    }
    sYaw = Wrap(sYaw - (mouseX * 20.0f * speed));
    sPitch = CLAMP(sPitch + (mouseY * 16.0f * speed), PITCH_LOWEST, PITCH_HIGHEST);
    yaw = (s16)(s32)sYaw;
    pitch = (s16)(s32)sPitch;

    eye.x = at.x + (Math_SinS(yaw) * Math_CosS(pitch) * dist);
    eye.y = at.y + (Math_SinS(pitch) * dist);
    eye.z = at.z + (Math_CosS(yaw) * Math_CosS(pitch) * dist);
    camera->eyeNext = eye;
    if (BgCheck_EntityLineTest1(&play->colCtx, &at, &eye, &hit, &poly, true, true, true, true, &bgId)) {
        eye.x = hit.x + ((at.x - hit.x) * 0.08f);
        eye.y = hit.y + ((at.y - hit.y) * 0.08f);
        eye.z = hit.z + ((at.z - hit.z) * 0.08f);
    }
    camera->eye = eye;
    // Which way is forward for the stick, and for everything that asks where the camera looks
    camera->camDir.x = camera->inputDir.x = -pitch;
    camera->camDir.y = camera->inputDir.y = yaw + 0x8000;
    view.x = eye.x + camera->quakeOffset.x;
    view.y = eye.y + camera->quakeOffset.y;
    view.z = eye.z + camera->quakeOffset.z;
    View_LookAt(&play->view, &view, &at, &up);
}

RECOMP_HOOK_RETURN("Camera_Update") void Keys_AfterCamera(void) {
    Camera* camera = sFreeCamera;
    PlayState* play;

    sFreeCamera = NULL;
    if (camera == NULL) {
        return;
    }
    play = camera->play;
    if ((camera != &play->mainCamera) || (play->activeCamId != CAM_ID_MAIN) || (camera->status != CAM_STATUS_ACTIVE)) {
        return;
    }
    if (!IS_ON("mouse_camera") || (play->pauseCtx.state != PAUSE_STATE_OFF) || (GET_PLAYER(play) == NULL)) {
        sIsTurned = false;
        return;
    }
    if (!sIsWheel) { // The mouse chooses a gun there.
        TurnCamera(camera);
    }
}

RECOMP_HOOK("Play_Update") void Keys_BeforePlayUpdate(PlayState* play) {
    static u32 sTime;
    Input* input = CONTROLLER1(&play->state);
    u32 mode = 0;
    s32 i;

    if ((sTime == 0) || (play->gameplayFrames == 0)) {
        sHasNpcMod = recomp_is_dependency_met(NPC_MOD) == DEPENDENCY_STATUS_FOUND;
        sHasFriendMod = recomp_is_dependency_met(TWO_PLAYER_MOD) == DEPENDENCY_STATUS_FOUND;
        for (i = 0; i < KEY_MAX; i++) {
            ReadSetting(i);
        }
        sIsTurned = false;
    }
    sTime++;
    ReadSetting(sTime % KEY_MAX);

    sPrevHeld = sHeld;
    sHeld = keys_get();
    if (sHasNpcMod) {
        mode = AttackNpcs_GetMode();
        AttackNpcs_SetTriggers(triggers_get());
        sIsWheel = (mode & MODE_WHEEL) != 0;
        if ((IS_ON("mouse_camera") && (mode & MODE_DRIVING) && !(mode & MODE_AIMING)) || (sIsWheel && (sHeld & ((1 << KEY_WHEEL) | (1 << KEY_EMOTE))))) {
            f32 x;
            f32 y;

            recomp_get_mouse_deltas(&x, &y);
            AttackNpcs_SetMouseLook((s32)(x * 16.0f), (s32)(y * 16.0f));
        }
    }
    if (gSaveContext.gameMode == GAMEMODE_NORMAL) {
        UpdateKeys(play, input, mode);
        UpdateCombo(input);
    }
}
