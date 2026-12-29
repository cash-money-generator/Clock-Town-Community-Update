#include "attack_all_npcs.h"
#include "libu64/gfxprint.h"

// How many Magic Beans to buy at once. The seller hands over one like always, and the rest comes along with it.

#define BEAN_PRICE 10
#define MAX_BEANS 20
#define TEXT_SCRUB_OFFER 0x15EA // "Do you need any?"
#define TEXT_LEFT 122
#define TEXT_TOP 177

static PlayState* sPlay;
static Gfx sText[2][400];
static s16 sCount = 1;
static s16 sMost;
static s16 sHeldFor;
static s8 sHeld;
static u8 sIsAsked; // The question is on the screen
static s16 sExtra; // Paid for, but not here yet
static s16 sWaitTime;
static s8 sBefore;

static s32 IsBeanOffer(PlayState* play) {
    Actor* seller = GET_PLAYER(play)->talkActor;

    if ((seller == NULL) || (seller->update == NULL) || (Message_GetState(&play->msgCtx) != TEXT_STATE_CHOICE) ||
        (INV_CONTENT(ITEM_MAGIC_BEANS) != ITEM_MAGIC_BEANS)) {
        return false;
    }
    return (seller->id == ACTOR_EN_MS) ||
           ((seller->id == ACTOR_EN_AKINDONUTS) && (play->msgCtx.currentTextId == TEXT_SCRUB_OFFER));
}

static void Choose(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    s32 way = 0;

    if ((input->cur.stick_x > 30) || CHECK_BTN_ALL(input->cur.button, BTN_DRIGHT)) {
        way = 1;
    } else if ((input->cur.stick_x < -30) || CHECK_BTN_ALL(input->cur.button, BTN_DLEFT)) {
        way = -1;
    }
    if (way != sHeld) {
        sHeld = way;
        sHeldFor = 0;
    } else {
        sHeldFor++;
    }
    // Once, and then faster while it's held
    if ((way != 0) && ((sHeldFor == 0) || ((sHeldFor > 7) && ((sHeldFor & 1) == 0)))) {
        s32 next = sCount + way;

        if (sHeldFor == 0) {
            next = (next < 1) ? sMost : (next > sMost) ? 1 : next; // Around, but only with a new press
        }
        next = CLAMP(next, 1, sMost);
        if (next != sCount) {
            sCount = next;
            Audio_PlaySfx(NA_SE_SY_CURSOR);
        }
    }
}

void BeanShop_Update(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);

    sPlay = play;
    if (sExtra > 0) {
        if (AMMO(ITEM_MAGIC_BEANS) > sBefore) {
            s32 count = MIN(sExtra, MAX_BEANS - AMMO(ITEM_MAGIC_BEANS));

            AMMO(ITEM_MAGIC_BEANS) += count;
            Rupees_ChangeBy(-count * BEAN_PRICE);
            sExtra = 0;
        } else if (--sWaitTime <= 0) {
            sExtra = 0; // Never got the first one either
        }
    }
    // The seller has already seen the button in this frame.
    if (sIsAsked && CHECK_BTN_ALL(input->press.button, BTN_A) && (play->msgCtx.choiceIndex == 0) && (sMost > 0)) {
        sExtra = sCount - 1;
        sBefore = AMMO(ITEM_MAGIC_BEANS);
        sWaitTime = 200;
        sIsAsked = false;
        return;
    }
    if (!IsBeanOffer(play)) {
        sIsAsked = false;
        return;
    }
    if (!sIsAsked) {
        sIsAsked = true;
        sCount = 1;
        sHeld = 0;
    }
    sMost = MIN(MAX_BEANS - AMMO(ITEM_MAGIC_BEANS), gSaveContext.save.saveInfo.playerData.rupees / BEAN_PRICE);
    if (sMost > 1) {
        Choose(play);
    }
}

// After the text box, so that it's in front of it
RECOMP_HOOK_RETURN("Message_Draw") void BeanShop_Draw(void) {
    GraphicsContext* gfxCtx;
    GfxPrint printer;
    Gfx* text;

    if (!sIsAsked || (sPlay == NULL) || (sMost < 1)) {
        return;
    }
    gfxCtx = sPlay->state.gfxCtx;
    text = sText[gfxCtx->gfxPoolIdx & 1];
    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, text);
    if (sPlay->msgCtx.choiceIndex == 0) {
        GfxPrint_SetColor(&printer, 255, 255, 255, 255);
    } else {
        GfxPrint_SetColor(&printer, 120, 120, 130, 255);
    }
    GfxPrint_SetPosPx(&printer, TEXT_LEFT, TEXT_TOP);
    GfxPrint_Printf(&printer, (sMost > 1) ? "< %d >" : "  %d", sCount);
    GfxPrint_SetPosPx(&printer, TEXT_LEFT + 60, TEXT_TOP);
    GfxPrint_Printf(&printer, "%d Rupees", sCount * BEAN_PRICE);
    text = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);
    gSPEndDisplayList(text++);

    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gSPDisplayList(OVERLAY_DISP++, sText[gfxCtx->gfxPoolIdx & 1]);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
