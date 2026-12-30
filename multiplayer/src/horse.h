#ifndef HORSE_H
#define HORSE_H

#include "global.h"

void Horse_Reset(void);
void Horse_Describe(PlayState* play, Player* player, u32* words);
void Horse_Show(PlayState* play, u32* words, s32 isHere);
s32 Friend_FindObject(PlayState* play, s16 objectId);

#endif
