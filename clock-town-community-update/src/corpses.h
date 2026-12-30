#ifndef CORPSES_H
#define CORPSES_H

#include "guns.h"

// Bodies on the ground, which react to bullets and the bat
void Corpse_Update(PlayState* play);
// Whether a bullet hits one before it has gone `length` far. If so, that becomes shorter, and hit->actor is the body.
s32 Corpse_Trace(PlayState* play, const Vec3f* from, const Vec3f* dir, f32* length, GunHit* hit);
void Corpse_Shoot(PlayState* play, GunHit* hit);
// Whether one lies in front of the player, close enough for the bat
s32 Corpse_IsInReach(PlayState* play, Player* player);

#endif
