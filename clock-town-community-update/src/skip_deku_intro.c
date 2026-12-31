#include "gun_executions.h"
#include "flesh.h"
#include "zora_show.h"
#include "brawl.h"
#include "sneakers.h"
#include "guns.h"
#include "recompconfig.h"

// Skips the part of a new game that is played as Deku Link.
//
// The opening in the forest plays normally. Once the player would get control as Deku Link, the game moves on to South
// Clock Town with the state a normal save has after that part: human again, with the Ocarina, the Deku Mask, the Song of
// Time, the Song of Healing and magic. The game then starts the first day just like when loading such a save.

// True only between being cursed and first reaching Clock Town, so existing saves are never affected.
static s32 IsInDekuIntro(void) {
    return (gSaveContext.gameMode == GAMEMODE_NORMAL) && !gSaveContext.save.isFirstCycle &&
           (gSaveContext.save.playerForm == PLAYER_FORM_DEKU) && (INV_CONTENT(ITEM_MASK_DEKU) != ITEM_MASK_DEKU) &&
           (recomp_get_config_u32("skip_deku_intro") == 0);
}

void SkipDekuIntro_Update(PlayState* play) {
    if (!IsInDekuIntro() || (GET_PLAYER(play) == NULL)) {
        return;
    }

    // Let the cutscene finish. If it leads to another scene by itself, that scene is replaced in Play_Destroy.
    if ((play->transitionTrigger == TRANS_TRIGGER_OFF) && (play->transitionMode == TRANS_MODE_OFF) &&
        (play->csCtx.state == CS_STATE_IDLE) && (CutsceneManager_GetCurrentCsId() == CS_ID_NONE) &&
        (play->msgCtx.msgMode == MSGMODE_NONE) && !Player_InCsMode(play)) {
        play->nextEntrance = ENTRANCE(SOUTH_CLOCK_TOWN, 0);
        gSaveContext.nextCutsceneIndex = 0;
        play->transitionType = TRANS_TYPE_FADE_BLACK;
        play->transitionTrigger = TRANS_TRIGGER_START;
    }
}

RECOMP_HOOK("Play_Destroy") void SkipDekuIntro_OnPlayDestroy(GameState* thisx) {
    PlayState* play = (PlayState*)thisx;

    Splatter_Reset();
    Flesh_Reset();
    Respawn_OnPlayDestroy();
    Townsfolk_Reset();
    Destruction_Reset();
    Execution_Reset();
    Grab_Reset();
    Izuna_Reset();
    GunExec_Reset();
    ZoraShow_Reset();
    Brawl_Reset();
    Burrow_Reset();
    Sprout_Reset();
    Bloody_Reset();
    Feral_Reset();
    ModCamera_Reset();
    Vest_Reset();
    Props_Reset();
    Sneakers_Reset();
    Guard_Reset();
    Army_Reset();
    Water_Reset();
    TreeFire_Reset();
    Guns_Reset();
    Vehicle_OnPlayDestroy(play);

    if (!IsInDekuIntro()) {
        return;
    }

    gSaveContext.save.playerForm = PLAYER_FORM_HUMAN;
    gSaveContext.save.equippedMask = PLAYER_MASK_NONE;
    gSaveContext.save.hasTatl = true;
    gSaveContext.save.saveInfo.playerData.health = gSaveContext.save.saveInfo.playerData.healthCapacity;
    gSaveContext.save.saveInfo.playerData.isMagicAcquired = true;

    INV_CONTENT(ITEM_OCARINA_OF_TIME) = ITEM_OCARINA_OF_TIME;
    INV_CONTENT(ITEM_MASK_DEKU) = ITEM_MASK_DEKU;
    BUTTON_ITEM_EQUIP(0, EQUIP_SLOT_C_LEFT) = ITEM_OCARINA_OF_TIME;
    C_SLOT_EQUIP(0, EQUIP_SLOT_C_LEFT) = SLOT_OCARINA;
    BUTTON_ITEM_EQUIP(0, EQUIP_SLOT_C_DOWN) = ITEM_MASK_DEKU;
    C_SLOT_EQUIP(0, EQUIP_SLOT_C_DOWN) = SLOT_MASK_DEKU;
    SET_QUEST_ITEM(QUEST_SONG_TIME);
    SET_QUEST_ITEM(QUEST_SONG_HEALING);

    // Same events as the game's own debug save, except for WEEKEVENTREG_31_04: leaving that one unset makes Tatl explain
    // where to go next.
    SET_WEEKEVENTREG(WEEKEVENTREG_15_20);
    SET_WEEKEVENTREG(WEEKEVENTREG_59_04);
    gSaveContext.cycleSceneFlags[SCENE_INSIDETOWER].switch0 = 1;

    // Same as Sram_OpenSave when it loads a save from after the first cycle.
    gSaveContext.save.entrance = ENTRANCE(SOUTH_CLOCK_TOWN, 0);
    gSaveContext.nextCutsceneIndex = 0;
    gSaveContext.save.cutsceneIndex = 0;
    gSaveContext.save.day = 0;
    gSaveContext.save.time = CLOCK_TIME(6, 0) - 1;

    // Marks the first cycle as reached and saves, so loading this file starts in Clock Town from now on.
    Sram_SaveSpecialEnterClockTown(play);
}
