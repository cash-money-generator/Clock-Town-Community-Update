#ifndef LOOKS_H
#define LOOKS_H

#include "global.h"
#include "net.h"

#define NAME_MAX 12
#define LOOK_WORDS (1 + ((NAME_MAX + 4) / 4))

typedef struct {
    u8 color;
    char name[NAME_MAX + 1];
} Look;

#define OWN_LOOK MAX_PLAYERS
extern Look gLooks[MAX_PLAYERS + 1]; // The others' by their number, and ours

void Looks_Update(void);
void Looks_Choose(s32 color, const char* name); // Ours. NULL keeps the name.
const char* Looks_GetColorName(s32 color);
Color_RGBA8 Looks_GetClothColor(s32 color);
extern const s32 gColorCount;
void Looks_OnEvent(u32* words, s32 who);
s32 Looks_WearBody(PlayState* play, s32 who, s32 form); // Before he is drawn
void Looks_DrawName(PlayState* play, Vec3f* head, s32 who);
Color_RGBA8 Looks_GetTextColor(s32 color);

#endif
