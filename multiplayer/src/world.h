#ifndef WORLD_H
#define WORLD_H

#include "global.h"
#include "net.h"

// What the other game says about its own Link right now, and where he is
typedef struct {
    s32 isHere; // connected, and in the same area
    Vec3f pos;
    Actor* held;
} Other;

void World_Reset(void);
void World_Update(PlayState* play, Player* player, Other* others); // One for each number
void World_DescribeClock(u32* words);
void World_FollowClock(PlayState* play, Player* player, u32* words);
void World_WatchClock(void);
void World_LeadClock(s32 peer, s32 leads); // Whether that one comes to us, or we go there
void World_FollowPeer(s32 peer);
s32 World_MakeAgain(PlayState* play, Player* player); // The area we are in. False if it has to wait.

#endif
