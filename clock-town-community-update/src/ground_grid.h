#ifndef GROUND_GRID_H
#define GROUND_GRID_H

#include "global.h"

// The game tests every triangle of a moving thing, one by one. For craters that is thousands of them each time anyone looks
// for the ground, so for those it only gets the ones that are near.
void GroundGrid_Set(s32 bgId, CollisionHeader* header); // Whenever its triangles have changed. The grid is made when it's needed.
void GroundGrid_Remove(s32 bgId);
void GroundGrid_RemoveAll(void);

#endif
