#include "base.h"
#include "link.h"
#include "recompconfig.h"

// The game freezes for a moment when an enemy dies. This does the same for people, for as long as the player likes.

typedef enum { FREEZE_OFF, FREEZE_GUARDS, FREEZE_ALL } FreezeSetting;

// freeze begin
#define GAME_FREEZE_FRAMES 4

static s32 sIsOurs; // The freeze that is going on was started by this mod, and not by the death of an enemy
static s32 sIsHeld;
static s32 sExtra; // Frames on top of what the game does

// The game counts its timer down from 5 and stands still from 4 to 1, with a flash whenever an odd number is left. Going
// back to 3 gives one more frame without a flash.
static void AdjustFreeze(PlayState* play) {
    u8* timer = &play->actorCtx.freezeFlashTimer;

    if (!sIsOurs) {
        return;
    }
    if (*timer == 0) {
        sIsOurs = false;
    } else if (sExtra < 0) {
        if (*timer == -sExtra) {
            *timer = 0;
            play->envCtx.fillScreen = false;
            sIsOurs = false;
        }
    } else if ((*timer == 1) || (sIsHeld && (*timer == 2))) {
        sIsHeld = sExtra > 0;
        *timer = sIsHeld ? 3 : 1;
        if (sIsHeld) {
            sExtra--;
        }
    }
}

static void SetFreezeLength(s32 frames) {
    sIsOurs = true;
    sIsHeld = false;
    sExtra = frames - GAME_FREEZE_FRAMES;
}
// freeze end

RECOMP_HOOK("Play_UpdateMain") void FreezeFrames_BeforeUpdate(PlayState* play) {
    AdjustFreeze(play);
}

void FreezeFrames_OnKill(PlayState* play, Actor* actor) {
    u32 setting = GET_SETTING(u32, "freeze_frames");
    s32 frames;

    if (Link_IsReplaying()) {
        return; // The other one did that.
    }
    if ((setting == FREEZE_OFF) || Sprout_IsKilling() || ((setting == FREEZE_GUARDS) && !Guard_IsGuard(actor))) {
        return;
    }
    frames = (s32)((GET_SETTING(double, "freeze_length") * 20.0) + 0.5);
    if (Execution_IsActive() && !Izuna_IsActive()) {
        frames = MIN(frames, 2); // Those already stop for a moment when they hit.
    }
    SetFreezeLength(CLAMP(frames, 1, 40));
    Enemy_StartFinishingBlow(play, actor);
}

void FreezeFrames_OnBigHit(PlayState* play, Actor* actor, s32 frames) {
    s32 usual = (s32)((GET_SETTING(double, "freeze_length") * 20.0) + 0.5);

    if (Link_IsReplaying() || (GET_SETTING(u32, "freeze_frames") == FREEZE_OFF)) {
        return;
    }
    SetFreezeLength(CLAMP(MAX(usual, frames), 1, 40));
    if (play->actorCtx.freezeFlashTimer == 0) {
        Enemy_StartFinishingBlow(play, actor);
    }
}

// A short one, however long the others are
void FreezeFrames_OnImpact(PlayState* play, Actor* actor) {
    if (Link_IsReplaying() || (GET_SETTING(u32, "freeze_frames") == FREEZE_OFF)) {
        return;
    }
    SetFreezeLength(GAME_FREEZE_FRAMES);
    if (play->actorCtx.freezeFlashTimer == 0) {
        Enemy_StartFinishingBlow(play, actor);
    }
    play->actorCtx.freezeFlashTimer = GAME_FREEZE_FRAMES; // At once
}

// Exactly this long and at once, without a sound, for several hits right after each other. Returns false if the player doesn't
// want that.
s32 FreezeFrames_OnStrike(PlayState* play, Actor* actor, s32 frames) {
    u32 setting = GET_SETTING(u32, "freeze_frames");

    if (Link_IsReplaying() || (setting == FREEZE_OFF) || ((setting == FREEZE_GUARDS) && !Guard_IsGuard(actor))) {
        return false;
    }
    SetFreezeLength(CLAMP(frames, 1, 10));
    play->actorCtx.freezeFlashTimer = GAME_FREEZE_FRAMES;
    return true;
}
