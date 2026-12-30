#ifndef VEHICLE_LIGHTS_H
#define VEHICLE_LIGHTS_H

#include "global.h"

// Headlights and tail lights that shine at night. Call it once per frame, with the vehicle's body matrix on the stack.
void VehicleLights_Draw(PlayState* play, s32 isBike, s32 isOn, f32 steer, s32 braking);
// When there is no vehicle to light
void VehicleLights_Stop(PlayState* play);
// The level's lights are about to be thrown away.
void VehicleLights_OnPlayDestroy(void);

#endif
