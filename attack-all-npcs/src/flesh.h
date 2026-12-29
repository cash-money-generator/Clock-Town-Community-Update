#ifndef FLESH_H
#define FLESH_H

#include "attack_all_npcs.h"

typedef enum {
    FLESH_MEAT,
    FLESH_WOOD, // Dekus
    FLESH_TYPES,
} FleshType;

// One of the two halves of someone who was cut from top to bottom, on its way down. See dismember.c for when that happens.
void Flesh_Init(void);
void Flesh_Setup(PlayState* play); // For drawing meat with colors in its corners
FleshType Flesh_GetType(Actor* actor);

// Everything that was drawn from start on is read again, so these have to come right after drawing someone.
f32 Flesh_Measure(Gfx* start, Gfx* end, const Vec3f* joint, const Vec3f* dir, f32 length);
s32 Flesh_Cut(Actor* actor, NpcData* data, Gfx* start, Gfx* end, const Vec3f* origin, const Vec3f* head);

void Flesh_Reset(void);
s32 Flesh_HasCut(Actor* actor);
void Flesh_ForgetCut(Actor* actor);
f32 Flesh_GetLift(Actor* actor, s32 side, s32 angle);
void Flesh_DrawHalves(PlayState* play, Actor* actor, NpcData* data);
void Flesh_DrawStump(PlayState* play, Actor* actor, const Vec3f* pos, const Vec3f* dir, f32 radius);

#endif
