#ifndef GUN_WHEEL_H
#define GUN_WHEEL_H

#include "gun_pose.h"

#define QUICK_BUTTONS 3 // C-Left, C-Down and C-Right
#define WHEEL_SWORD GUN_MAX // The slot that puts the guns away

typedef enum {
    WHEEL_NOTHING,
    WHEEL_TOGGLE, // L was tapped: guns away, or out again
    WHEEL_PICK,
} WheelAction;

void GunWheel_Cancel(void);
void GunWheel_SeeInput(PlayState* play); // Before anything else takes button presses away
WheelAction GunWheel_Update(PlayState* play, s32 canUse, s32 current, s32* pick);
void GunWheel_TakeInput(PlayState* play); // After everything else that uses L
s32 GunWheel_GetQuick(s32 button);
void GunWheel_Draw(PlayState* play, const s16* ammo);
void GunWheel_Reset(void);
void GunWheel_SetMouse(f32 x, f32 y); // For one frame

#endif
