#include "base.h"
#include "guns.h"
#include "gun_icons.h"
#include "gun_wheel.h"
#include "emotes.h"
#include "recompconfig.h"

// Tap L to take the guns out or put them away. Hold L for a wheel with all of them, like in GTA: point with the right stick, the
// mouse, or the left stick when Link stands still, and let go. While it points at a gun, C-Left, C-Down or C-Right gives that
// gun to the button, for swapping quickly. The camera keeps its angle for as long as the wheel is open, and until the stick is
// back in the middle.


#define SLOTS (GUN_MAX + 1)
#define HOLD_FRAMES 5
#define RADIUS 58.0f
#define STICK_POINTS 0.5f // From here on the right stick points at something.
#define STICK_RESTS 0.25f
#define SETTLE_FRAMES 12
#define CENTER_X 160
#define CENTER_Y 88

extern u8 gAmmoDigit0Tex[];

// From the top, clockwise
static const u8 sOrder[SLOTS] = { WHEEL_SWORD, GUN_AK, GUN_SHOTGUN, GUN_REVOLVER, GUN_FLAMER, GUN_LAUNCHER };
static const u16 sButtons[QUICK_BUTTONS] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };

static u16 sPressed;
static s16 sHeld;    // Frames, 0 if L isn't held
static u8 sIsUsed;   // For something else, like calling a vehicle
static u8 sHasPointed;
static u8 sIsStanding;
static u8 sWasPushed; // The right stick was already turning the camera when L was pressed.
static u8 sPushTime;  // Frames
static u8 sSettle;    // The wheel is closed, but a stick still points.
static f32 sMouse[2]; // From the add-on, while its own key for the wheel is held
static s32 sSlot;
static f32 sX;
static f32 sY;
static f32 sOpen; // 0 to 1
static f32 sGrow[SLOTS];
static s8 sGiven[QUICK_BUTTONS] = { -1, -1, -1 }; // Chosen with the wheel
static u8 sSetting[QUICK_BUTTONS];

static s32 GetMode(void) {
    return GET_SETTING(u32, "gun_wheel"); // 0: tap and hold, 1: only hold, 2: only tap
}

void GunWheel_Reset(void) {
    sHeld = 0;
    sOpen = 0.0f;
    sIsUsed = true;
    sSettle = 0;
}

void GunWheel_SetMouse(f32 x, f32 y) {
    sMouse[0] = x;
    sMouse[1] = y;
}

f32 GunWheel_GetPush(void) {
    f32 x;
    f32 y;

    ReadCameraStick(&x, &y);
    return sqrtf(SQ(x) + SQ(y));
}

s32 GunWheel_GetQuick(s32 button) {
    s32 setting = (button == 0)   ? GET_SETTING(u32, "gun_c_left")
                  : (button == 1) ? GET_SETTING(u32, "gun_c_down")
                                  : GET_SETTING(u32, "gun_c_right");

    if (setting != sSetting[button]) {
        sSetting[button] = setting;
        sGiven[button] = -1; // The last change counts.
    }
    return CLAMP((sGiven[button] >= 0) ? sGiven[button] : setting, 0, GUN_MAX - 1);
}

// Something else happened while L was held.
void GunWheel_Cancel(void) {
    sHeld = 0;
    sIsUsed = true;
}

void GunWheel_SeeInput(PlayState* play) {
    sPressed = CONTROLLER1(&play->state)->press.button;
}

static s32 FindSlot(s32 what) {
    s32 i;

    for (i = 0; i < SLOTS; i++) {
        if (sOrder[i] == what) {
            return i;
        }
    }
    return 0;
}

s32 GunWheel_IsOpen(void) {
    return (sHeld >= HOLD_FRAMES) && !sIsUsed;
}

// Neither the sticks nor the mouse may turn the camera or the aim then.
s32 GunWheel_HoldsCamera(void) {
    return GunWheel_IsOpen() || (sSettle > 0) || Emotes_HoldsCamera();
}

// The next or previous one in the order of the wheel, without the sword
s32 GunWheel_GetNext(s32 gun, s32 step) {
    s32 slot = FindSlot(gun);

    do {
        slot = (slot + step + SLOTS) % SLOTS;
    } while (sOrder[slot] == WHEEL_SWORD);
    return sOrder[slot];
}

void GunWheel_StartPointing(void) {
    sX = sY = 0.0f;
}

// Changes the slot when a stick or the mouse points at one, clockwise from the top. Returns whether it does.
s32 GunWheel_Point(Input* input, s32 slots, s32 isStanding, s32* current) {
    f32 x;
    f32 y;
    f32 mouseX;
    f32 mouseY;
    f32 length;

    ReadCameraStick(&x, &y);
    ReadMouse(&mouseX, &mouseY);
    if (GET_SETTING(u32, "gun_wheel_mouse") == 0) {
        mouseX = mouseY = 0.0f; // A controller's gyro often counts as a mouse, and would keep moving it.
    }
    if ((sMouse[0] != 0.0f) || (sMouse[1] != 0.0f)) {
        mouseX = sMouse[0];
        mouseY = sMouse[1];
    }
    if ((SQ(x) + SQ(y)) > SQ(STICK_POINTS)) {
        sX = x;
        sY = y; // Down is positive, unlike on the left stick.
    } else if ((fabsf(mouseX) + fabsf(mouseY)) > 0.5f) {
        sX += mouseX * 0.02f;
        sY += mouseY * 0.02f;
    } else if (isStanding && ((SQ(input->cur.stick_x) + SQ(input->cur.stick_y)) > SQ(28))) {
        sX = input->cur.stick_x / 60.0f;
        sY = -input->cur.stick_y / 60.0f;
    } else {
        return false;
    }
    length = sqrtf(SQ(sX) + SQ(sY));
    if (length > 1.0f) {
        sX /= length;
        sY /= length;
    }
    if (length > 0.35f) {
        s16 angle = Math_Atan2S(sX, -sY); // 0 is up, clockwise
        s32 slot = (((u16)angle + (0x8000 / slots)) & 0xFFFF) / (0x10000 / slots);

        slot %= slots;
        if (slot != *current) {
            *current = slot;
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        }
        return true;
    }
    return false;
}

WheelAction GunWheel_Update(PlayState* play, s32 canUse, s32 current, s32* pick) {
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);
    WheelAction action = WHEEL_NOTHING;
    s32 isHeld = canUse && CHECK_BTN_ALL(input->cur.button, BTN_L);
    f32 stickX;
    f32 stickY;
    s32 i;

    sPushTime = (GunWheel_GetPush() > STICK_RESTS) ? MIN(sPushTime + 1, 100) : 0;
    if (isHeld) {
        if (CHECK_BTN_ALL(sPressed, BTN_L)) {
            sHeld = 1;
            sIsUsed = false;
            sHasPointed = false;
            sSlot = FindSlot(current);
            sX = sY = 0.0f;
            sIsStanding = player->speedXZ < 1.0f;
            sWasPushed = sPushTime > 3; // Otherwise both at once, for the wheel
            sSettle = 0;
        } else if (sHeld > 0) {
            sHeld++;
            sWasPushed &= sPushTime > 0;
            if ((sHeld < HOLD_FRAMES) && (GetMode() != 2) && !sWasPushed && (GunWheel_GetPush() > STICK_POINTS)) {
                sHeld = HOLD_FRAMES; // Already pointing, so it opens right away.
            }
            sIsUsed |= (GetMode() == 2) && (sHeld >= HOLD_FRAMES); // No wheel
        }
    }
    if ((sHeld > 0) && !sIsUsed) {
        ReadCameraStick(&stickX, &stickY);
        if (sPressed & (BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT)) {
            sIsUsed = true; // For the wanted level
        } else if ((sPressed & (BTN_CLEFT | BTN_CDOWN | BTN_CRIGHT)) && (fabsf(stickX) < 0.3f) && (fabsf(stickY) < 0.3f)) {
            if (!sHasPointed) {
                sIsUsed = true; // For a vehicle
            } else if (sOrder[sSlot] != WHEEL_SWORD) {
                for (i = 0; i < QUICK_BUTTONS; i++) {
                    if (CHECK_BTN_ALL(sPressed, sButtons[i])) {
                        s32 before = GunWheel_GetQuick(i);
                        s32 k;

                        // Swaps places with the button that already had it
                        for (k = 0; k < QUICK_BUTTONS; k++) {
                            if (GunWheel_GetQuick(k) == sOrder[sSlot]) {
                                sGiven[k] = before;
                            }
                        }
                        sGiven[i] = sOrder[sSlot];
                        Audio_PlaySfx(NA_SE_SY_DECIDE);
                    }
                }
            }
        }
    }
    if ((sHeld > 0) && !isHeld) {
        if (canUse && !sIsUsed) {
            if (sHeld >= HOLD_FRAMES) {
                sSettle = SETTLE_FRAMES;
                *pick = sOrder[sSlot];
                action = WHEEL_PICK;
            } else if (GetMode() != 1) {
                action = WHEEL_TOGGLE;
            }
        }
        sHeld = 0;
    }
    if (sSettle > 0) {
        s32 isLeft = sIsStanding && ((SQ(input->cur.stick_x) + SQ(input->cur.stick_y)) > SQ(20));

        sSettle--;
        if (!canUse || (!isLeft && (GunWheel_GetPush() < STICK_RESTS))) {
            sSettle = 0;
        } else if (isLeft) {
            input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        }
    }
    if ((sHeld >= HOLD_FRAMES) && !sIsUsed) {
        sHasPointed |= GunWheel_Point(input, SLOTS, sIsStanding, &sSlot);
        if (sIsStanding) {
            input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        }
        Math_StepToF(&sOpen, 1.0f, 0.25f);
    } else {
        Math_StepToF(&sOpen, 0.0f, 0.34f);
    }
    for (i = 0; i < SLOTS; i++) {
        Math_StepToF(&sGrow[i], ((i == sSlot) && (sOpen > 0.0f)) ? 1.0f : 0.0f, 0.34f);
    }
    sMouse[0] = sMouse[1] = 0.0f;
    // Neither the right stick nor giving someone a button may call a vehicle.
    if (((sHeld > 0) && !sIsUsed) || (sSettle > 0)) {
        input->press.button &= ~(BTN_CLEFT | BTN_CDOWN | BTN_CRIGHT | BTN_CUP);
        input->cur.button &= ~(BTN_CLEFT | BTN_CDOWN | BTN_CRIGHT | BTN_CUP);
    }
    return action;
}

void GunWheel_TakeInput(PlayState* play) {
    if (sHeld > 0) {
        CONTROLLER1(&play->state)->press.button &= ~BTN_L; // It would turn the map on and off.
    }
}

// The camera

static Camera* sCamera;
static Vec3f sFrom;    // Where Link was
static Vec3f sEyeFrom; // Where the camera was
static s16 sStatus;
static u8 sIsKept;  // It skips its own update in this frame.
static u8 sIsFixed; // One that stays where it is while Link walks, like in some rooms. The stick doesn't turn those.

static void TrackCamera(Camera* camera, Player* player) {
    if (Math_Vec3f_DistXZ(&player->actor.world.pos, &sFrom) > 1.0f) {
        sIsFixed = Math_Vec3f_DistXYZ(&camera->eye, &sEyeFrom) < 0.01f;
    }
}

// It returns a struct, so where that goes comes first.
RECOMP_HOOK("Camera_Update") void GunWheel_BeforeCamera(Vec3s* result, Camera* camera) {
    sCamera = camera;
    sIsKept = false;
    if ((camera == &camera->play->mainCamera) && (camera->play->activeCamId == CAM_ID_MAIN) &&
        (camera->status == CAM_STATUS_ACTIVE) && (GET_PLAYER(camera->play) != NULL) && !sIsFixed && GunWheel_HoldsCamera()) {
        // The game leaves a camera with this status alone.
        sIsKept = true;
        sStatus = camera->status;
        camera->status = CAM_STATUS_CUT;
    }
}

static void Shift(Vec3f* pos, const Vec3f* by) {
    pos->x += by->x;
    pos->y += by->y;
    pos->z += by->z;
}

RECOMP_HOOK_RETURN("Camera_Update") void GunWheel_AfterCamera(void) {
    Camera* camera = sCamera;
    Player* player;
    CollisionPoly* poly;
    Vec3f by;
    Vec3f eye;
    Vec3f hit;
    s32 bgId;

    sCamera = NULL;
    if ((camera == NULL) || (camera != &camera->play->mainCamera)) {
        return;
    }
    player = GET_PLAYER(camera->play);
    if (player == NULL) {
        return;
    }
    if (!sIsKept) {
        TrackCamera(camera, player);
        sFrom = player->actor.world.pos;
        sEyeFrom = camera->eye;
        return;
    }
    sIsKept = false;
    camera->status = sStatus;
    // Link can still walk, and it goes along at the same angle.
    Math_Vec3f_Diff(&player->actor.world.pos, &sFrom, &by);
    sFrom = player->actor.world.pos;
    Shift(&camera->at, &by);
    Shift(&camera->eye, &by);
    Shift(&camera->eyeNext, &by);
    camera->focalActorPosRot = Actor_GetWorldPosShapeRot(&player->actor);
    eye = camera->eye;
    if (BgCheck_EntityLineTest1(&camera->play->colCtx, &camera->at, &eye, &hit, &poly, true, true, true, true, &bgId)) {
        eye.x = hit.x + ((camera->at.x - hit.x) * 0.08f);
        eye.y = hit.y + ((camera->at.y - hit.y) * 0.08f);
        eye.z = hit.z + ((camera->at.z - hit.z) * 0.08f);
    }
    sEyeFrom = camera->eye;
    View_LookAt(&camera->play->view, &eye, &camera->at, &camera->up);
}

void GunWheel_FillDisc(PlayState* play, f32 x, f32 y, f32 radius, s32 r, s32 g, s32 b, s32 a) {
    s32 row;
    s32 rows = (s32)radius;

    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, r, g, b, a);
    for (row = -rows; row < rows; row++) {
        f32 half = sqrtf(MAX(SQ(radius) - SQ(row + 0.5f), 0.0f));

        gDPFillRectangle(OVERLAY_DISP++, (s32)(x - half), (s32)y + row, (s32)(x + half), (s32)y + row + 1);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void GunWheel_Draw(PlayState* play, const s16* ammo) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    f32 open = sOpen * sOpen * (3.0f - (2.0f * sOpen));
    s32 alpha = (s32)(255.0f * open);
    s32 i;

    if (sOpen <= 0.0f) {
        return;
    }
    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    // The game darkens a little.
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 0, 0, 0, (s32)(70.0f * open));
    gDPFillRectangle(OVERLAY_DISP++, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    for (i = 0; i < SLOTS; i++) {
        s16 angle = (i * 0x10000) / SLOTS;
        f32 x = CENTER_X + (Math_SinS(angle) * RADIUS * (0.7f + (0.3f * open)));
        f32 y = CENTER_Y - (Math_CosS(angle) * RADIUS * (0.7f + (0.3f * open)));
        f32 radius = 21.0f + (4.0f * sGrow[i]);

        gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
        if (sGrow[i] > 0.0f) {
            GunWheel_FillDisc(play, x, y, radius + 2.0f, 255, 205, 80, (s32)(alpha * sGrow[i]));
        }
        GunWheel_FillDisc(play, x, y, radius, 18 + (s32)(34.0f * sGrow[i]), 20 + (s32)(26.0f * sGrow[i]), 30 + (s32)(6.0f * sGrow[i]),
                 (alpha * 225) / 255);
    }
    for (i = 0; i < SLOTS; i++) {
        s16 angle = (i * 0x10000) / SLOTS;
        s32 x = CENTER_X + (s32)(Math_SinS(angle) * RADIUS * (0.7f + (0.3f * open)));
        s32 y = CENTER_Y - (s32)(Math_CosS(angle) * RADIUS * (0.7f + (0.3f * open)));
        s32 half = 14 + (s32)(3.0f * sGrow[i]);
        s32 step = (32 * 1024) / (half * 2);
        s32 gun = sOrder[i];
        const void* icon = (gun == WHEEL_SWORD) ? (const void*)(play->interfaceCtx.iconItemSegment + (EQUIP_SLOT_B * 0x1000))
                                               : (const void*)gGunIcons[gun];

        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, alpha);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPLoadTextureBlock(OVERLAY_DISP++, icon, G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0, G_TX_NOMIRROR | G_TX_WRAP,
                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        gSPTextureRectangle(OVERLAY_DISP++, (x - half) << 2, (y - half) << 2, (x + half) << 2, (y + half) << 2,
                            G_TX_RENDERTILE, 0, 0, step, step);
        if (gun != WHEEL_SWORD) {
            u8* digits = play->interfaceCtx.parameterSegment + SEGMENT_OFFSET(gAmmoDigit0Tex);

            gDPPipeSync(OVERLAY_DISP++);
            gDPSetEnvColor(OVERLAY_DISP++, 0, 0, 0, 0);
            gDPSetCombineLERP(OVERLAY_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                              PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
            if (ammo[gun] >= 10) {
                OVERLAY_DISP = Gfx_DrawTexRectIA8(OVERLAY_DISP, digits + ((ammo[gun] / 10) * 64), 8, 8, x - 7, y + 11, 8, 8,
                                                  1 << 10, 1 << 10);
            }
            OVERLAY_DISP = Gfx_DrawTexRectIA8(OVERLAY_DISP, digits + ((ammo[gun] % 10) * 64), 8, 8, x - 1, y + 11, 8, 8,
                                              1 << 10, 1 << 10);
        }
    }
    // Its name in the middle, and which button has it
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 0, 0, 0, alpha);
    OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, (void*)gGunNames[sOrder[sSlot]], 128, 16, CENTER_X - 63, CENTER_Y - 7, 128, 16,
                                     1 << 10, 1 << 10);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 235, 180, alpha);
    OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, (void*)gGunNames[sOrder[sSlot]], 128, 16, CENTER_X - 64, CENTER_Y - 8, 128, 16,
                                     1 << 10, 1 << 10);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    for (i = 0; i < QUICK_BUTTONS; i++) {
        // Three small yellow buttons as on the controller, and the one that has this gun is lit.
        s32 isIt = GunWheel_GetQuick(i) == sOrder[sSlot];

        GunWheel_FillDisc(play, CENTER_X - 11 + (i * 11), CENTER_Y + 16 + ((i == 1) ? 6 : 0), 4.5f, isIt ? 255 : 90, isIt ? 210 : 80,
                 isIt ? 40 : 40, isIt ? alpha : (alpha / 2));
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
