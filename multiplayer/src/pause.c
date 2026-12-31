#include "modding.h"
#include "global.h"
#include "kaleido_manager.h"
#include "z64bombers_notebook.h"
#include "z64shrink_window.h"
#include "recomputils.h"
#include "net.h"
#include "menu.h"
#include "pause.h"

// The world goes on behind the inventory while playing together.
//
// The game stops everything as long as the inventory is open, and loads it over the player's code and over the models of
// the area. Here it gets memory of its own. Everything in the world is then told that nothing is open, and that nobody
// touches the buttons, while the inventory itself still sees both.

extern void* sKaleidoAreaPtr;
extern u8 sBombersNotebookOpen;

void Play_UpdateMain(PlayState* this);
void AudioThread_QueueCmdS32(u32 cmd, s32 data);
void AudioOcarina_SetInstrument(u8 ocarinaInstrumentId);

#define CODE_SIZE 0x40000
#define PICTURES_SIZE 0x280000
#define LIST_SIZE 0x20000 // The game has this much for everything
#define LISTS 3
#define UNMUTE_ALL 0xF2FF0000
#define NORMAL_SPEED 3
#define NO_ITEM 999

static PlayState* sPlay;
static s32 sIsLive;
static s32 sIsHidden;
static u16 sState;
static u16 sEditor;
static Input sInput;
static s32 sHasInput;

static u8* sCode;
static u8* sPictures;
static u8* sLists[LISTS];
static s32 sList;

static void* sOldSpace;
static u8 sOldCount;
static s32 sIsSwapped;
static TwoHeadGfxArena sOldOpa;
static s32 sIsDrawing;

static s32 sBars; // The black ones above and below

static ActorFunc sPlayerUpdate;

s32 Pause_IsLive(void) {
    return sIsLive;
}

// Only then does the world stand still.
s32 Pause_IsStopped(PlayState* play) {
    return IS_PAUSED(&play->pauseCtx) && !sIsLive;
}

static void* Align(void* memory) {
    return (void*)(((uintptr_t)memory + 0x3F) & ~0x3F);
}

static s32 HasMemory(void) {
    s32 i;

    if (sCode == NULL) {
        u8* memory = recomp_alloc(CODE_SIZE + PICTURES_SIZE + (LISTS * LIST_SIZE) + 0x40);

        if (memory == NULL) {
            return false;
        }
        sCode = Align(memory);
        sPictures = sCode + CODE_SIZE;
        for (i = 0; i < LISTS; i++) {
            sLists[i] = sPictures + PICTURES_SIZE + (i * LIST_SIZE);
        }
    }
    return true;
}

static void Hide(PlayState* play, s32 takesInput) {
    if (!sIsLive) {
        return;
    }
    if (!sIsHidden) {
        sState = play->pauseCtx.state;
        sEditor = play->pauseCtx.debugEditor;
        play->pauseCtx.state = PAUSE_STATE_OFF;
        play->pauseCtx.debugEditor = DEBUG_EDITOR_NONE;
        sIsHidden = true;
    }
    if (takesInput && !sHasInput) {
        Input* input = CONTROLLER1(&play->state);

        sInput = *input;
        bzero(input, sizeof(Input));
        sHasInput = true;
    }
}

static void Show(PlayState* play) {
    if (sIsHidden) {
        play->pauseCtx.state = sState;
        play->pauseCtx.debugEditor = sEditor;
        sIsHidden = false;
    }
    if (sHasInput) {
        *CONTROLLER1(&play->state) = sInput;
        sHasInput = false;
    }
}

// The map after the song that takes you places: he waits for it with the ocarina in his hands.
static void Wait(Actor* thisx, PlayState* play) {
}

static void StopPlayer(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if ((sPlayerUpdate == NULL) && (sState >= PAUSE_STATE_OWL_WARP_0) && (sState <= PAUSE_STATE_OWL_WARP_6)) {
        sPlayerUpdate = player->actor.update;
        player->actor.update = Wait;
    }
}

static void ContinuePlayer(PlayState* play) {
    if (sPlayerUpdate != NULL) {
        if (GET_PLAYER(play)->actor.update == Wait) {
            GET_PLAYER(play)->actor.update = sPlayerUpdate;
        }
        sPlayerUpdate = NULL;
    }
}

static void Begin(PlayState* play) {
    if (sIsLive || (gInfo[INFO_LINK] != LINK_CONNECTED) ||
        ((play->pauseCtx.state != PAUSE_STATE_OPENING_0) && (play->pauseCtx.state != PAUSE_STATE_OWL_WARP_0)) ||
        !HasMemory()) {
        return;
    }
    sIsLive = true;
    // Everything stays as loud as it was.
    Audio_SetPauseState(false);
    AudioThread_QueueCmdS32(UNMUTE_ALL, 0);
}

static void End(PlayState* play) {
    ContinuePlayer(play);
    sIsLive = false;
    R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_OFF;
}

// ---- The world ----

RECOMP_HOOK("Play_Init") void Pause_OnPlayInit(GameState* thisx) {
    sIsLive = sIsHidden = sHasInput = sIsSwapped = sIsDrawing = false;
    sPlayerUpdate = NULL;
}

RECOMP_HOOK("Play_UpdateMain") void Pause_BeforeUpdate(PlayState* play) {
    sPlay = play;
    Begin(play); // The map of the song: opened by the last update
    if (sIsLive) {
        if (!IS_PAUSED(&play->pauseCtx)) {
            End(play);
            return;
        }
        // The inventory would run the game faster, and the world along with it.
        GameState_SetFramerateDivisor(&play->state, NORMAL_SPEED);
        R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_READY;
    }
}

RECOMP_HOOK("Play_UpdateTransition") void Pause_BeforeTransition(PlayState* play) {
    sPlay = play;
}

static s32 IsCheckNext(PlayState* play) {
    MessageContext* msgCtx = &play->msgCtx;

    return (gSaveContext.gameMode == GAMEMODE_NORMAL) && (play->gameOverCtx.state == GAMEOVER_INACTIVE) &&
           ((msgCtx->msgMode == MSGMODE_NONE) ||
            ((msgCtx->currentTextId == 0xFF) && (msgCtx->msgMode == MSGMODE_TEXT_DONE) &&
             (msgCtx->textboxEndType == TEXTBOX_ENDTYPE_PAUSE_MENU)) ||
            ((msgCtx->currentTextId >= 0x100) && (msgCtx->currentTextId <= 0x200)));
}

static void HideFromWorld(PlayState* play) {
    if (sIsLive) {
        Hide(play, true);
        StopPlayer(play);
    }
}

// With a text on the screen, the game doesn't get to the check below.
RECOMP_HOOK_RETURN("Play_UpdateTransition") void Pause_AfterTransition(void) {
    if (!IsCheckNext(sPlay)) {
        HideFromWorld(sPlay);
    }
}

RECOMP_HOOK_RETURN("KaleidoSetup_Update") void Pause_AfterCheck(void) {
    PlayState* play = sPlay;

    if (play == NULL) {
        return;
    }
    if (!sIsLive) {
        Begin(play);
        if (sIsLive) {
            GameState_SetFramerateDivisor(&play->state, NORMAL_SPEED);
            R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_READY;
        }
    }
    HideFromWorld(play);
}

// The first thing after everything in the world has moved
RECOMP_HOOK("Skybox_Update") void Pause_AfterWorld(SkyboxContext* skyboxCtx) {
    if (sIsLive && (sPlay != NULL)) {
        ContinuePlayer(sPlay);
        Show(sPlay);
    }
}

RECOMP_HOOK("Environment_Update") void Pause_BeforeEnvironment(PlayState* play) {
    Hide(play, false); // So that time goes on
}

RECOMP_HOOK_RETURN("Environment_Update") void Pause_AfterEnvironment(void) {
    if (sIsLive) {
        Show(sPlay);
    }
}

RECOMP_HOOK_RETURN("Play_UpdateMain") void Pause_AfterUpdate(void) {
    if (sIsLive) {
        ContinuePlayer(sPlay);
        Show(sPlay);
    }
}

// The notebook is a screen of its own, and nothing else is updated behind it.
RECOMP_HOOK_RETURN("Play_Update") void Pause_AfterPlayUpdate(void) {
    PlayState* play = sPlay;

    if (sIsLive && sBombersNotebookOpen && (play != NULL) && play->pauseCtx.bombersNotebookOpen) {
        MessageContext* msgCtx = &play->msgCtx;
        Input input = *CONTROLLER1(&play->state);
        u8 mode = msgCtx->msgMode;
        s32 length = msgCtx->msgLength;
        u16 text = msgCtx->currentTextId;

        bzero(CONTROLLER1(&play->state), sizeof(Input));
        msgCtx->msgMode = MSGMODE_NONE;
        msgCtx->msgLength = 0;
        Play_UpdateMain(play);
        *CONTROLLER1(&play->state) = input;
        if ((msgCtx->msgMode == MSGMODE_NONE) && play->pauseCtx.bombersNotebookOpen) {
            msgCtx->msgMode = mode;
            msgCtx->msgLength = length;
            msgCtx->currentTextId = text;
        }
    }
}

// ---- The inventory ----

// Something else needs the screen.
static s32 IsInTheWay(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if ((play->transitionTrigger != TRANS_TRIGGER_OFF) || (play->transitionMode != TRANS_MODE_OFF) ||
        (play->gameOverCtx.state != GAMEOVER_INACTIVE) || (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        return true;
    }
    if ((play->pauseCtx.state >= PAUSE_STATE_OWL_WARP_0) && (play->pauseCtx.state <= PAUSE_STATE_OWL_WARP_6)) {
        return false;
    }
    return (play->csCtx.state != CS_STATE_IDLE) || (player->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING)) ||
           Player_InCsMode(play);
}

static void Close(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    s32 isMap = (pauseCtx->state >= PAUSE_STATE_OWL_WARP_2) && (pauseCtx->state <= PAUSE_STATE_OWL_WARP_6);

    if ((pauseCtx->state <= PAUSE_STATE_OPENING_2) || (pauseCtx->state == PAUSE_STATE_OWL_WARP_0) ||
        (pauseCtx->state == PAUSE_STATE_OWL_WARP_1) || (pauseCtx->state == PAUSE_STATE_OWL_WARP_2) ||
        (pauseCtx->state == PAUSE_STATE_UNPAUSE_CLOSE) || (pauseCtx->mainState == PAUSE_MAIN_STATE_EQUIP_ITEM) ||
        (pauseCtx->mainState == PAUSE_MAIN_STATE_EQUIP_MASK)) {
        return; // In a moment
    }
    if (pauseCtx->itemDescriptionOn) {
        Message_CloseTextbox(play);
        pauseCtx->itemDescriptionOn = false;
    }
    if (pauseCtx->bombersNotebookOpen) {
        sBombersNotebookOpen = false;
        pauseCtx->bombersNotebookOpen = false;
        Message_CloseTextbox(play);
    }
    if (isMap) {
        pauseCtx->pageIndex = pauseCtx->unk_2C8;
        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = pauseCtx->unk_2CA;
        R_PAUSE_OWL_WARP_ALPHA = 0;
    } else {
        AudioOcarina_SetInstrument(OCARINA_INSTRUMENT_OFF);
    }
    Interface_SetAButtonDoAction(play, DO_ACTION_NONE);
    Audio_PlaySfx_PauseMenuOpenOrClose(SFX_PAUSE_MENU_CLOSE);
    pauseCtx->state = PAUSE_STATE_UNPAUSE_CLOSE;
    pauseCtx->mainState = PAUSE_MAIN_STATE_IDLE;
    pauseCtx->savePromptState = PAUSE_SAVEPROMPT_STATE_APPEARING;
    pauseCtx->itemPageRoll = pauseCtx->mapPageRoll = pauseCtx->questPageRoll = pauseCtx->maskPageRoll = 160.0f;
    pauseCtx->namedItem = NO_ITEM;
    pauseCtx->alpha = 0;
    play->interfaceCtx.startAlpha = 0;
}

// The inventory's code in place of the player's, as far as the game knows
static void SwapCode(s32 isInventory) {
    KaleidoMgrOverlay* inventory = &gKaleidoMgrOverlayTable[KALEIDO_OVL_KALEIDO_SCOPE];

    if (!isInventory) {
        gKaleidoMgrCurOvl = &gKaleidoMgrOverlayTable[KALEIDO_OVL_PLAYER_ACTOR];
        return;
    }
    if (inventory->loadedRamAddr != sCode) {
        void* area = sKaleidoAreaPtr;

        sKaleidoAreaPtr = sCode;
        KaleidoManager_LoadOvl(inventory);
        sKaleidoAreaPtr = area;
    }
    gKaleidoMgrCurOvl = inventory;
}

RECOMP_HOOK("KaleidoScopeCall_Update") void Pause_BeforeInventory(PlayState* play) {
    if (!sIsLive || !IS_PAUSED(&play->pauseCtx)) {
        return;
    }
    if (IsInTheWay(play)) {
        Close(play);
    }
    SwapCode(true);
    sOldSpace = play->objectCtx.spaceStart;
    sOldCount = play->objectCtx.numEntries;
    play->objectCtx.spaceStart = sPictures;
    // It waits for the bars to go away before it opens, but whoever aims or looks at someone keeps them there.
    sBars = ShrinkWindow_Letterbox_GetSize();
    ShrinkWindow_Letterbox_SetSize(0);
    play->objectCtx.numEntries = 0; // Nothing was overwritten, so nothing has to be loaded again.
    sIsSwapped = true;
}

RECOMP_HOOK("KaleidoScopeCall_LoadPlayer") void Pause_BeforeLoadPlayer(void) {
    if (sIsSwapped) {
        SwapCode(false); // It's still there.
    }
}

RECOMP_HOOK_RETURN("KaleidoScopeCall_Update") void Pause_AfterInventory(void) {
    PlayState* play = sPlay;

    if (!sIsSwapped) {
        return;
    }
    sIsSwapped = false;
    ShrinkWindow_Letterbox_SetSize(sBars);
    play->objectCtx.spaceStart = sOldSpace;
    play->objectCtx.numEntries = sOldCount;
    SwapCode(false);
    if (IS_PAUSED(&play->pauseCtx)) {
        R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_READY;
    } else {
        End(play);
    }
}

// ---- Drawing ----

RECOMP_HOOK("Play_DrawMain") void Pause_BeforeDraw(PlayState* play) {
    sPlay = play;
    if (sIsLive) {
        Hide(play, false);
        R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_OFF;
    }
}

static void ShowDrawing(PlayState* play) {
    if (sIsLive) {
        Show(play);
        R_PAUSE_BG_PRERENDER_STATE = PAUSE_BG_PRERENDER_READY;
    }
}

RECOMP_HOOK("Play_PostWorldDraw") void Pause_AfterWorldDraw(PlayState* play) {
    ShowDrawing(play);
}

RECOMP_HOOK_RETURN("Play_DrawMain") void Pause_AfterDraw(void) {
    ShowDrawing(sPlay);
}

// It's made to be drawn first. Now it goes into a list of its own, which comes after everything see-through in the world.
RECOMP_HOOK("KaleidoScopeCall_Draw") void Pause_BeforeInventoryDraw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;

    if (!sIsLive || (gKaleidoMgrOverlayTable[KALEIDO_OVL_KALEIDO_SCOPE].loadedRamAddr != sCode) ||
        ((play->pauseCtx.state >= PAUSE_STATE_OWL_WARP_0) && (play->pauseCtx.state <= PAUSE_STATE_OWL_WARP_2))) {
        // Its pictures aren't there yet. With the player's code in place, the game doesn't draw it.
        return;
    }
    SwapCode(true);
    sOldOpa = gfxCtx->polyOpa;
    sList = (sList + 1) % LISTS;
    gfxCtx->polyOpa.size = LIST_SIZE;
    gfxCtx->polyOpa.start = sLists[sList];
    gfxCtx->polyOpa.p = (Gfx*)sLists[sList];
    gfxCtx->polyOpa.d = (Gfx*)(sLists[sList] + LIST_SIZE);
    sIsDrawing = true;
}

RECOMP_HOOK_RETURN("KaleidoScopeCall_Draw") void Pause_AfterInventoryDraw(void) {
    GraphicsContext* gfxCtx;

    if (!sIsDrawing) {
        return;
    }
    gfxCtx = sPlay->state.gfxCtx;
    sIsDrawing = false;
    gSPEndDisplayList(gfxCtx->polyOpa.p++);
    gfxCtx->polyOpa = sOldOpa;
    gSPDisplayList(gfxCtx->overlay.p++, sLists[sList]);
    SwapCode(false);
}

// ---- What the A button says ----

// The player keeps saying what it does for him. While the inventory is open, it says what it does there.
static InterfaceContext* sLabel;
static u16 sLabelAction;

RECOMP_HOOK("Interface_SetAButtonDoAction") void Pause_BeforeLabel(PlayState* play, u16 action) {
    sLabel = NULL;
    if (sIsLive && sIsHidden) {
        sLabel = &play->interfaceCtx;
        sLabelAction = sLabel->aButtonDoAction;
        sLabel->aButtonDoAction = action; // So that nothing seems to change
    }
}

RECOMP_HOOK_RETURN("Interface_SetAButtonDoAction") void Pause_AfterLabel(void) {
    if (sLabel != NULL) {
        sLabel->aButtonDoAction = sLabelAction;
        sLabel = NULL;
    }
}
