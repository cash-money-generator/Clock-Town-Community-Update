#ifndef BLOOD_TEXTURES_H
#define BLOOD_TEXTURES_H

#include "base.h"
#include "texture_noise.h"

#define BLOT_COUNT 7
#define BLOT_WALL 4   // With blood running down from it
#define BLOT_STREAK 5 // Came in at a flat angle
#define BLOT_RUN 6    // One drop that runs down, drawn to be stretched about 6 times
// After those come the newer ones: first some that are always the same, then the random ones. Those are different every time the
// game is started, but the same for everyone who plays together.
#define PICTURE_PREMADE BLOT_COUNT
#define PICTURE_PUDDLE (PICTURE_PREMADE + 14)
#define PUDDLE_PICTURES 48
#define PICTURE_SPLASH (PICTURE_PUDDLE + PUDDLE_PICTURES)
#define SPLASH_PICTURES 72
#define PICTURE_STREAK (PICTURE_SPLASH + SPLASH_PICTURES)
#define STREAK_PICTURES 24
#define PICTURE_WALL (PICTURE_STREAK + STREAK_PICTURES)
#define WALL_PICTURES 48
#define PICTURE_COUNT (PICTURE_WALL + WALL_PICTURES)

typedef enum {
    STAIN_POOL,   // Large enough to shine
    STAIN_SPLASH,
    STAIN_SPOT,   // Too small to see much of its shape
    STAIN_STREAK, // Came in at a flat angle
    STAIN_WALL,
} StainShape;

#define BLOT_EXTENT 1.7f // How far the pictures go, when the blot itself has a radius of 1

void BloodTextures_Make(void); // Only does something the first time
void BloodTextures_Update(void); // Makes one of the pictures that are still missing
u32 BloodTextures_GetSeed(void);
void BloodTextures_SetSeed(u32 seed); // Of whoever hosts the game
s32 BloodTextures_Pick(StainShape kind, f32 size);
Gfx* BloodTextures_GetBlot(s32 blot); // Loads the picture of a blot
Gfx* BloodTextures_GetInside(s32 blot); // Only its inside, for covering the edges of others
Gfx* BloodTextures_GetRing(void);     // Of a drop that fell into it
Gfx* BloodTextures_GetCloud(void);    // Blood in water, repeats itself
Gfx* BloodTextures_GetDrop(void);     // In the air, flying to the bottom of the picture
Gfx* BloodTextures_GetPuff(void);     // Red mist
Gfx* BloodTextures_GetShine(void);    // What is reflected in it, repeats itself

#endif
