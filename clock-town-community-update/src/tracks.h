#ifndef TRACKS_H
#define TRACKS_H

#include "global.h"

typedef enum {
    TRACK_BOOT,
    TRACK_GORON,
    TRACK_ZORA,
    TRACK_DEKU,
    TRACK_CAR, // From here on they roll.
    TRACK_BIKE,
    TRACK_TANK,
    TRACK_MAX,
} TrackKind;

#define TRACK_PICTURES (TRACK_MAX * 3)
#define ROLLER_WHEELS 0
#define ROLLER_TANKS 4 // Two for each
#define ROLLER_MAX 16

Gfx* Tracks_GetPicture(s32 index); // Loads it
void Tracks_Reset(void);
void Tracks_Update(PlayState* play);
void Tracks_Roll(PlayState* play, s32 id, s32 kind, Vec3f* pos, Vec3f* touching, s32 count, s32 isLaid);

// In the other files
s32 Splatter_IsOnBlood(PlayState* play, Vec3f* pos);
void Splatter_AddPrint(PlayState* play, Vec3f* pos, s16 yaw, f32 halfWidth, f32 halfLength, s32 picture, s32 isMirrored);
s32 Vehicle_GetWheel(PlayState* play, s32 index, Vec3f* pos, s32* isBike, s32* isLaid); // False if it isn't on the ground
void Army_LeaveTracks(PlayState* play);

#endif
