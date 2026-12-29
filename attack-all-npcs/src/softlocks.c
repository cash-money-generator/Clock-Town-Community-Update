#include "attack_all_npcs.h"

// Places where the game counts on something that isn't true anymore, and would wait forever.

// Whether the Bomber who shoots at the balloon in North Clock Town is there and minding his own business
static s32 IsJimAround(PlayState* play) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_EN_BOMJIMA) && (actor->update != NULL)) {
            NpcData* data = GetNpcData(actor);

            if (!data->defeated && (data->state == NPC_STATE_NORMAL)) {
                return true;
            }
        }
    }
    return false;
}

// Popping the balloon freezes the player until Jim starts talking about it. Without him nobody would end that.
static void CheckBalloon(PlayState* play, Player* player) {
    static PlayState* sPlay;
    static u32 sFrame;
    static s32 sIsWaiting;
    Actor* actor;

    if ((sPlay != play) || (play->gameplayFrames < sFrame)) {
        sIsWaiting = false; // Another area
    }
    sPlay = play;
    sFrame = play->gameplayFrames;

    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        // It only gets this flag when it pops.
        if ((actor->id == ACTOR_EN_BOMBAL) && (actor->flags & ACTOR_FLAG_FREEZE_EXCEPTION)) {
            sIsWaiting = true;
        }
    }
    if (!sIsWaiting) {
        return;
    }
    if (!(player->stateFlags1 & PLAYER_STATE1_20)) {
        sIsWaiting = false;
    } else if (!IsJimAround(play)) {
        player->stateFlags1 &= ~PLAYER_STATE1_20;
    }
}

void Softlocks_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    // The holes in the ground pull in anyone who isn't on a horse, but he can't go anywhere while he does one of these.
    if (Vehicle_IsDriving() || Execution_IsActive() || Feral_IsActive() || Vest_IsActive()) {
        player->stateFlags1 &= ~PLAYER_STATE1_80000000;
    }
    CheckBalloon(play, player);
}
