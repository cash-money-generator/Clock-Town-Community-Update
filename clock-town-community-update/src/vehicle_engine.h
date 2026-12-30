#ifndef VEHICLE_ENGINE_H
#define VEHICLE_ENGINE_H

#ifndef VEHICLE_PHYSICS_TEST
#include "global.h"
#endif

#define ENGINE_MAX_GEARS 7

// What the engine sounds like it's doing. It has no effect on how the vehicle drives.
typedef struct {
    s32 gear;
    s32 shiftTimer; // Off the gas between two gears
    s32 gearTime;   // Since the last shift
    f32 speed;      // Climbs slower than the real speed, so each gear lasts long enough to hear
    f32 revs;       // 0 is idling and 1 is as fast as it goes
    f32 volume;
} VehicleEngine;

void VehicleEngine_Reset(VehicleEngine* engine);
// speed is forwards, as a part of the top speed.
void VehicleEngine_Update(VehicleEngine* engine, s32 isBike, f32 speed, f32 gas, s32 onGround);

#endif
