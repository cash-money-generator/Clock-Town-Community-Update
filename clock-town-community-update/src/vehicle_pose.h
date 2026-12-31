#ifndef VEHICLE_POSE_H
#define VEHICLE_POSE_H

#ifndef VEHICLE_PHYSICS_TEST
#include "global.h"
#endif

#define DOOR_GUN_OUT 34.7f // Where the pin is that a gun in the door of a helicopter turns on
#define DOOR_GUN_HEIGHT 31.9f
#define POSE_JOINT_COUNT 22 // Root position, then the rotation of each limb

typedef struct {
    s32 isBike;
    s32 isPassenger; // Next to the driver, or behind him and holding on to him
    s32 isGunner; // In the door of a helicopter, with his hands on the gun. Then +Z is straight out of the door.
    f32 aimYaw;   // Of the gun, in radians. Positive is left
    f32 aimPitch; // Positive is down
    s32 isAlone; // A passenger without a driver to hold on to
    s32 form; // PlayerTransformation
    f32 steer; // Radians, positive is left
    f32 lean;  // -1 to 1, positive is backwards
    f32 stand; // 0 to 1, up from the seat
    f32 feet;  // 0 to 1, off the pegs and on the ground
    f32 walk;  // As in VehicleBody
    f32 stride;
    Vec3f groundNormal; // The ground under the bike, in the bike's directions
    f32 groundHeight;   // Below the bike's own position
    Vec3f origin; // Where the player's own position is on the vehicle
} RiderPose;

// How far a rider's legs are from reaching the ground on both sides of the bike
f32 VehiclePose_GetLegGap(s32 form);

// Works out the joints for sitting in the seat with both hands on the wheel or handlebars and both feet on the pedals or
// pegs. The root position is in the player model's units.
// stretch is how much longer the left and the right leg have to be drawn, for short riders on tiptoe. It can be NULL.
void VehiclePose_Get(const RiderPose* pose, Vec3s* joints, f32* stretch);
// From 0 for those who can put both feet flat on the ground, to 1 for those who can only just reach it with one
f32 VehiclePose_GetShortness(s32 form);

#endif
