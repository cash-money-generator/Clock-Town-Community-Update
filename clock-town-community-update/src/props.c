#include "base.h"
#include "link.h"
#include "props.h"
#include "recompconfig.h"
#include "guns.h"
#include "corpses.h"
#include "sneakers.h"
#include "vehicle_models.h"
#include "zora_show.h"

// Things Link wears that aren't in the original game: the explosive vest takes the place of the Blast Mask, and the
// wooden log mask that of Kafei's Mask, together with a bat instead of the sword. The Bunny Hood is a pair of sneakers.
//
// The bat is swung with both hands, with the animations of the Great Fairy's Sword.
//
// While Link is drawn, the original models are swapped for empty ones and the positions of his limbs are remembered. The
// new models are drawn right after him.

typedef enum {
    PROP_TORSO,
    PROP_HEAD,
    PROP_HAND,
    PROP_BACK,
    PROP_LEFT_FOOT,
    PROP_RIGHT_FOOT,
    PROP_LEFT_SHIN,
    PROP_RIGHT_SHIN,
    PROP_MAX,
} PropPlace;

#define HUMAN_SWORD_DLS 6

extern Gfx* D_801C0B20[];              // Masks
extern Gfx* D_801C018C[];              // Hand with a sword
extern Gfx* gPlayerSheathedSwords[];
extern Gfx* gPlayerSwordSheaths[];
extern Gfx* gPlayerLeftHandClosedDLs[];

extern PlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lrolling_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Wrolling_kiru;

void Interface_LoadItemIconImpl(PlayState* play, u8 btn);

static Gfx sNothingDL[] = {
    gsSPEndDisplayList(),
};

static PlayState* sPlay;
static Player* sDrawn; // While Link is being drawn
static PlayState* sDrawPlay;
static Player* sFriend; // The other player, while he is being drawn
static u8 sIsFriend;
static MtxF sPlaceMtx[PROP_MAX];
static u8 sHasPlace[PROP_MAX];
static u8 sIsSwapped;
static u8 sHadBat;
static u8 sHasStance;
static PlayerModelIndices sSavedStance;
static Gfx* sSavedMasks[3];
static Gfx* sSavedSwords[3][HUMAN_SWORD_DLS];

static s32 IsWearing(Player* player, s32 mask) {
    return (player->transformation == PLAYER_FORM_HUMAN) && (player->currentMask == mask);
}

s32 Props_HasBat(Player* player) {
    return IsWearing(player, PLAYER_MASK_KAFEIS_MASK) && (GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SWORD) != EQUIP_VALUE_SWORD_NONE);
}

s32 Props_GetVestPos(Vec3f* pos) {
    Vec3f front = { 520.0f, 600.0f, 0.0f };

    if (!sHasPlace[PROP_TORSO]) {
        return false;
    }
    Matrix_Push();
    Matrix_Put(&sPlaceMtx[PROP_TORSO]);
    Matrix_MultVec3f(&front, pos);
    Matrix_Pop();
    return true;
}

// Holding, running and standing with a two-handed weapon, and the shield stays on his back until he raises it.
static void SetStance(s32 hasBat) {
    PlayerModelIndices* stance = &gPlayerModelTypes[PLAYER_MODELGROUP_ONE_HAND_SWORD];

    if (hasBat == sHasStance) {
        return;
    }
    sHasStance = hasBat;
    if (hasBat) {
        sSavedStance = *stance;
        stance->modelAnimType = PLAYER_ANIMTYPE_3;
        stance->rightHandType = PLAYER_MODELTYPE_RH_CLOSED;
        stance->sheathType = PLAYER_MODELTYPE_SHEATH_14;
    } else {
        *stance = sSavedStance;
    }
}

static void SwapModels(s32 hasBat) {
    s32 i;

    sSavedMasks[0] = D_801C0B20[PLAYER_MASK_BLAST - 1];
    sSavedMasks[1] = D_801C0B20[PLAYER_MASK_KAFEIS_MASK - 1];
    sSavedMasks[2] = D_801C0B20[PLAYER_MASK_BUNNY - 1];
    D_801C0B20[PLAYER_MASK_BUNNY - 1] = sNothingDL;
    D_801C0B20[PLAYER_MASK_BLAST - 1] = sNothingDL;
    D_801C0B20[PLAYER_MASK_KAFEIS_MASK - 1] = sNothingDL;

    for (i = 0; i < HUMAN_SWORD_DLS; i++) {
        sSavedSwords[0][i] = D_801C018C[i];
        sSavedSwords[1][i] = gPlayerSheathedSwords[i];
        sSavedSwords[2][i] = gPlayerSwordSheaths[i];
        if (hasBat) {
            D_801C018C[i] = gPlayerLeftHandClosedDLs[2 * PLAYER_FORM_HUMAN];
            // Not NULL, because the game only draws the shield on his back together with this.
            gPlayerSheathedSwords[i] = sNothingDL;
            gPlayerSwordSheaths[i] = sNothingDL;
        }
    }
    sIsSwapped = true;
}

static void RestoreModels(void) {
    s32 i;

    if (!sIsSwapped) {
        return;
    }
    sIsSwapped = false;
    D_801C0B20[PLAYER_MASK_BLAST - 1] = sSavedMasks[0];
    D_801C0B20[PLAYER_MASK_KAFEIS_MASK - 1] = sSavedMasks[1];
    D_801C0B20[PLAYER_MASK_BUNNY - 1] = sSavedMasks[2];
    for (i = 0; i < HUMAN_SWORD_DLS; i++) {
        D_801C018C[i] = sSavedSwords[0][i];
        gPlayerSheathedSwords[i] = sSavedSwords[1][i];
        gPlayerSwordSheaths[i] = sSavedSwords[2][i];
    }
}

// With his back to a wall, and even more so in a crater, the camera ends up in his head and nothing else is visible. Then
// he is left out of the picture. He is still drawn, because the guns need to know where his hands are, but the commands for
// it are thrown away.
static s32 sIsTooClose;
static Gfx* sDrawStart[2];

static void CheckCamera(PlayState* play, Player* player) {
    static const f32 sReach[PLAYER_FORM_MAX] = { 46.0f, 48.0f, 44.0f, 42.0f, 36.0f };
    f32 reach = sReach[CLAMP(player->transformation, 0, PLAYER_FORM_MAX - 1)] * (sIsTooClose ? 1.15f : 1.0f);

    sIsTooClose = false;
    if ((play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
        (play->activeCamId != CAM_ID_MAIN) ||
        // In first person the game shows only his arms, with the bow or the hookshot.
        (player->stateFlags1 & (PLAYER_STATE1_100000 | PLAYER_STATE1_20000000)) || Player_InCsMode(play) ||
        IsTextOpen(play) || Execution_IsActive() || Vehicle_IsDriving() || (play->pauseCtx.state != PAUSE_STATE_OFF)) {
        return;
    }
    sIsTooClose = (Math_Vec3f_DistXYZ(&play->view.eye, &player->bodyPartsPos[PLAYER_BODYPART_HEAD]) < reach) ||
                  (Math_Vec3f_DistXYZ(&play->view.eye, &player->bodyPartsPos[PLAYER_BODYPART_WAIST]) < (reach * 0.8f));
}

RECOMP_HOOK("Player_Draw") void Props_BeforePlayerDraw(Actor* thisx, PlayState* play) {
    RestoreModels();
    sDrawn = NULL;
    sIsFriend = (sFriend != NULL) && (thisx == &sFriend->actor);
    if ((thisx != &GET_PLAYER(play)->actor) && !sIsFriend) {
        return;
    }
    sDrawn = (Player*)thisx;
    sDrawPlay = play;
    bzero(sHasPlace, sizeof(sHasPlace));
    if (sDrawn->transformation == PLAYER_FORM_HUMAN) {
        SwapModels(Props_HasBat(sDrawn));
    }
    if (sIsFriend) {
        Bloody_BeforePlayerDraw(play, sDrawn);
        Guns_BeforePlayerDraw(play, sDrawn);
        Flinch_BeforePlayerDraw(play, sDrawn, gLinkPeer);
        return;
    }
    CheckCamera(play, sDrawn);
    sDrawStart[0] = play->state.gfxCtx->polyOpa.p;
    sDrawStart[1] = play->state.gfxCtx->polyXlu.p;
    Execution_BeforePlayerDraw(sDrawn);
    Grab_BeforePlayerDraw(sDrawn);
    Izuna_BeforePlayerDraw(sDrawn);
    BloodBottle_BeforePlayerDraw(sDrawn);
    Bloody_BeforePlayerDraw(play, sDrawn);
    Guns_BeforePlayerDraw(play, sDrawn);
    Flinch_BeforePlayerDraw(play, sDrawn, -1);
}

static void Remember(PropPlace place) {
    Matrix_Get(&sPlaceMtx[place]);
    sHasPlace[place] = true;
}

RECOMP_HOOK("Player_PostLimbDrawGameplay") void Props_AfterLimb(PlayState* play, s32 limbIndex, Gfx** dList1, Gfx** dList2) {
    Dismember_IgnoreLimbs(true);
    if (sDrawn != NULL) {
        Bloody_AfterLimb(limbIndex, *dList1, *dList2);
    }
    if (sDrawn != NULL) {
        ZoraShow_BeforeLimb(limbIndex, sIsFriend ? gLinkPeer : -1);
    }
    // Limbs without a model are hidden, for example in first person.
    if ((sDrawn == NULL) || (*dList1 == NULL)) {
        return;
    }
    Guns_AfterLimb(limbIndex);
    if ((limbIndex == PLAYER_LIMB_LEFT_HAND) && !sIsFriend) {
        Execution_AfterHand();
    }
    if (limbIndex == PLAYER_LIMB_TORSO) {
        Remember(PROP_TORSO);
    } else if (limbIndex == PLAYER_LIMB_HEAD) {
        Remember(PROP_HEAD);
    } else if (limbIndex == PLAYER_LIMB_LEFT_FOOT) {
        Remember(PROP_LEFT_FOOT);
    } else if (limbIndex == PLAYER_LIMB_RIGHT_FOOT) {
        Remember(PROP_RIGHT_FOOT);
    } else if (limbIndex == PLAYER_LIMB_LEFT_SHIN) {
        Remember(PROP_LEFT_SHIN);
    } else if (limbIndex == PLAYER_LIMB_RIGHT_SHIN) {
        Remember(PROP_RIGHT_SHIN);
    } else if ((limbIndex == PLAYER_LIMB_LEFT_HAND) && (sDrawn->leftHandType == PLAYER_MODELTYPE_LH_ONE_HAND_SWORD)) {
        Remember(PROP_HAND);
    } else if ((limbIndex == PLAYER_LIMB_SHEATH) && ((sDrawn->sheathType == PLAYER_MODELTYPE_SHEATH_12) ||
                                                    (sDrawn->sheathType == PLAYER_MODELTYPE_SHEATH_14))) {
        Remember(PROP_BACK);
    }
}

RECOMP_HOOK_RETURN("Player_PostLimbDrawGameplay") void Props_AfterLimbReturn(void) {
    ZoraShow_AfterLimb();
    Dismember_IgnoreLimbs(false);
}

static s32 HasPlasticVest(void) {
    return GET_SETTING(u32, "vest") == 1;
}

static void DrawAt(GraphicsContext* gfxCtx, PropPlace place, f32 x, f32 y, Gfx* dl) {
    OPEN_DISPS(gfxCtx);
    Matrix_Put(&sPlaceMtx[place]);
    Matrix_Translate(x, y, 0.0f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, dl);
    CLOSE_DISPS(gfxCtx);
}

static void FinishPlayer(void) {
    Player* player = sDrawn;
    PlayState* play = sDrawPlay;
    GraphicsContext* gfxCtx;
    s32 hasVest;
    s32 hasMask;
    s32 hasBat;
    s32 hasSneakers;

    RestoreModels();
    sDrawn = NULL;
    if (player != NULL) {
        Flinch_AfterPlayerDraw(player);
    }
    if (sIsFriend && (player != NULL)) {
        Guns_AfterPlayerDraw(play, player);
        Bloody_AfterFriendDraw(play, player);
    } else if (player != NULL) {
        Guns_AfterPlayerDraw(play, player);
        Execution_AfterPlayerDraw(player);
        Grab_AfterPlayerDraw(player);
        Izuna_AfterPlayerDraw(player);
        BloodBottle_AfterPlayerDraw();
        Bloody_AfterPlayerDraw(play, player);
    }
    if (player != NULL) {
        ZoraShow_Draw(play, player, sIsFriend ? gLinkPeer : -1);
    }
    if ((player == NULL) || (sIsFriend ? (Vest_IsFriendBlownUp(gLinkPeer) || Vest_IsFriendInPieces(gLinkPeer)) : Vest_IsBlownUp())) {
        return;
    }
    hasVest = IsWearing(player, PLAYER_MASK_BLAST) && sHasPlace[PROP_TORSO];
    hasMask = IsWearing(player, PLAYER_MASK_KAFEIS_MASK) && sHasPlace[PROP_HEAD];
    hasBat = Props_HasBat(player) && (sHasPlace[PROP_HAND] || sHasPlace[PROP_BACK]);
    hasSneakers = Sneakers_AreWorn(player) && sHasPlace[PROP_LEFT_FOOT] && sHasPlace[PROP_RIGHT_FOOT];
    if (!hasVest && !hasMask && !hasBat && !hasSneakers) {
        return;
    }

    gfxCtx = play->state.gfxCtx;
    OPEN_DISPS(gfxCtx);
    Matrix_Push();
    Gfx_SetupDL25_Opa(gfxCtx);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);

    if (hasSneakers) {
        Vehicle_SetReflections(play);
        DrawAt(gfxCtx, PROP_LEFT_FOOT, 0.0f, 0.0f, sneaker_left_dl);
        DrawAt(gfxCtx, PROP_RIGHT_FOOT, 0.0f, 0.0f, sneaker_right_dl);
        if (sHasPlace[PROP_LEFT_SHIN] && sHasPlace[PROP_RIGHT_SHIN]) {
            DrawAt(gfxCtx, PROP_LEFT_SHIN, 0.0f, 0.0f, sneakersock_left_dl);
            DrawAt(gfxCtx, PROP_RIGHT_SHIN, 0.0f, 0.0f, sneakersock_right_dl);
        }
    }
    if (hasMask) {
        DrawAt(gfxCtx, PROP_HEAD, 0.0f, 0.0f, sahur_mask_dl);
    }
    if (hasBat) {
        if (sHasPlace[PROP_HAND]) {
            DrawAt(gfxCtx, PROP_HAND, 130.0f, 350.0f, sahur_bat_dl);
        } else {
            DrawAt(gfxCtx, PROP_BACK, -200.0f, 0.0f, sahur_bat_dl);
        }
    }
    if (hasVest) {
        s32 isLit = Vest_IsLit(play);

        s32 isPlastic = HasPlasticVest();

        Vehicle_SetReflections(play); // For the clock and the buckles
        DrawAt(gfxCtx, PROP_TORSO, 0.0f, 0.0f, isPlastic ? vest_plastic_dl : vest_dynamite_dl);
        if (isPlastic) {
            gSPDisplayList(POLY_OPA_DISP++, glow_vest_plastic_dl);
        }
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, isLit ? 255 : 70, isLit ? 50 : 8, isLit ? 30 : 6, 255);
        gSPDisplayList(POLY_OPA_DISP++, isPlastic ? light_vest_plastic_dl : light_vest_dynamite_dl);
    }

    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    Matrix_Pop();
    CLOSE_DISPS(gfxCtx);
}

RECOMP_HOOK_RETURN("Player_Draw") void Props_AfterPlayerDraw(void) {
    s32 isDrawn = sDrawn != NULL;

    FinishPlayer();
    if (isDrawn && sIsTooClose && !sIsFriend) {
        sDrawPlay->state.gfxCtx->polyOpa.p = sDrawStart[0];
        sDrawPlay->state.gfxCtx->polyXlu.p = sDrawStart[1];
    }
}

static s32 IsSword(s32 item) {
    return (item >= ITEM_SWORD_KOKIRI) && (item <= ITEM_SWORD_GILDED);
}

void Props_SetFriend(Player* player) {
    sFriend = player;
}

void Props_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    sPlay = play;
    if (player == NULL) {
        return;
    }
    if ((Props_HasBat(player) != 0) != sHasStance) {
        SetStance(!sHasStance);
        if (player->modelGroup == PLAYER_MODELGROUP_ONE_HAND_SWORD) {
            Player_SetModelGroup(player, player->modelGroup);
        }
    }
    // Show the bat on the B button.
    if ((Props_HasBat(player) != 0) != sHadBat) {
        sHadBat = !sHadBat;
        if (IsSword(GET_CUR_FORM_BTN_ITEM(EQUIP_SLOT_B))) {
            Interface_LoadItemIconImpl(play, EQUIP_SLOT_B);
        }
    }
}

void Props_Reset(void) {
    sPlay = NULL;
    sDrawn = NULL;
    sHadBat = false;
    SetStance(false);
    bzero(sHasPlace, sizeof(sHasPlace));
}

// Swinging the bat

typedef struct {
    u8 from; // What Link would do with a sword
    u8 to;
    PlayerAnimationHeader* anim;
} BatSwing;

static BatSwing sBatSwings[] = {
    { PLAYER_MWA_FORWARD_SLASH_1H, PLAYER_MWA_FORWARD_SLASH_2H, &gPlayerAnim_link_fighter_Lnormal_kiru },
    { PLAYER_MWA_FORWARD_COMBO_1H, PLAYER_MWA_FORWARD_COMBO_2H, &gPlayerAnim_link_fighter_Lnormal_kiru_finsh },
    { PLAYER_MWA_RIGHT_SLASH_1H, PLAYER_MWA_RIGHT_SLASH_2H, &gPlayerAnim_link_fighter_LLside_kiru },
    { PLAYER_MWA_RIGHT_COMBO_1H, PLAYER_MWA_RIGHT_COMBO_2H, &gPlayerAnim_link_fighter_LLside_kiru_finsh },
    { PLAYER_MWA_LEFT_SLASH_1H, PLAYER_MWA_LEFT_SLASH_2H, &gPlayerAnim_link_fighter_LRside_kiru },
    { PLAYER_MWA_LEFT_COMBO_1H, PLAYER_MWA_LEFT_COMBO_2H, &gPlayerAnim_link_fighter_LRside_kiru_finsh },
    // Nobody stabs with a bat.
    { PLAYER_MWA_STAB_1H, PLAYER_MWA_FORWARD_SLASH_2H, &gPlayerAnim_link_fighter_Lnormal_kiru },
    { PLAYER_MWA_STAB_COMBO_1H, PLAYER_MWA_FORWARD_COMBO_2H, &gPlayerAnim_link_fighter_Lnormal_kiru_finsh },
    { PLAYER_MWA_SPIN_ATTACK_1H, PLAYER_MWA_SPIN_ATTACK_2H, &gPlayerAnim_link_fighter_Lrolling_kiru },
    { PLAYER_MWA_BIG_SPIN_1H, PLAYER_MWA_BIG_SPIN_2H, &gPlayerAnim_link_fighter_Wrolling_kiru },
};

static PlayState* sSwingPlay;
static Player* sSwinger;
static BatSwing* sLastSwing;

// The game counts how often the same swing is repeated, so it has to see the one it chose itself.
RECOMP_HOOK("func_80833864") void Props_BeforeSwing(PlayState* play, Player* player, s32 swing) {
    sSwinger = NULL;
    if ((player != GET_PLAYER(play)) || !Props_HasBat(player)) {
        sLastSwing = NULL;
        return;
    }
    sSwinger = player;
    sSwingPlay = play;
    if ((sLastSwing != NULL) && (player->meleeWeaponAnimation == sLastSwing->to)) {
        player->meleeWeaponAnimation = sLastSwing->from;
    }
}

RECOMP_HOOK_RETURN("func_80833864") void Props_AfterSwing(void) {
    Player* player = sSwinger;
    s32 i;

    sSwinger = NULL;
    if (player == NULL) {
        return;
    }
    sLastSwing = NULL;
    for (i = 0; i < ARRAY_COUNT(sBatSwings); i++) {
        if (player->meleeWeaponAnimation == sBatSwings[i].from) {
            sLastSwing = &sBatSwings[i];
            if ((i < 6) && (player->focusActor == NULL) && Corpse_IsInReach(sSwingPlay, player)) {
                sLastSwing = &sBatSwings[i % 2]; // Straight down on whoever lies there
            }
            player->meleeWeaponAnimation = sLastSwing->to;
            PlayerAnimation_PlayOnceSetSpeed(sSwingPlay, &player->skelAnime, sLastSwing->anim, 2.0f / 3.0f);
            player->unk_ADC = player->skelAnime.animLength + 4.0f;
            return;
        }
    }
}

// A heavier whoosh, which the game picks for a two-handed sword.
static Player* sWhooshPlayer;
static s8 sSavedItemAction;

RECOMP_HOOK("func_8082FA5C") void Props_BeforeWhoosh(PlayState* play, Player* player, s32 state) {
    sWhooshPlayer = NULL;
    if ((player == GET_PLAYER(play)) && Props_HasBat(player)) {
        sWhooshPlayer = player;
        sSavedItemAction = player->heldItemAction;
        player->heldItemAction = PLAYER_IA_SWORD_TWO_HANDED;
    }
}

RECOMP_HOOK_RETURN("func_8082FA5C") void Props_AfterWhoosh(void) {
    if (sWhooshPlayer != NULL) {
        sWhooshPlayer->heldItemAction = sSavedItemAction;
        sWhooshPlayer = NULL;
    }
}

// A deep knock on wood together with the dull thud of a body. The game keeps the pointers.
void Props_PlayThunk(Vec3f* projectedPos) {
    static f32 sKnockPitch;
    static f32 sThudPitch;
    static f32 sThudVolume = 1.0f; // The most that the game accepts

    sKnockPitch = 0.5f + (Rand_ZeroOne() * 0.08f);
    sThudPitch = 0.75f + (Rand_ZeroOne() * 0.1f);
    AudioSfx_PlaySfx(NA_SE_IT_REFLECTION_WOOD, projectedPos, 4, &sKnockPitch, &gSfxDefaultFreqAndVolScale,
                     &gSfxDefaultReverb);
    AudioSfx_PlaySfx(NA_SE_PL_BODY_HIT, projectedPos, 4, &sThudPitch, &sThudVolume, &gSfxDefaultReverb);
}

// The sound of a blade in flesh is chosen by what was hit. One of the choices is silence.
static ColliderElement* sHitElem;
static u8 sSavedMaterial;

RECOMP_HOOK("CollisionCheck_SwordHitAudio") void Props_BeforeHitSound(Collider* at, ColliderElement* acElem) {
    Player* player = (Player*)at->actor;

    sHitElem = NULL;
    if ((player == NULL) || (player->actor.category != ACTORCAT_PLAYER) || !Props_HasBat(player) ||
        ((at != &player->meleeWeaponQuads[0].base) && (at != &player->meleeWeaponQuads[1].base)) ||
        ((acElem->elemMaterial != ELEM_MATERIAL_UNK0) && (acElem->elemMaterial != ELEM_MATERIAL_UNK1))) {
        return;
    }
    sHitElem = acElem;
    sSavedMaterial = acElem->elemMaterial;
    acElem->elemMaterial = ELEM_MATERIAL_UNK2;
    Props_PlayThunk(&player->actor.projectedPos);
}

RECOMP_HOOK_RETURN("CollisionCheck_SwordHitAudio") void Props_AfterHitSound(void) {
    if (sHitElem != NULL) {
        sHitElem->elemMaterial = sSavedMaterial;
        sHitElem = NULL;
    }
}

// Icons and names

static PlayState* sIconPlay;
static u8 sIconButton;
static u8* sAllIcons;
static u8* sName;
static u32 sNameIndex;

RECOMP_HOOK("Interface_LoadItemIconImpl") void Props_BeforeLoadIcon(PlayState* play, u8 btn) {
    sIconPlay = play;
    sIconButton = btn;
}

RECOMP_HOOK_RETURN("Interface_LoadItemIconImpl") void Props_AfterLoadIcon(void) {
    s32 item = GET_CUR_FORM_BTN_ITEM(sIconButton);
    const u8* icon = NULL;

    if (item == ITEM_MASK_BLAST) {
        icon = HasPlasticVest() ? gVestPlasticIcon : gVestIcon;
    } else if (item == ITEM_MASK_KAFEIS_MASK) {
        icon = gSahurIcon;
    } else if (item == ITEM_MASK_BUNNY) {
        icon = gSneakersIcon;
    } else if (item == ITEM_OBABA_DRINK) {
        icon = gBloodIcon;
    } else if (sHadBat && (sIconButton == EQUIP_SLOT_B) && IsSword(item)) {
        icon = gBatIcon;
    }
    if (icon != NULL) {
        Lib_MemCpy(&sIconPlay->interfaceCtx.iconItemSegment[(u32)sIconButton * ICON_ITEM_TEX_SIZE], (void*)icon, PROP_ICON_SIZE);
    }
}

// The pause menu loads all icons at once.
RECOMP_HOOK("CmpDma_LoadAllFiles") void Props_BeforeLoadAllIcons(uintptr_t segmentVrom, void* dst, size_t size) {
    sAllIcons = dst;
}

RECOMP_HOOK_RETURN("CmpDma_LoadAllFiles") void Props_AfterLoadAllIcons(void) {
    if ((sPlay != NULL) && (sAllIcons != NULL) && (sAllIcons == (u8*)sPlay->pauseCtx.iconItemSegment)) {
        Lib_MemCpy(sAllIcons + (ITEM_MASK_BLAST * PROP_ICON_SIZE), (void*)(HasPlasticVest() ? gVestPlasticIcon : gVestIcon),
                   PROP_ICON_SIZE);
        Lib_MemCpy(sAllIcons + (ITEM_MASK_KAFEIS_MASK * PROP_ICON_SIZE), (void*)gSahurIcon, PROP_ICON_SIZE);
        Lib_MemCpy(sAllIcons + (ITEM_MASK_BUNNY * PROP_ICON_SIZE), (void*)gSneakersIcon, PROP_ICON_SIZE);
        Lib_MemCpy(sAllIcons + (ITEM_OBABA_DRINK * PROP_ICON_SIZE), (void*)gBloodIcon, PROP_ICON_SIZE);
    }
}

RECOMP_HOOK("Kaleido_LoadItemNameStatic") void Props_BeforeLoadName(void* segment, u32 texIndex) {
    sName = segment;
    sNameIndex = texIndex;
}

RECOMP_HOOK_RETURN("Kaleido_LoadItemNameStatic") void Props_AfterLoadName(void) {
    if (sNameIndex == ITEM_MASK_BLAST) {
        Lib_MemCpy(sName, (void*)gVestName, PROP_NAME_SIZE);
    } else if (sNameIndex == ITEM_MASK_KAFEIS_MASK) {
        Lib_MemCpy(sName, (void*)gSahurName, PROP_NAME_SIZE);
    } else if (sNameIndex == ITEM_MASK_BUNNY) {
        Lib_MemCpy(sName, (void*)gSneakersName, PROP_NAME_SIZE);
    } else if (sNameIndex == ITEM_OBABA_DRINK) {
        Lib_MemCpy(sName, (void*)gBloodName, PROP_NAME_SIZE);
    }
}
