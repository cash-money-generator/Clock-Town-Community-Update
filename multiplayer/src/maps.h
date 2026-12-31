#ifndef MAPS_H
#define MAPS_H

#include "global.h"

void Maps_SetOwn(s32 scene);
void Maps_SetPlace(s32 peer, s32 scene, f32 x, f32 y, f32 z, s16 yaw); // Once per update. The scene is -1 between areas.

#endif
