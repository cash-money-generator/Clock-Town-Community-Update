#ifndef SHARE_H
#define SHARE_H

#include "global.h"

#include "net.h"

extern s32 gPeer;
extern u32 gPeerInfo[MAX_PLAYERS][INFO_WORDS];
#define IS_THERE(peer) (gPeerInfo[peer][INFO_LINK] == LINK_CONNECTED)
Player* Friend_Get(s32 peer);
s32 Friend_IsHere(s32 peer);

void Share_Reset(void);
void Share_Update(PlayState* play, Player* player);
s32 Share_GetOwner(Actor* actor); // 0 as usual, 1 not shared here, 2 ours, 3 theirs
void Share_SendLook(u32* words);
void Share_SendChat(u32* words, s32 size);
void Share_LeadClock(void);
extern u32 gSendTo; // A bit for each player that the next messages are for
#define TO_ALL 0xFFFFFFFF // We went back in time ourselves.
void Share_OnSeen(Actor* actor);
void Share_DescribePose(Player* player);
void Share_DrawFriend(Actor* friend, PlayState* play, ActorFunc draw);

#endif
