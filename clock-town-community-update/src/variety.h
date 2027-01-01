#ifndef VARIETY_H
#define VARIETY_H

#include "global.h"

// Picks animations so that the same ones don't come back soon.

#define VARIETY_MAX 16 // More than any list of them has

typedef struct {
    u32 used[VARIETY_MAX]; // When each of them was seen last, 0 for never
    u32 count;
} Variety;

s32 Variety_Pick(Variety* variety, u32 possible); // One bit for each that can be used here. At least one of them has to be set.
void Variety_Use(Variety* variety, s32 index);    // Once it is really shown

#endif
