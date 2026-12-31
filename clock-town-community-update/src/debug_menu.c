#include "base.h"
#include "gun_wheel.h"
#include "libu64/gfxprint.h"
#include "recompconfig.h"
#include "link.h"

// Hold L and press Start for a menu that changes the time of day, and a few more things for trying out the mod.
//
// A new time loads the area again, the same way as the game does it at dawn. That puts everyone where they belong at that
// hour, and skips over events that would start when the clock runs past them, like the moon falling.

#define HOUR 0x10000 / 24
#define FIRST_HOUR 6 // Of a day, which ends at 5
#define LEFT 68
#define TOP 38
#define RIGHT 252
#define BOTTOM (Link_IsTogether() ? 182 : 169)
#define STUCK_TIME 20 // How long both buttons are held to open it when nothing else works
#define TEXT_SIZE 3000

typedef enum {
    ROW_TIME,
    ROW_DAY,
    ROW_CLOCK,
    ROW_POLICE,
    ROW_STARS,
    ROW_RESPAWN,
    ROW_PVP, // Only together with others
    ROW_MAX,
} Row;

static u8 sIsOpen;
static u8 sIsSeen;     // The game would let the player pause, so the menu may stay open too.
static u8 sIsWaiting;  // For all buttons to be let go
static u8 sIsStopped;  // The clock
static u8 sIsRefused;
static u8 sIsForced; // Opened while the game was waiting for something else
static s16 sHoldTime;
static s8 sRow;
static s8 sHour; // Since the start of the day, or -1 for no change
static s8 sDay;
static s16 sRepeat;
static u16 sHeldTime;
static Gfx sText[2][TEXT_SIZE];

static s32 GetDay(void) {
    return CLAMP(gSaveContext.save.day, 1, 3);
}

static s32 GetHour(void) {
    return ((gSaveContext.save.time / (HOUR)) + 24 - FIRST_HOUR) % 24;
}

static s32 IsChanged(void) {
    return (sHour >= 0) || (sDay != GetDay());
}

static void Travel(PlayState* play, Player* player) {
    s32 hour = ((sHour >= 0) ? sHour : GetHour()) + FIRST_HOUR;

    if (Vehicle_IsDriving() || !IsSafeToAttack(play, player)) {
        sIsRefused = true;
        Audio_PlaySfx(NA_SE_SY_ERROR);
        return;
    }
    if (sHour >= 0) {
        // One minute later, because the change between day and night happens at exactly 6.
        gSaveContext.save.time = CLOCK_TIME(hour % 24, 1);
    }
    if (sDay != GetDay()) {
        gSaveContext.save.day = sDay - 1;
        gSaveContext.save.eventDayCount = sDay - 1;
        Sram_IncrementDay();
    }
    gSaveContext.save.isNight = (gSaveContext.save.time >= CLOCK_TIME(18, 0)) || (gSaveContext.save.time < CLOCK_TIME(6, 0));
    gSaveContext.timerStates[TIMER_ID_MOON_CRASH] = TIMER_STATE_OFF;
    sHeldTime = gSaveContext.save.time;

    Play_SetRespawnData(play, RESPAWN_MODE_DOWN, gSaveContext.save.entrance, play->roomCtx.curRoom.num,
                        PLAYER_PARAMS(0xFF, PLAYER_START_MODE_B), &player->actor.world.pos, player->actor.shape.rot.y);
    func_80169EFC(play);
    gSaveContext.respawnFlag = -4; // Not hurt by a fall
    sIsOpen = false;
    Audio_PlaySfx(NA_SE_SY_DECIDE);
}

// For whoever is stuck: back to where he came into the area, whatever the game is waiting for.
static void Respawn(PlayState* play) {
    MessageContext* msgCtx = &play->msgCtx;

    if ((play->transitionTrigger != TRANS_TRIGGER_OFF) || (play->transitionMode != TRANS_MODE_OFF)) {
        sIsRefused = true;
        Audio_PlaySfx(NA_SE_SY_ERROR);
        return;
    }
    msgCtx->msgLength = 0;
    msgCtx->msgMode = MSGMODE_NONE;
    msgCtx->currentTextId = 0;
    msgCtx->stateTimer = 0;
    msgCtx->ocarinaMode = OCARINA_MODE_END;
    gSaveContext.save.saveInfo.playerData.health = MAX(gSaveContext.save.saveInfo.playerData.health, 0x30);
    gSaveContext.save.cutsceneIndex = 0;
    gSaveContext.nextCutsceneIndex = 0xFFEF;
    gSaveContext.respawnFlag = 0;
    play->nextEntrance = gSaveContext.save.entrance;
    play->transitionType = TRANS_TYPE_FADE_BLACK;
    play->transitionTrigger = TRANS_TRIGGER_START;
    sIsOpen = false;
    Audio_PlaySfx(NA_SE_SY_DECIDE);
}

static void SwitchPolice(s32 isOn) {
    u32 word = isOn;

    Wanted_Switch(isOn);
    Link_Send(LINK_POLICE, &word, 1);
}

static void Change(s32 step) {
    s32 hour;

    sIsRefused = false;
    switch (sRow) {
        case ROW_TIME:
            hour = ((sHour >= 0) ? sHour : GetHour()) + step;
            if ((sHour < 0) && (step < 0) && ((gSaveContext.save.time % (HOUR)) > CLOCK_TIME(0, 2))) {
                hour++; // Back to the start of this hour first
            }
            if (((hour < 0) && (sDay == 1)) || ((hour > 23) && (sDay == 3))) {
                Audio_PlaySfx(NA_SE_SY_ERROR);
                return;
            }
            sDay += (hour < 0) ? -1 : (hour > 23) ? 1 : 0;
            sHour = (hour + 24) % 24;
            break;
        case ROW_DAY:
            sDay = CLAMP(sDay + step, 1, 3);
            break;
        case ROW_CLOCK:
            {
                u32 isStopped = !sIsStopped;

                DebugMenu_SetClock(isStopped);
                Link_Send(LINK_CLOCK, &isStopped, 1);
            }
            break;
        case ROW_POLICE:
            SwitchPolice(!Wanted_IsEnabled());
            break;
        case ROW_PVP:
            Link_SwitchPvp(!Link_IsPvp());
            break;
        case ROW_STARS:
            if (!Wanted_IsEnabled()) {
                if (step < 0) {
                    Audio_PlaySfx(NA_SE_SY_ERROR);
                    return;
                }
                SwitchPolice(true);
            }
            Wanted_SetStars(CLAMP(Wanted_GetStars() + step, 0, 6));
            return; // Has its own sound
        default:
            return;
    }
    Audio_PlaySfx(NA_SE_SY_CURSOR);
}

static void Press(PlayState* play, Player* player, u16 press, s32 x, s32 y) {
    if (press & (BTN_B | BTN_START)) {
        sIsOpen = false;
        Audio_PlaySfx(NA_SE_SY_CANCEL);
        return;
    }
    if (y != 0) {
        s32 count = Link_IsTogether() ? ROW_MAX : ROW_PVP;

        sRow = (sRow + y + count) % count;
        sIsRefused = false;
        Audio_PlaySfx(NA_SE_SY_CURSOR);
    } else if (x != 0) {
        Change(x);
    } else if (press & BTN_A) {
        if ((sRow == ROW_CLOCK) || (sRow == ROW_POLICE) || (sRow == ROW_PVP)) {
            Change(1);
        } else if (sRow == ROW_RESPAWN) {
            Respawn(play);
        } else if (IsChanged()) {
            Travel(play, player);
        }
    }
}

static void Open(s32 row) {
    sIsOpen = sIsWaiting = true;
    sIsRefused = sIsForced = false;
    sHour = -1;
    sRow = row;
    sDay = GetDay();
    sRepeat = 0;
    sHeldTime = gSaveContext.save.time;
    GunWheel_Cancel();
    Audio_PlaySfx(NA_SE_SY_DECIDE);
}

static void Control(PlayState* play, Player* player, Input* input) {
    s32 x = 0;
    s32 y = 0;

    if ((input->cur.stick_x > 35) || (input->cur.button & BTN_DRIGHT)) {
        x = 1;
    } else if ((input->cur.stick_x < -35) || (input->cur.button & BTN_DLEFT)) {
        x = -1;
    } else if ((input->cur.stick_y < -35) || (input->cur.button & BTN_DDOWN)) {
        y = 1;
    } else if ((input->cur.stick_y > 35) || (input->cur.button & BTN_DUP)) {
        y = -1;
    }
    if ((x == 0) && (y == 0)) {
        sRepeat = 0;
    } else if ((++sRepeat != 1) && ((sRepeat < 10) || ((sRepeat % 3) != 0) || (sRow >= ROW_CLOCK))) {
        x = y = 0; // Held: goes on after half a second
    }
    Press(play, player, input->press.button, x, y);
}

// Nobody else gets to see any of it.
static void TakeInput(Input* input) {
    if (!sIsOpen && (input->cur.button == 0)) {
        sIsWaiting = false;
    }
    input->press.button = input->cur.button = 0;
    input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
}

// The check below isn't reached while a text is open. Whoever is stuck there holds the buttons a little longer.
RECOMP_HOOK("Play_UpdateTransition") void DebugMenu_BeforeTransition(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);

    if ((player == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL) || (play->transitionTrigger != TRANS_TRIGGER_OFF) ||
        (play->transitionMode != TRANS_MODE_OFF) || (IS_PAUSED(&play->pauseCtx) && !Link_IsTogether())) {
        sHoldTime = 0;
        if (sIsForced) {
            sIsOpen = sIsWaiting = sIsForced = false;
        }
        return;
    }
    if (!sIsOpen && (GET_SETTING(u32, "debug_menu") == 0) && CHECK_BTN_ALL(input->cur.button, BTN_L | BTN_START)) {
        if (++sHoldTime == STUCK_TIME) {
            Open(ROW_RESPAWN);
            sIsForced = true;
        }
    } else {
        sHoldTime = 0;
    }
    if (sIsForced) {
        if (sIsOpen) {
            Control(play, player, input);
        }
        sIsSeen = true;
        TakeInput(input);
        if (!sIsOpen && !sIsWaiting) {
            sIsForced = false;
        }
    }
}

// This comes before the pause menu and everything else that looks at the buttons.
RECOMP_HOOK("KaleidoSetup_Update") void DebugMenu_OnPauseCheck(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);

    if ((player == NULL) || sIsForced || IS_PAUSED(&play->pauseCtx) || (play->gameOverCtx.state != GAMEOVER_INACTIVE) ||
        (play->transitionTrigger != TRANS_TRIGGER_OFF) || (play->transitionMode != TRANS_MODE_OFF)) {
        return;
    }
    if (!sIsOpen) {
        if ((GET_SETTING(u32, "debug_menu") == 0) && CHECK_BTN_ALL(input->cur.button, BTN_L) && (input->press.button & BTN_START) &&
            IsSafeToAttack(play, player)) {
            Open(ROW_TIME);
        }
    } else {
        Control(play, player, input);
    }
    if ((sRow == ROW_PVP) && !Link_IsTogether()) {
        sRow = ROW_RESPAWN; // The others have left.
    }
    sIsSeen = true;
    if (sIsOpen || sIsWaiting) {
        TakeInput(input);
    }
}

void DebugMenu_SetClock(s32 isStopped) {
    sIsStopped = isStopped;
    sHeldTime = gSaveContext.save.time;
}

s32 DebugMenu_IsClockStopped(void) {
    return sIsStopped;
}

void DebugMenu_PreUpdate(PlayState* play) {
    u16 passed = gSaveContext.save.time - sHeldTime;

    if (!sIsSeen) {
        sIsOpen = false; // Someone talks, or something else happens.
    }
    sIsSeen = false;
    // Holds the clock, but lets the game itself make bigger jumps.
    if ((sIsStopped || sIsOpen) && (passed < 0x20)) {
        gSaveContext.save.time = sHeldTime;
    } else {
        sHeldTime = gSaveContext.save.time;
    }
}

static void PrintRow(GfxPrint* printer, s32 row, const char* name, s32 isNew) {
    if (row == sRow) {
        GfxPrint_SetColor(printer, 255, 220, 90, 255);
    } else {
        GfxPrint_SetColor(printer, 205, 205, 215, 255);
    }
    GfxPrint_SetPosPx(printer, LEFT + 10, TOP + 24 + (row * 13));
    GfxPrint_Printf(printer, "%s", name);
    if (isNew) {
        GfxPrint_SetColor(printer, 120, 255, 140, 255);
    }
    GfxPrint_SetPosPx(printer, LEFT + 88, TOP + 24 + (row * 13));
}

void DebugMenu_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* text = sText[gfxCtx->gfxPoolIdx & 1];
    GfxPrint printer;
    s32 minutes = (gSaveContext.save.time * (24 * 60)) / 0x10000;

    if (!sIsOpen) {
        return;
    }
    if (sHour >= 0) {
        minutes = ((sHour + FIRST_HOUR) % 24) * 60;
    }

    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, text);
    GfxPrint_SetColor(&printer, 255, 255, 255, 255);
    GfxPrint_SetPosPx(&printer, LEFT + 52, TOP + 7);
    GfxPrint_Printf(&printer, "DEBUG MENU");
    PrintRow(&printer, ROW_TIME, "Time", sHour >= 0);
    GfxPrint_Printf(&printer, "%02d:%02d", minutes / 60, minutes % 60);
    PrintRow(&printer, ROW_DAY, "Day", sDay != GetDay());
    GfxPrint_Printf(&printer, "%d", sDay);
    PrintRow(&printer, ROW_CLOCK, "Clock", false);
    GfxPrint_Printf(&printer, sIsStopped ? "stopped" : "running");
    PrintRow(&printer, ROW_POLICE, "Police", false);
    GfxPrint_Printf(&printer, Wanted_IsEnabled() ? "on" : "off");
    PrintRow(&printer, ROW_STARS, "Stars", false);
    if (Wanted_IsEnabled()) {
        GfxPrint_Printf(&printer, "%d", Wanted_GetStars());
    } else {
        GfxPrint_Printf(&printer, "off");
    }
    PrintRow(&printer, ROW_RESPAWN, "Respawn", false);
    if (Link_IsTogether()) {
        PrintRow(&printer, ROW_PVP, "PVP", false);
        GfxPrint_Printf(&printer, Link_IsPvp() ? "on" : "off");
    }

    GfxPrint_SetPosPx(&printer, LEFT + 10, BOTTOM - 21);
    if (sIsRefused) {
        GfxPrint_SetColor(&printer, 255, 110, 90, 255);
        GfxPrint_Printf(&printer, "Not right now");
    } else if (sRow == ROW_RESPAWN) {
        GfxPrint_SetColor(&printer, 120, 255, 140, 255);
        GfxPrint_Printf(&printer, "A: to the entrance");
    } else if (IsChanged()) {
        GfxPrint_SetColor(&printer, 120, 255, 140, 255);
        GfxPrint_Printf(&printer, "A: go to this time");
    } else {
        GfxPrint_SetColor(&printer, 150, 150, 165, 255);
        GfxPrint_Printf(&printer, "Stick, A    B: back");
    }
    text = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);
    gSPEndDisplayList(text++);

    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 150, 130, 70, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT - 1, TOP - 1, RIGHT + 1, BOTTOM + 1);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 14, 14, 24, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT, TOP, RIGHT, BOTTOM);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 45, 42, 60, 255);
    gDPFillRectangle(OVERLAY_DISP++, LEFT + 5, TOP + 22 + (sRow * 13), RIGHT - 5, TOP + 34 + (sRow * 13));
    gDPPipeSync(OVERLAY_DISP++);
    gSPDisplayList(OVERLAY_DISP++, sText[gfxCtx->gfxPoolIdx & 1]);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
