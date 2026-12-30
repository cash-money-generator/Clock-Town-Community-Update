#include "base.h"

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

static s32 sIsEndingGame;

static void StopTimer(s32 id) {
    s32 state = gSaveContext.timerStates[id];

    if ((state != TIMER_STATE_OFF) && (state != TIMER_STATE_STOP)) {
        gSaveContext.timerStates[id] = TIMER_STATE_STOP;
    }
}

// Whoever runs a minigame is the only one who can end it, and until then the player can't move or leave.
void Softlocks_OnLost(PlayState* play, Actor* actor) {
    Player* player = GET_PLAYER(play);

    // Text can also be up without a real conversation, such as the rules of a game.
    if ((play->msgCtx.talkActor == actor) && IsTextOpen(play) && (play->msgCtx.msgMode != MSGMODE_TEXT_CLOSING)) {
        Message_CloseTextbox(play);
        Interface_SetHudVisibility(HUD_VISIBILITY_ALL);
    }
    switch (actor->id) {
        case ACTOR_EN_TAKARAYA:
            Flags_UnsetSwitch(play, 5); // The walls of the maze
            break;
        case ACTOR_EN_FU:
            CLEAR_WEEKEVENTREG(WEEKEVENTREG_08_01);
            break;
        case ACTOR_EN_KENDO_JS:
            CLEAR_WEEKEVENTREG(WEEKEVENTREG_82_08);
            break;
        case ACTOR_EN_SYATEKI_MAN:
        case ACTOR_EN_BOM_BOWL_MAN:
        case ACTOR_EN_LIFT_NUTS:
        case ACTOR_EN_MA4:
        case ACTOR_EN_JGAME_TSN:
            break;
        default:
            return;
    }
    if (player != NULL) {
        player->stateFlags1 &= ~PLAYER_STATE1_20;
    }
    CLEAR_WEEKEVENTREG(WEEKEVENTREG_KICKOUT_WAIT);
    StopTimer(TIMER_ID_MINIGAME_1);
    StopTimer(TIMER_ID_MINIGAME_2);
    if (gSaveContext.minigameStatus == MINIGAME_STATUS_ACTIVE) {
        sIsEndingGame = true;
        if (play->bButtonAmmoPlusOne != 0) {
            play->bButtonAmmoPlusOne = -10; // Puts the borrowed bow away, which takes him a moment.
        }
    }
}

void Softlocks_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    if (sIsEndingGame && (play->bButtonAmmoPlusOne == 0)) {
        sIsEndingGame = false;
        if (gSaveContext.minigameStatus == MINIGAME_STATUS_ACTIVE) {
            gSaveContext.minigameStatus = MINIGAME_STATUS_END;
        }
    }
    // The holes in the ground pull in anyone who isn't on a horse, but he can't go anywhere while he does one of these.
    if (Vehicle_IsDriving() || Execution_IsActive() || Feral_IsActive() || Vest_IsActive()) {
        player->stateFlags1 &= ~PLAYER_STATE1_80000000;
    }
    CheckBalloon(play, player);
}
