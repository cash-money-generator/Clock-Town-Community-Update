#ifndef SNEAKERS_H
#define SNEAKERS_H

#include "global.h"

s32 Sneakers_AreWorn(Player* player);
s32 Sneakers_IsRemark(PlayState* play); // Whether the text on the screen is Tatl's, which doesn't hold anything up
s32 Sneakers_IsTruce(PlayState* play); // Whether guards have to hold their spears
void Sneakers_PreUpdate(PlayState* play);
void Sneakers_PostUpdate(PlayState* play);
void Sneakers_Reset(void);

void HatMan_Update(PlayState* play, s32 isHaunting);
void HatMan_Draw(PlayState* play);
void HatMan_Reset(void);

#endif
