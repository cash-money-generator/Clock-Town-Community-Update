#ifndef VEHICLE_SOUND_H
#define VEHICLE_SOUND_H

#include "global.h"

#define ENGINE_SOUND_PREDICTORS 4

typedef struct {
    const u8* data; // 9 bytes for every 16 samples
    const s16* loop;
    s32 sampleCount;
    f32 rate;
} EngineSoundData;

extern const s16 gEngineSoundBook[ENGINE_SOUND_PREDICTORS * 16];
extern const EngineSoundData gEngineSounds[2]; // The car and the bike

// revs is from 0 (idling) to 1.
void VehicleSound_PlayEngine(Vec3f* pos, s32 isBike, f32 revs, f32 volume);
// A big, slow diesel. Not while the player is driving himself.
void VehicleSound_PlayTank(Vec3f* pos, f32 revs);
void VehicleSound_StopEngine(void);
void VehicleSound_OnPlayDestroy(void);

#endif
