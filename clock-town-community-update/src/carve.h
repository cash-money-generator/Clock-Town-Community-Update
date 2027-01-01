#ifndef CARVE_H
#define CARVE_H

#include "base.h"

// Real holes in walls and in the ground
s32 Carve_IsEnabled(void);
void Carve_Update(PlayState* play);
void Carve_Draw(PlayState* play, u8 light);
void Carve_HoldPlayer(PlayState* play); // Keeps him from walking out of the world through a hole
s32 Carve_IsPart(s32 bgId);
s32 Carve_IsInGround(const Vec3f* pos); // Whether there was dry ground here before an explosion
s32 Carve_GetSceneWater(PlayState* play, f32 x, f32 z, f32* y); // Without what ran into the holes
s32 Carve_IsFlooded(f32 x, f32 z);
typedef s32 (*CarveIsPart)(const Vec3f pos[3], s32 isCollision);
s32 Carve_HasCut(PlayState* play, CarveIsPart isPart);
void Carve_Suspend(PlayState* play); // Before anything else changes that part of the area. Comes back by itself.
// In between, the game only looks at what is left of the area around this place. That is a lot faster, for something that
// checks many points close to each other. Nothing may change the area in the meantime.
void Carve_BeginNear(PlayState* play, const Vec3f* pos, f32 range);
void Carve_EndNear(PlayState* play);
void Carve_Reset(void);
void Carve_Forget(u32 time);
void Carve_ForgetAll(void);
// Return false if nothing was broken, for example because there's no more room.
s32 Carve_Wall(PlayState* play, Vec3f* pos, Vec3f* normal, s32 isWood, f32 radius);
s32 Carve_Ground(PlayState* play, Vec3f* pos, Vec3f* normal, s32 isWood, f32 radius);
s32 Carve_GetRim(Vec3f** rim); // Of the last hole
// What's left of the area counts as the area itself.
s32 Carve_GetBgId(s32 bgId);
s32 Carve_GetTriangle(s32* patchIndex, s32* triIndex, s16 pos[3][3], s16* isClear);

#endif
