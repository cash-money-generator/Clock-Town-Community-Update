#ifndef ZORA_SHOW_H
#define ZORA_SHOW_H

#include "global.h"

// What a Zora needs during his executions besides a pose: open fins, his guitar, and electricity. The other games see it too.

typedef enum { GUITAR_NONE, GUITAR_WHOLE, GUITAR_BROKEN } GuitarState;

typedef struct {
    f32 fins; // 0 folded, 1 open, and up to 1.5
    GuitarState guitar;
    f32 grown;       // 0 to 1, how much of the guitar has appeared
    Vec3f guitarPos; // Everything from here on is seen from his feet, but not turned with him.
    Vec3f guitarX;   // Directions: along its neck
    Vec3f guitarZ;   // and out of its front
    f32 power;       // 0 to 1, of the electricity
    Vec3f hand;      // Where that comes from
    Vec3f middle;    // and where it goes to
} ZoraShow;

void ZoraShow_Set(PlayState* play, const ZoraShow* show); // Every update
void ZoraShow_End(PlayState* play);
void ZoraShow_Reset(void);
void ZoraShow_OnLink(PlayState* play, s32 peer, u32* words, s32 size);
void ZoraShow_BeforeLimb(s32 limbIndex, s32 peer); // -1 is the player himself.
void ZoraShow_AfterLimb(void);
void ZoraShow_Draw(PlayState* play, Player* player, s32 peer);

#endif
