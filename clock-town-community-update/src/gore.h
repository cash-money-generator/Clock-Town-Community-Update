#ifndef GORE_H
#define GORE_H

#include "base.h"

// Pieces of flesh, bones and splinters that stay, and the red mist in the air. All of it is called from splatter.c.
void Gore_Throw(Vec3f* pos, s32 count, f32 speed, s32 isWood);
void Gore_Stick(PlayState* play, Vec3f* pos, Vec3f* n, s32 count, f32 spread); // On a wall
void Gore_Mist(Vec3f* pos, f32 size, f32 speed, const Vec3f* dir);             // The direction may be NULL
void Gore_Update(PlayState* play, s32 max);
void Gore_Draw(PlayState* play, f32 brightness, f32 distance);
void Gore_Reset(void);
void Gore_Forget(u32 time);
void Gore_ForgetAll(void);
void Gore_OnHole(Vec3f* pos, f32 radius);
void Gore_RemoveInside(Vec3f* min, Vec3f* max);

// What they leave behind
void Splatter_Drip(Vec3f* pos, Vec3f* velocity, f32 size);
void Splatter_Stain(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 size, Vec3f* velocity);
void Splatter_Smear(PlayState* play, Vec3f* pos, Vec3f* n, f32 width, f32 length);

#endif
