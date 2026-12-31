#ifndef BRAWL_H
#define BRAWL_H

#include "global.h"

// Fists: the weight of a Goron, and the speed of a Zora

void Brawl_PreUpdate(PlayState* play);
void Brawl_ProcessHits(PlayState* play, Player* player);
void Brawl_Reset(void);

s32 Brawl_IsNewHit(Actor* actor); // Hit by a fist, a kick or a rolling Goron right now
s32 Brawl_IsHeavy(Actor* actor);  // So hard that they fly away
void Brawl_Throw(Player* player, Actor* actor); // After they died from it

typedef enum { BRAWL_NONE, BRAWL_BLADE, BRAWL_SMASH, BRAWL_LAUNCH, BRAWL_SLAM } BrawlPvp;

// Someone hits the ground so hard that it shakes
void Brawl_ShowImpact(PlayState* play, Actor* actor, Vec3f* pos, s32 isHard);

// What this attack does to another player
BrawlPvp Brawl_GetPvp(Player* player, Collider* attack, Actor* target, f32* damage, s32* push, s16* yaw, s32* wait);

#endif
