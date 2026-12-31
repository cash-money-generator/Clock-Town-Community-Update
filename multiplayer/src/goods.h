#ifndef GOODS_H
#define GOODS_H

#include "global.h"

#define GOODS_WORDS 3

void Goods_Update(PlayState* play);
void Goods_OnEvent(PlayState* play, u32* words);
s32 Goods_IsNew(void); // Something for both has just come in
void Goods_OnNewArea(void);
void Goods_OnNewCycle(void);
void Share_SendGoods(u32* words);

#endif
