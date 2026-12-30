#ifndef MENU_H
#define MENU_H

#include "global.h"
#include "net.h"

extern u32 gInfo[INFO_WORDS];
extern s32 gRole;

void Menu_Update(void);
s32 Menu_CanChat(PlayState* play);
void Menu_Draw(PlayState* play);

#endif
