#ifndef GUNS_H
#define GUNS_H

#include "global.h"

s32 Guns_AreOut(void); // And in his hands right now
void Guns_PreUpdate(PlayState* play);
void Guns_PostUpdate(PlayState* play);
void Guns_Draw(PlayState* play);
void Guns_BeforeButtonIcons(PlayState* play);
void Guns_AfterButtonIcons(void);
void Guns_Reset(void);
void Guns_BeforePlayerDraw(PlayState* play, Player* player);
void Guns_AfterLimb(s32 limbIndex);
void Guns_AfterPlayerDraw(PlayState* play, Player* player);

// The effects of a bullet on others, see base.c and army.c
typedef struct {
    Collider* col;
    Actor* actor;
    Vec3f pos;
    Vec3f dir;
    f32 damage;
    s16 count; // Bullets in the same frame
    u8 isHead;
    u8 isShotgun;
    u8 isHeavy; // From the .50
} GunHit;

// How far something thicker than a bullet gets
s32 Pvp_Shoot(PlayState* play, GunHit* hit);
f32 Guns_Trace(PlayState* play, Player* player, Vec3f* from, Vec3f* dir, f32 length, f32 width, GunHit* hit, s32* isWall,
               CollisionPoly** poly);
Actor* Guns_GetTracedActor(PlayState* play);
void Guns_BurnSolid(PlayState* play, Player* player, GunHit* hit);
void Guns_Burn(PlayState* play, Player* player, GunHit* hit, s32 isLoud); // Whatever a flame touched
void BurnNpc(PlayState* play, Player* player, Actor* actor, Collider* collider);
s32 Sprout_Burn(Actor* actor); // Returns false if it isn't one
void ShootNpc(PlayState* play, Player* player, GunHit* hit);
s32 Army_Shoot(PlayState* play, Player* player, GunHit* hit);
s32 Sprout_Shoot(PlayState* play, GunHit* hit);

#endif
