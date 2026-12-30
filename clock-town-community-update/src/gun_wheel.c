#include "base.h"
#include "guns.h"
#include "gun_icons.h"
#include "gun_wheel.h"
#include "recompconfig.h"

// Tap L to take the guns out or put them away. Hold L for a wheel with all of them, like in GTA: point with the right stick, the
// mouse, or the left stick when Link stands still, and let go. While it points at a gun, C-Left, C-Down or C-Right gives that
// gun to the button, for swapping quickly.

RECOMP_IMPORT("*", void recomp_get_mouse_deltas(f32* x, f32* y));
RECOMP_IMPORT("*", void recomp_get_camera_inputs(f32* x, f32* y));

#define SLOTS (GUN_MAX + 1)
#define HOLD_FRAMES 5
#define RADIUS 58.0f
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

// The next or previous one in the order of the wheel, without the sword
s32 GunWheel_GetNext(s32 gun, s32 step) {
    s32 slot = FindSlot(gun);

    do {
        slot = (slot + step + SLOTS) % SLOTS;
    } while (sOrder[slot] == WHEEL_SWORD);
    return sOrder[slot];
}

static void Point(Input* input) {
    f32 x;
    f32 y;
    f32 mouseX;
    f32 mouseY;
    f32 length;

    recomp_get_camera_inputs(&x, &y);
    recomp_get_mouse_deltas(&mouseX, &mouseY);
    if (GET_SETTING(u32, "gun_wheel_mouse") == 0) {
        mouseX = mouseY = 0.0f; // A controller's gyro often counts as a mouse, and would keep moving it.
    }
    if ((SQ(x) + SQ(y)) > SQ(0.35f)) {
        sX = x;
        sY = -y;
    } else if ((fabsf(mouseX) + fabsf(mouseY)) > 0.5f) {
        sX += mouseX * 0.02f;
        sY += mouseY * 0.02f;
    } else if (sIsStanding && ((SQ(input->cur.stick_x) + SQ(input->cur.stick_y)) > SQ(28))) {
        sX = input->cur.stick_x / 60.0f;
        sY = -input->cur.stick_y / 60.0f;
    } else {
        return;
    }
    length = sqrtf(SQ(sX) + SQ(sY));
    if (length > 1.0f) {
        sX /= length;
        sY /= length;
    }
    if (length > 0.35f) {
        s16 angle = Math_Atan2S(sX, -sY); // 0 is up, clockwise
        s32 slot = (((u16)angle + (0x8000 / SLOTS)) & 0xFFFF) / (0x10000 / SLOTS);

        slot %= SLOTS;
        if (slot != sSlot) {
            sSlot = slot;
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        }
        sHasPointed = true;
    }
}

WheelAction GunWheel_Update(PlayState* play, s32 canUse, s32 current, s32* pick) {
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);
    WheelAction action = WHEEL_NOTHING;
    s32 isHeld = canUse && CHECK_BTN_ALL(input->cur.button, BTN_L);
    f32 stickX;
    f32 stickY;
    s32 i;

    if (isHeld) {
        if (CHECK_BTN_ALL(sPressed, BTN_L)) {
            sHeld = 1;
            sIsUsed = false;
            sHasPointed = false;
            sSlot = FindSlot(current);
            sX = sY = 0.0f;
            sIsStanding = player->speedXZ < 1.0f;
        } else if (sHeld > 0) {
            sHeld++;
            sIsUsed |= (GetMode() == 2) && (sHeld >= HOLD_FRAMES); // No wheel
        }
    }
    if ((sHeld > 0) && !sIsUsed) {
        recomp_get_camera_inputs(&stickX, &stickY);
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
            if (sHeld > HOLD_FRAMES) {
                *pick = sOrder[sSlot];
                action = WHEEL_PICK;
            } else if (GetMode() != 1) {
                action = WHEEL_TOGGLE;
            }
        }
        sHeld = 0;
    }
    if ((sHeld >= HOLD_FRAMES) && !sIsUsed) {
        Point(input);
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
    // Neither the right stick nor giving someone a button may call a vehicle.
    if ((sHeld > 0) && !sIsUsed) {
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

static void FillDisc(PlayState* play, f32 x, f32 y, f32 radius, s32 r, s32 g, s32 b, s32 a) {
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
            FillDisc(play, x, y, radius + 2.0f, 255, 205, 80, (s32)(alpha * sGrow[i]));
        }
        FillDisc(play, x, y, radius, 18 + (s32)(34.0f * sGrow[i]), 20 + (s32)(26.0f * sGrow[i]), 30 + (s32)(6.0f * sGrow[i]),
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

        FillDisc(play, CENTER_X - 11 + (i * 11), CENTER_Y + 16 + ((i == 1) ? 6 : 0), 4.5f, isIt ? 255 : 90, isIt ? 210 : 80,
                 isIt ? 40 : 40, isIt ? alpha : (alpha / 2));
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
