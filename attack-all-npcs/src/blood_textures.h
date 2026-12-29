#ifndef BLOOD_TEXTURES_H
#define BLOOD_TEXTURES_H

#include "attack_all_npcs.h"
#include "texture_noise.h"

#define BLOT_COUNT 7
#define BLOT_WALL 4   // With blood running down from it
#define BLOT_STREAK 5 // Came in at a flat angle
#define BLOT_RUN 6    // One drop that runs down, drawn to be stretched about 6 times
#define BLOT_EXTENT 1.7f // How far the pictures go, when the blot itself has a radius of 1

void BloodTextures_Make(void); // Only does something the first time
Gfx* BloodTextures_GetBlot(s32 blot); // Loads the picture of a blot
Gfx* BloodTextures_GetInside(s32 blot); // Only its inside, for covering the edges of others
Gfx* BloodTextures_GetRing(void);     // Of a drop that fell into it
Gfx* BloodTextures_GetCloud(void);    // Blood in water, repeats itself
Gfx* BloodTextures_GetDrop(void);     // In the air, flying to the bottom of the picture
Gfx* BloodTextures_GetPuff(void);     // Red mist
Gfx* BloodTextures_GetShine(void);    // What is reflected in it, repeats itself

#endif
