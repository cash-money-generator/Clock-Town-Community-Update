#ifndef VEHICLE_RAGDOLL_H
#define VEHICLE_RAGDOLL_H

#include "vehicle_physics.h"
#include "vehicle_pose.h"

#define RAGDOLL_POINT_COUNT 16 // The last two are the ends of a soldier's spear
#define RAGDOLL_LINK_MAX 40
#define RAGDOLL_FORM_SOLDIER 5 // Comes after the forms of the player
#define SOLDIER_JOINT_COUNT 17

typedef struct {
    s32 a;
    s32 b;
    f32 min;
    f32 max;
} RagdollLink;

typedef struct {
    s32 form;
    s32 pointCount;
    Vec3f pos[RAGDOLL_POINT_COUNT]; // The first one is the waist
    Vec3f prev[RAGDOLL_POINT_COUNT];
    f32 radius[RAGDOLL_POINT_COUNT];
    RagdollLink links[RAGDOLL_LINK_MAX];
    s32 linkCount;
    f32 impact; // Speed of the hardest hit during this update
    f32 floorY; // Below the waist
    s32 hasFloor;
    s32 time;
    s32 stillTime;
} Ragdoll;

// Finds a wall between two points.
typedef s32 (*RagdollWallFunc)(void* arg, Vec3f* from, Vec3f* to, Vec3f* hit, Vec3f* normal);

// Starts from joints made by VehiclePose_Get with the origin at zero.
void Ragdoll_Start(Ragdoll* ragdoll, s32 form, const Vec3s* joints, const VehicleBody* body, const Vec3f* velocity,
                   const Vec3f* spin);
// The same for a soldier, with the joints of his own skeleton. Nothing starts below floorY.
void Ragdoll_StartSoldier(Ragdoll* ragdoll, const Vec3s* joints, const VehicleBody* body, const Vec3f* velocity,
                          const Vec3f* spin, s32 hasSpear, f32 floorY);
void Ragdoll_GetSoldierJoints(const Ragdoll* ragdoll, const Vec3f* origin, s16 yaw, Vec3s* joints);
// Knocks it away, most of all the parts near `at`.
void Ragdoll_Push(Ragdoll* ragdoll, const Vec3f* at, const Vec3f* velocity);
// The same for the whole body: it is moved, and goes on with this speed. The limbs keep swinging.
void Ragdoll_Throw(Ragdoll* ragdoll, const Vec3f* shift, const Vec3f* velocity);
void Ragdoll_Update(Ragdoll* ragdoll, VehicleGroundFunc getGround, RagdollWallFunc getWall, void* arg);
// The joints for a player at `origin` who is turned by `yaw`
void Ragdoll_GetJoints(const Ragdoll* ragdoll, const Vec3f* origin, s16 yaw, Vec3s* joints);
// Which way to face for getting up. Returns whether he lies on his back.
s32 Ragdoll_GetRest(const Ragdoll* ragdoll, s16* yaw);

#endif
