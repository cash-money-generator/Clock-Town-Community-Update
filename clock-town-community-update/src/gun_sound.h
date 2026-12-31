#ifndef GUN_SOUND_H
#define GUN_SOUND_H

#include "global.h"

typedef enum {
    GUN_SOUND_AK,
    GUN_SOUND_LAUNCHER,
    GUN_SOUND_SHOTGUN,
    GUN_SOUND_REVOLVER, // The last one of the shots
    GUN_SOUND_PUMP,
    GUN_SOUND_MAG_OUT,
    GUN_SOUND_MAG_IN,
    GUN_SOUND_SHELL, // Pushed into the shotgun
    GUN_SOUND_LOAD,  // And a grenade into the launcher
    GUN_SOUND_BOLT,
    GUN_SOUND_DRY,
    GUN_SOUND_BOUNCE,
    GUN_SOUND_BIG_BOOM, // Only played below an explosion
    GUN_SOUND_FLAME,    // A second of it, again and again
    GUN_SOUND_WHOOMP,   // How that starts
    GUN_SOUND_SHRIEK,   // These belong to the Gutsprout.
    GUN_SOUND_SNARL,
    GUN_SOUND_CHITTER,
    GUN_SOUND_CHOMP,
    GUN_SOUND_MUNCH,
    GUN_SOUND_TEAR,
    GUN_SOUND_TAP, // Its feet
    GUN_SOUND_CANNON, // Rockets and cannons of the army
    GUN_SOUND_GUITAR_RIFF,
    GUN_SOUND_GUITAR_BREAK,
    GUN_SOUND_DATA_MAX,
    GUN_SOUND_GUNNER = GUN_SOUND_DATA_MAX, // The AK of someone else
    GUN_SOUND_ROTOR,
    GUN_SOUND_CRY, // One for each cry at the same time
    GUN_SOUND_MAX = GUN_SOUND_CRY + 3,
} GunSoundId;

typedef struct {
    const u8* data; // 9 bytes for every 16 samples
    s32 sampleCount;
    f32 rate;
    const s16* loop; // NULL if it plays once
} GunSoundData;

extern const GunSoundData gGunSounds[GUN_SOUND_DATA_MAX];
extern const GunSoundData gRotorSound;

void GunSound_Play(Vec3f* projectedPos, GunSoundId id, f32 pitch, f32 loudness); // Up to 1
s32 GunSound_PlayGunner(f32 loudness, f32 pan); // From -1 for the left to 1. Returns false if there is no memory for it.
s32 GunSound_PlayBeast(GunSoundId id, f32 pitch, f32 loudness, f32 pan); // Returns false without memory
s32 GunSound_AddRotor(f32 loudness, f32 pan, f32 pitch); // Every frame, for every helicopter. Returns false without memory.
s32 GunSound_PlayTap(f32 pitch, f32 loudness, f32 pan); // The same
void GunSound_FadeFlame(void); // Every frame after the flamethrower stops
// Of someone without a voice in the game. person is any number that belongs to them. Returns false if it can't be played at all.
s32 GunSound_PlayCry(const u8* data, s32 sampleCount, f32 rate, u32 person, Vec3f* projectedPos, f32 pitch, f32 loudness, f32 pan);
void GunSound_PlayExplosion(f32 near); // From 0 to 1
void GunSound_PlaySlam(f32 near, s32 isHard); // Someone hits the ground
void GunSound_Preload(void); // The big ones, so that the first shot isn't late
void GunSound_Update(void);
void GunSound_OnPlayDestroy(void);

#endif
