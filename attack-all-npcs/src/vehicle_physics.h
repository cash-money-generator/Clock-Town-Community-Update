#ifndef VEHICLE_PHYSICS_H
#define VEHICLE_PHYSICS_H

#ifndef VEHICLE_PHYSICS_TEST
#include "global.h"
#endif

#define VEHICLE_MAX_WHEELS 4
#define VEHICLE_GRAVITY 1.4f

// Distances are in game units and times in frames. For the body, +X is left, +Y up and +Z forwards, and its origin is on
// the ground between the wheels. Forces are per unit of mass.
typedef struct {
    s32 wheelCount; // 4, or 2 for a bike
    f32 frontAxle;
    f32 rearAxle;
    f32 wheelX;
    f32 wheelRadius;
    f32 maxSpeed;
    f32 reverseSpeed; // Not for bikes
    f32 accel;
    f32 frontDrive; // Part of the engine's force that goes to the front wheels
    f32 brake;
    f32 frontBrake; // Part of the braking that the front wheels do
    f32 grip;
    f32 handbrakeGrip; // What's left of the rear grip with the handbrake on
    f32 maxSteer;      // Radians
    f32 cornering;     // How much of gravity the steering asks for sideways
    f32 maxTurn;       // Radians per frame
    f32 stability;     // How fast sideways sliding stops by itself
    f32 steerHelp;     // How strongly the nose follows the front wheels
    f32 centerY;       // Center of mass
    Vec3f inertia;
    f32 sag;       // How far the springs are pressed when standing still
    f32 travel;    // How far they can go before they hit the stops
    f32 riderLean; // How far the rider can shift the weight forwards or backwards
    f32 airPitch;
    f32 airRoll;
    const Vec3f* points; // Parts of the body that can touch the ground
    s32 pointCount;
} VehiclePhysicsSpec;

typedef struct {
    f32 steer; // -1 to 1, positive is left
    f32 pull;  // -1 to 1, positive is the stick pulled back
    f32 gas;   // 0 to 1
    f32 brake; // 0 to 1
    s32 handbrake;
    f32 stride; // How far the rider pushes the bike back with each step
    f32 rock;   // Radians that it tilts to each side while doing that
} DriveInput;

typedef struct {
    f32 y;
    Vec3f normal;
} VehicleGround;

// Finds the ground below a point.
typedef s32 (*VehicleGroundFunc)(void* arg, Vec3f* from, VehicleGround* ground);

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    Vec3f spin; // Radians per frame around each world axis
    Vec3f left;
    Vec3f up;
    Vec3f forward;
    f32 steer; // Radians, positive is left
    f32 throttle;
    f32 lean; // The rider's weight, -1 to 1, positive is backwards
    f32 wheelRise[VEHICLE_MAX_WHEELS]; // How far each wheel is pushed up into the body
    f32 wheelGround[VEHICLE_MAX_WHEELS];
    s32 wheelTouches[VEHICLE_MAX_WHEELS];
    s32 frontTouches;
    s32 rearTouches;
    s32 bodyTouches;
    f32 speed; // Forwards
    f32 slip;  // Sideways, at the rear wheels
    f32 wheelie; // How far the front is lifted (or the back, when negative), as a sine
    f32 landing; // Speed of the hardest landing during this frame
    s32 airTime;
    s32 stuckTime;  // On its side or roof
    s32 riderless;  // Nobody keeps it upright anymore
    s32 feetDown;   // A bike has no reverse gear, so the rider walks it back.
    f32 walk;       // 0 to 1: the left foot pushes during the first half and the right foot during the second
} VehicleBody;

extern const VehiclePhysicsSpec gVehiclePhysics[2]; // The car and the bike

void VehiclePhysics_Place(VehicleBody* body, const Vec3f* pos, f32 yaw);
Vec3f VehiclePhysics_GetCenter(const VehicleBody* body, const VehiclePhysicsSpec* spec);
// Turns the stick (-1 to 1, left and back are positive) into steering and leaning.
void VehiclePhysics_ReadStick(const VehicleBody* body, f32 x, f32 y, DriveInput* input);
void VehiclePhysics_BeginFrame(VehicleBody* body, const VehiclePhysicsSpec* spec, const DriveInput* input);
void VehiclePhysics_Step(VehicleBody* body, const VehiclePhysicsSpec* spec, const DriveInput* input,
                         VehicleGroundFunc getGround, void* arg, f32 dt);
void VehiclePhysics_EndFrame(VehicleBody* body, const VehiclePhysicsSpec* spec);

#endif
