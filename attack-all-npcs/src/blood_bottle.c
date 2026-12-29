#include "attack_all_npcs.h"
#include "props.h"

// A bottle of blood. The game has a drink that nobody ever gives you: it can be carried, saved and drunk like any other,
// but has no picture, no description and does whatever a Poe does.

#define BLOOD_TEXT_ID (0x1700 + ITEM_OBABA_DRINK)
#define SNEAKERS_TEXT_ID (0x1700 + ITEM_MASK_BUNNY)

extern Color_RGB8 sPlayerBottleColors[PLAYER_BOTTLE_MAX];

static s32 HoldsBlood(Player* player) {
    return (player->itemAction == PLAYER_IA_BOTTLE_POE) && (player->heldItemButton > EQUIP_SLOT_B) &&
           (player->heldItemButton <= EQUIP_SLOT_C_RIGHT) &&
           (GET_CUR_FORM_BTN_ITEM(player->heldItemButton) == ITEM_OBABA_DRINK);
}

// Heals as much as half a bottle of milk: five hearts.
static Player* sDrinker;

RECOMP_HOOK("Player_Action_67") void BloodBottle_BeforeDrink(Player* player, PlayState* play) {
    sDrinker = NULL;
    if (HoldsBlood(player)) {
        sDrinker = player;
        player->itemAction = PLAYER_IA_BOTTLE_MILK_HALF;
        if ((player->av2.actionVar2 == 1) && ((play->gameplayFrames % 12) == 0)) {
            Bloody_Mouth(1); // Not all of it ends up inside.
        }
    }
}

RECOMP_HOOK_RETURN("Player_Action_67") void BloodBottle_AfterDrink(void) {
    if ((sDrinker != NULL) && (sDrinker->itemAction == PLAYER_IA_BOTTLE_MILK_HALF)) {
        sDrinker->itemAction = PLAYER_IA_BOTTLE_POE;
    }
    sDrinker = NULL;
}

static Color_RGB8 sPoeColor;
static s32 sIsRed;

void BloodBottle_BeforePlayerDraw(Player* player) {
    static const Color_RGB8 sBlood = { 150, 0, 0 };

    sIsRed = HoldsBlood(player);
    if (sIsRed) {
        sPoeColor = sPlayerBottleColors[PLAYER_BOTTLE_POE];
        sPlayerBottleColors[PLAYER_BOTTLE_POE] = sBlood;
    }
}

void BloodBottle_AfterPlayerDraw(void) {
    if (sIsRed) {
        sIsRed = false;
        sPlayerBottleColors[PLAYER_BOTTLE_POE] = sPoeColor;
    }
}

// The description in the pause menu
static PlayState* sTextPlay;
static u16 sTextId;

RECOMP_HOOK("func_801514B0") void BloodBottle_BeforeText(PlayState* play, u16 textId) {
    sTextPlay = ((textId == BLOOD_TEXT_ID) || (textId == SNEAKERS_TEXT_ID)) ? play : NULL;
    sTextId = textId;
}

RECOMP_HOOK_RETURN("func_801514B0") void BloodBottle_AfterText(void) {
    // Red name, new lines, the C button, and the end
    static const u8 sText[] = "\x06\x01\x5B\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"
                              "\x01"
                              "Blood\x00\x11"
                              "Still warm. Drink it with \xB2 to\x11"
                              "replenish your life energy.\xBF";
    static const u8 sSneakersText[] = "\x06\x01\x5B\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"
                                      "\x01"
                                      "Sneakers\x00\x11"
                                      "Wear them with \xB2 to run very\x11"
                                      "fast. Guards can't stand them.\xBF";
    const u8* text = (sTextId == SNEAKERS_TEXT_ID) ? sSneakersText : sText;
    s32 length = ((sTextId == SNEAKERS_TEXT_ID) ? sizeof(sSneakersText) : sizeof(sText)) - 1;
    MessageContext* msgCtx;

    if (sTextPlay == NULL) {
        return;
    }
    msgCtx = &sTextPlay->msgCtx;
    sTextPlay = NULL;
    if (gSaveContext.options.language == LANGUAGE_JPN) {
        return;
    }
    Lib_MemCpy(msgCtx->font.msgBuf.schar, (void*)text, length);
    msgCtx->msgLength = msgCtx->font.messageEnd = length;
    msgCtx->unk11F08 = msgCtx->font.msgBuf.wchar[0];
    msgCtx->unk11F18 = (msgCtx->unk11F08 & 0xF000) >> 0xC;
    msgCtx->unk11F0C = msgCtx->unk11F08 & 0xF;
}
