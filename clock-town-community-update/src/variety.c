#include "variety.h"

static s32 Count(u32 bits) {
    s32 count = 0;

    for (; bits != 0; bits &= bits - 1) {
        count++;
    }
    return count;
}

// The half that was seen last has to rest, and all others have the same chance.
s32 Variety_Pick(Variety* variety, u32 possible) {
    s32 resting = Count(possible) / 2;
    s32 skip;
    s32 i;

    for (; resting > 0; resting--) {
        s32 latest = -1;

        for (i = 0; i < VARIETY_MAX; i++) {
            if ((possible & (1 << i)) && (variety->used[i] != 0) && ((latest < 0) || (variety->used[i] > variety->used[latest]))) {
                latest = i;
            }
        }
        if (latest < 0) {
            break; // The others haven't been seen at all.
        }
        possible &= ~(1 << latest);
    }
    skip = (s32)(Rand_ZeroOne() * (Count(possible) - 0.01f));
    for (i = 0; i < (VARIETY_MAX - 1); i++) {
        if ((possible & (1 << i)) && (skip-- == 0)) {
            break;
        }
    }
    return i;
}

void Variety_Use(Variety* variety, s32 index) {
    variety->used[index] = ++variety->count;
}
