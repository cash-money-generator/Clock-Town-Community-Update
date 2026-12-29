#ifndef DEATHBLOW_H
#define DEATHBLOW_H

#include "global.h"

typedef enum {
    DEATHBLOW_LUNGE, // Level through the mouth
    DEATHBLOW_RISING, // From below through the belly
    DEATHBLOW_POUNCE, // From above, standing on them
    DEATHBLOW_MAX,
} DeathblowType;

typedef struct {
    s32 type;
    s32 form; // PlayerTransformation
    f32 time;
    f32 pitch;  // Of the blade, radians, positive is up
    f32 strain; // Breathing and trembling
    f32 mix;    // How much of it is used instead of the game's own animation
} DeathblowPose;

typedef struct {
    f32 stab; // Moments in it
    f32 kick;
    f32 end;
} DeathblowTimes;

extern const DeathblowTimes gDeathblowTimes[DEATHBLOW_MAX];

f32 Deathblow_GetScale(s32 form);
f32 Deathblow_GetDistance(s32 type, s32 form, f32 time); // Between him and the victim
void Deathblow_GetHand(s32 type, s32 form, f32 time, Vec3f* hand); // In his own directions, compared to where he stands
void Deathblow_Apply(const DeathblowPose* pose, Vec3s* joints);

#endif
