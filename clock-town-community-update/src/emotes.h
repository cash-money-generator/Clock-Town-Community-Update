#ifndef EMOTES_H
#define EMOTES_H

#include "base.h"

typedef enum {
    EMOTE_WAVE,
    EMOTE_NOD,
    EMOTE_SHAKE,
    EMOTE_LISTEN,
    EMOTE_BOW,
    EMOTE_DANCE,
    EMOTE_SIT,
    EMOTE_SLEEP,
    EMOTE_SALUTE,
    EMOTE_MAX
} EmoteType;

extern const u8 gEmoteIcons[EMOTE_MAX][32 * 32];
extern const u8 gEmoteNames[EMOTE_MAX][128 * 16];

void Emotes_PreUpdate(PlayState* play); // Before everything else that uses buttons, except the debug menu
void Emotes_Draw(PlayState* play);
void Emotes_Reset(void);
s32 Emotes_HoldsCamera(void);

#endif
