#ifndef GUN_EXECUTIONS_H
#define GUN_EXECUTIONS_H

#include "global.h"

// What human Link does with a gun to someone right in front of him, when B is held. See gun_executions.c

// How the limbs of the victim are placed, whoever it is. Everything is 0 to 1, unless it says something else.
typedef struct {
    f32 stand; // Legs straight, whatever they were doing
    f32 limp;
    f32 struggle;
    f32 hands; // Up in the air
    f32 bend;  // Forward, in radians
    f32 nod;   // The same for the head
    f32 dance;
    f32 dancePhase; // In steps
    f32 kneel;
    f32 fade; // How much of all this is left
    s32 isGentle; // Falls apart without flying away
    Vec3f hang; // Where loose limbs point to
} VictimPose;

s32 GunExec_IsActive(void);
s32 GunExec_IsVictim(Actor* actor);
s32 GunExec_CanStart(PlayState* play, Player* player, s32 gun, s32 ammo);
s32 GunExec_TryStart(PlayState* play, Player* player, s32 gun, s32 ammo);
void GunExec_Pose(Vec3s* joints);
void GunExec_PostUpdate(PlayState* play);
void GunExec_Draw(PlayState* play);
void GunExec_Reset(void);
void GunExec_OnLink(PlayState* play, s32 peer, u32* words, s32 size);
#define GUN_EXEC_SLOTS 5 // One for each player
const VictimPose* GunExec_GetPose(Actor* actor, s32* slot); // NULL for everyone who isn't a victim, here or in another game

#endif
