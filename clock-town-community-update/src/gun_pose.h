#ifndef GUN_POSE_H
#define GUN_POSE_H

#include "vehicle_body.h"

typedef enum {
    GUN_AK,
    GUN_LAUNCHER,
    GUN_SHOTGUN,
    GUN_REVOLVER,
    GUN_FLAMER,
    GUN_MAX,
} GunType;

typedef struct {
    s32 form; // PlayerTransformation
    s32 gun;
    f32 aim;    // 0 (held low) to 1 (at the shoulder)
    f32 pitch;  // Radians, positive is down
    f32 reload; // 0 to 1. Except for the AK this is a single shell.
    s32 wasEmpty;  // Only for the AK
    f32 reloadMix; // How much of that is visible, 0 when he isn't reloading
    f32 pump;   // 0 to 1, how far the pump or bolt is pulled back
    f32 swap;   // 0 to 1, how far the gun is put away
    f32 tuck;   // 0 to 1, held against his chest while he rolls
    // The recoil
    f32 back; // Towards his shoulder
    f32 rise; // Radians, the barrel going up
    f32 side; // And to the left
    f32 tilt; // Around the barrel
    f32 lean; // His back
    f32 push; // His right shoulder
    // The legs carry the body along a bit.
    f32 swayX;
    f32 swayZ;
    f32 swayYaw;
    Vec3f bob; // Moves only the gun, so that it stays steady
    // How much of all this is used instead of the game's own animation
    f32 body;
    f32 arms;
    s32 isUpright; // Not in the middle of a roll
} GunPose;

// Moments in the reload of the AK. With bullets left in it the magazine goes into his pocket, and the bolt isn't needed.
#define PUMP_LENGTH 2.4f
#define BOLT_LENGTH 1.7f
#define AK_MAG_THROWN 0.27f
#define AK_QUICK_END 0.76f
// And of the revolver: open, shake out the cases, push in five new ones, and flick it shut
#define REVOLVER_OPEN 0.12f
#define REVOLVER_DUMP 0.27f
#define REVOLVER_LOAD 0.64f
#define REVOLVER_SHUT 0.80f

// Everything is in the player's own directions: +X left, +Y up, +Z forwards.
typedef struct {
    Vec3f pos; // The grip
    Frame axes; // x is left, y up and z along the barrel
    f32 scale; // Of the gun, which is larger than life
    Vec3f magPos; // Compared to where it belongs, in the gun's directions
    s32 hasMag;
    f32 open; // How far the revolver's cylinder is swung out, 0 to 1
    f32 stretch; // How much longer the left arm has to be, or it wouldn't reach
    s32 hasShell; // One is in his left hand
    Vec3f shellPos;
    Vec3f muzzle;
    Vec3f port; // Where empty cases come out
} GunPlace;

// Turns the upper body of a standing or walking player into someone with a gun. The legs keep walking.
// root is the rotation of the root limb.
void GunPose_Apply(const GunPose* pose, const Frame* root, Vec3s* joints, GunPlace* place);

f32 GunPose_GetHandLength(s32 form); // From the wrist to the middle of the fist
f32 GunPose_GetMuzzle(s32 gun, s32 isHeight);
f32 GunPose_GetGrip(s32 gun, s32 axis);
void GunPose_TiltHand(s32 gun, Vec3f* up, Vec3f* forward, Vec3f* side, s32 isBack);

#endif
