#ifndef FLAMES_H
#define FLAMES_H

#include "global.h"

extern const u8 gFlamePuff[32 * 32];

// Burning fuel out of the flamethrower: speed is that of the player
void Flames_Shoot(const Vec3f* from, const Vec3f* dir, const Vec3f* speed);
void Flames_SetPilot(const Vec3f* pos); // The small flame in front of the nozzle, asked for in every frame
void Flames_BurnPlayer(Player* player);
void Flames_Update(PlayState* play, Player* player);
void Flames_Draw(PlayState* play);
void Flames_Reset(void);

#endif
