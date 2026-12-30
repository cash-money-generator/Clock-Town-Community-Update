#ifndef CHAT_H
#define CHAT_H

#include "global.h"

#define KEY_BACKSPACE 8
#define KEY_ENTER 13
#define KEY_ESCAPE 27

#define CHAT_MAX 60
#define CHAT_WORDS (CHAT_MAX / 4)

void Chat_Update(PlayState* play, s32 canOpen, s32 isConnected);
s32 Chat_IsTyping(void);
void Chat_TypeInto(void (*onKey)(s32 key)); // Letters go there until Enter or Escape, or with NULL not any more
void Chat_OnEvent(u32* words, s32 size, s32 who);
void Chat_Announce(s32 who, const char* what);
void Chat_Draw(PlayState* play);

#endif
