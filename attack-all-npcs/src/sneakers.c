#include "attack_all_npcs.h"
#include "guns.h"
#include "sneakers.h"

// Sneakers in the place of the Bunny Hood. The game itself makes whoever wears that run faster.
//
// Guards don't like them. Talking to one starts an argument that ends in a chase, and Tatl keeps coming back to it for as long
// as Link doesn't take them off. After that, someone else takes an interest.

#define FIRST_REMARK 50                       // Frames after the argument
#define SECOND_REMARK (FIRST_REMARK + 60 * 20)
#define REMARK_FRAMES 75

typedef enum {
    SCENE_NONE,
    SCENE_WHISTLE,
    SCENE_LINES,
} SceneStep;

typedef struct {
    char* text;
    u8 isTatl;
    u8 isShaking;
} SceneLine;

static SceneLine sLines[] = {
    { "Hey! Take those sneakers off!", false, false },
    { "No.", true, true },
    { "Take them off!", false, false },
    { "No!", true, false },
};

static u8 sStep;
static u8 sLine;
static u8 sIsSaid;    // The text of this line has been closed
static u8 sWantsNext; // A was pressed
static s16 sTime;
static s16 sReadTime;
static Actor* sGuard;
static s16 sGuardYaw;
static u32 sGuardFlag; // Without this one there is no arrow above his head.

static u8 sHasArgued;
static u8 sOffTime; // How long they have been off
static s32 sStoryTime; // Since the argument
static s16 sRemarkTime;

s32 Sneakers_AreWorn(Player* player) {
    return (player->transformation == PLAYER_FORM_HUMAN) && (player->currentMask == PLAYER_MASK_BUNNY);
}

static Actor* GetTatl(PlayState* play) {
    return GET_PLAYER(play)->tatlActor;
}

s32 Sneakers_IsRemark(PlayState* play) {
    return (sRemarkTime > 0) && (play->msgCtx.talkActor == GetTatl(play));
}

s32 Sneakers_IsTruce(PlayState* play) {
    return (sStep != SCENE_NONE) || (sHasArgued && (sStoryTime < FIRST_REMARK)) || Sneakers_IsRemark(play);
}

static void SayAsTatl(PlayState* play, char* text) {
    Townsfolk_Say(play, GetTatl(play), text);
    Audio_PlaySfx(NA_SE_VO_NA_HELLO_2);
}

static s32 IsReading(PlayState* play) {
    return play->msgCtx.msgMode == MSGMODE_TEXT_DONE;
}

// Without this the game closes the text as soon as somebody presses a button, such as to roll.
static void KeepTextOpen(PlayState* play) {
    if (IsReading(play)) {
        play->msgCtx.textboxEndType = TEXTBOX_ENDTYPE_EVENT;
    }
}

// The argument

static void StartScene(PlayState* play, Player* player, Actor* guard) {
    sStep = SCENE_WHISTLE;
    sTime = 0;
    sLine = 0;
    sGuard = guard;
    sGuardYaw = guard->shape.rot.y;
    sGuardFlag = guard->flags & ACTOR_FLAG_ATTENTION_ENABLED;
    guard->flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    sWantsNext = false;
    Player_SetCsAction(play, guard, PLAYER_CSACTION_WAIT);
    Audio_PlaySfx(NA_SE_SY_FOUND);
}

static void StopScene(PlayState* play) {
    sStep = SCENE_NONE;
    sGuard = NULL;
    ModCamera_End(play);
    Player_SetCsAction(play, NULL, PLAYER_CSACTION_END);
}

static void StartChase(PlayState* play, Actor* guard) {
    s16 yaw = guard->shape.rot.y;

    // Afterwards he goes back to how he stood before.
    guard->shape.rot.y = guard->world.rot.y = sGuardYaw;
    if (Reactions_TakeOver(play, guard, NULL)) {
        if (Guard_Fight(play, guard, false)) {
            guard->shape.rot.y = guard->world.rot.y = yaw;
        } else {
            Reactions_Return(guard);
        }
    }
    sHasArgued = true;
    sOffTime = 0;
    sStoryTime = 0;
}

static s32 IsGuardThere(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if (actor == sGuard) {
                return (actor->update != NULL) && Guard_IsGuard(actor);
            }
        }
    }
    return false;
}

static void AimCamera(PlayState* play, Vec3f* at, Vec3f* from, Vec3f* to, s16 side, f32 dist, f32 up) {
    s16 yaw = Math_Vec3f_Yaw(from, to) + side;
    Vec3f eye;

    eye.x = at->x + (Math_SinS(yaw) * dist);
    eye.y = at->y + up;
    eye.z = at->z + (Math_CosS(yaw) * dist);
    ModCamera_Set(play, at, &eye, 50.0f);
}

static void UpdateScene(PlayState* play, Player* player) {
    Actor* tatl = GetTatl(play);
    SceneLine* line = &sLines[MIN(sLine, ARRAY_COUNT(sLines) - 1)];
    s16 yaw;
    Vec3f at;

    if (!IsGuardThere(play)) {
        sGuard = NULL;
    }
    if ((sGuard == NULL) || (play->transitionTrigger != TRANS_TRIGGER_OFF) ||
        (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        if (sGuard != NULL) {
            sGuard->flags |= sGuardFlag;
        }
        if (sStep == SCENE_LINES) {
            Message_CloseTextbox(play);
        }
        StopScene(play);
        return;
    }

    // Look at each other
    yaw = Math_Vec3f_Yaw(&player->actor.world.pos, &sGuard->world.pos);
    Math_SmoothStepToS(&player->actor.shape.rot.y, yaw, 3, 0x1000, 0x100);
    player->actor.world.rot.y = player->yaw = player->actor.shape.rot.y;
    player->speedXZ = 0.0f;
    player->invincibilityTimer = -4; // Whoever else is around
    Math_SmoothStepToS(&sGuard->shape.rot.y, yaw + 0x8000, 3, 0x1000, 0x100);
    sGuard->world.rot.y = sGuard->shape.rot.y;

    sTime++;
    ModCamera_Start(play);
    if ((sStep == SCENE_LINES) && line->isTatl) {
        at = player->bodyPartsPos[PLAYER_BODYPART_HEAD];
        if (tatl != NULL) {
            // Next to his head, where she can be seen
            tatl->world.pos.x = at.x + (Math_SinS(yaw + 0x4000) * 17.0f) + (Math_SinS(yaw) * 6.0f);
            tatl->world.pos.y = at.y + 11.0f + (Math_SinS(play->gameplayFrames * 0x900) * 1.5f);
            tatl->world.pos.z = at.z + (Math_CosS(yaw + 0x4000) * 17.0f) + (Math_CosS(yaw) * 6.0f);
        }
        at.y += 3.0f;
        AimCamera(play, &at, &player->actor.world.pos, &sGuard->world.pos, -0x2200, 62.0f, 2.0f);
        if (line->isShaking && (sTime < 44)) {
            f32 swing = Math_SinS(sTime * (0x10000 / 13)) * MIN(1.0f, (44 - sTime) / 12.0f);

            player->headLimbRot.y = swing * 0x1C00;
        }
    } else {
        if (tatl != NULL) {
            // Behind Link, instead of in front of the guard
            tatl->world.pos.x = player->actor.world.pos.x - (Math_SinS(yaw) * 30.0f);
            tatl->world.pos.y = player->actor.world.pos.y + 50.0f;
            tatl->world.pos.z = player->actor.world.pos.z - (Math_CosS(yaw) * 30.0f);
        }
        at = sGuard->world.pos;
        at.y = MAX(sGuard->focus.pos.y, sGuard->world.pos.y + 40.0f);
        // Closing in on him as he whistles
        AimCamera(play, &at, &sGuard->world.pos, &player->actor.world.pos, 0x1000,
                  (sStep == SCENE_WHISTLE) ? 130.0f - (MIN(sTime, 10) * 5.0f) : 80.0f, 4.0f);
    }

    if (sStep == SCENE_WHISTLE) {
        if (sTime < 22) {
            return;
        }
        sStep = SCENE_LINES;
    } else if (!sIsSaid) {
        KeepTextOpen(play);
        if (IsReading(play)) {
            sReadTime++;
        }
        // It goes on by itself after a while.
        if (((sReadTime > 0) && sWantsNext && (sTime > 8)) || (sReadTime > (line->isTatl ? 30 : 38)) || (sTime > 160)) {
            Message_CloseTextbox(play);
            sIsSaid = true;
        }
        sWantsNext = false;
        return;
    } else {
        if ((play->msgCtx.msgMode != MSGMODE_NONE) && (sTime < 400)) {
            return;
        }
        sLine++;
        if (sLine == ARRAY_COUNT(sLines)) {
            Actor* guard = sGuard;

            guard->flags |= sGuardFlag;
            StopScene(play);
            StartChase(play, guard);
            return;
        }
    }

    line = &sLines[sLine];
    sTime = 0;
    sReadTime = 0;
    sIsSaid = false;
    sWantsNext = false;
    if (line->isTatl) {
        SayAsTatl(play, line->text);
    } else {
        Townsfolk_Say(play, sGuard, line->text);
    }
}

void Sneakers_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Input* input = CONTROLLER1(&play->state);
    Actor* guard;

    if (player == NULL) {
        return;
    }
    if (sStep != SCENE_NONE) {
        sWantsNext |= CHECK_BTN_ALL(input->press.button, BTN_A);
        input->press.button = 0;
        return;
    }
    guard = player->talkActor;
    if (!CHECK_BTN_ALL(input->press.button, BTN_A) || !Sneakers_AreWorn(player) || (guard == NULL) ||
        !(player->stateFlags2 & PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER) || !Guard_IsGuard(guard) || (guard->update == NULL) ||
        (GetNpcData(guard)->state != NPC_STATE_NORMAL) || Vehicle_IsDriving() || Guns_AreOut() ||
        !IsSafeToAttack(play, player)) {
        return;
    }
    input->press.button &= ~BTN_A;
    StartScene(play, player, guard);
}

// Tatl's lines afterwards

static void UpdateRemark(PlayState* play) {
    if (sRemarkTime == 0) {
        return;
    }
    if (!Sneakers_IsRemark(play) || (play->msgCtx.msgMode == MSGMODE_NONE)) {
        sRemarkTime = 0; // Somebody else is talking now
        return;
    }
    KeepTextOpen(play);
    if (IsReading(play) || (sRemarkTime < REMARK_FRAMES)) {
        sRemarkTime--;
        if (sRemarkTime == 1) {
            Message_CloseTextbox(play);
        } else if (sRemarkTime < 1) {
            sRemarkTime = 0;
        }
    }
}

static void Remark(PlayState* play, char* text) {
    if (GetTatl(play) == NULL) {
        return;
    }
    SayAsTatl(play, text);
    sRemarkTime = REMARK_FRAMES;
}

void Sneakers_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    if (sStep != SCENE_NONE) {
        UpdateScene(play, player);
        HatMan_Update(play, false);
        return;
    }
    UpdateRemark(play);
    if (Sneakers_AreWorn(player)) {
        sOffTime = 0;
    } else if (++sOffTime >= 10) {
        sOffTime = 10;
        sHasArgued = false; // He gave in.
    }
    if (sHasArgued && (sRemarkTime == 0) && IsSafeToAttack(play, player)) {
        sStoryTime++;
        if (sStoryTime == FIRST_REMARK) {
            Remark(play, "I'm not taking my sneakers off,\nI am Sneakers O' Toole.");
        } else if (sStoryTime == SECOND_REMARK) {
            Remark(play, "I didn't take my sneakers off,\nI am still Sneakers O' Toole.");
        }
    }
    HatMan_Update(play, true);
}

// The story goes on in the next area.
void Sneakers_Reset(void) {
    sStep = SCENE_NONE;
    sGuard = NULL;
    sRemarkTime = 0;
    HatMan_Reset();
}
