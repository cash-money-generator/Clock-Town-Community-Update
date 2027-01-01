#include "gun_executions.h"
#include "base.h"
#include "link.h"
#include "guns.h"
#include "corpses.h"
#include "gun_models.h"
#include "gun_icons.h"
#include "gun_pose.h"
#include "gun_sound.h"
#include "gun_wheel.h"
#include "emotes.h"
#include "flames.h"
#include "recompconfig.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"

// Tapping L gives Link an AK-47, a grenade launcher, a pump-action shotgun, a .50 revolver and a flamethrower, and again puts
// them away, see gun_wheel.c. He aims over the shoulder while Z is held.
//
// The bullets are real: they fly, and hit whatever is in the way. They are big and bright like the ones in Nuclear Throne,
// which also inspired the way the screen shakes.

RECOMP_IMPORT("*", void recomp_get_gyro_deltas(f32* x, f32* y));
RECOMP_IMPORT("*", void recomp_get_inverted_axes(s32* x, s32* y));

extern Gfx* gPlayerLeftHandClosedDLs[];
extern Gfx* gPlayerSwordSheaths[];
extern Gfx* gPlayerRightHandClosedDLs[];
extern Gfx* gPlayerLeftHandOpenDLs[];
extern Gfx* gPlayerRightHandOpenDLs[];
extern u8 gCounterDigit0Tex[];
extern u8 gAmmoDigit0Tex[];

#define MAX_BULLETS 48
#define MAX_SPARKS 64
#define MAX_CASINGS 24
#define MAX_HITS 12
#define MAX_ENEMY_HITS 8
#define BULLET_SPEED 170.0f
#define BULLET_LIFE 15
#define SWAP_FRAMES 10
#define SONG_LENGTH 4
#define MAX_PITCH 0x36B0
#define PLAYER_JOINTS 22

// The grenades fly like those in Quake: forward and a bit up, a bounce takes away half of the speed towards the surface, they
// go off when they touch someone, and otherwise after two and a half seconds.
#define MAX_GRENADES 8
#define GRENADE_SPEED 36.0f
#define GRENADE_LIFT 10.0f
#define GRENADE_GRAVITY 2.0f
#define GRENADE_FUSE 50
// About as big as the ones in Quake: 11 units long, and the head of Link is 13
#define GRENADE_RADIUS 4.0f
#define GRENADE_SCALE 5.0f
#define GRENADE_FATNESS 1.25f
#define GRENADE_TRAIL 6.5f
// How close to someone they go off
#define GRENADE_REACH 9.0f

#define MOUSE_FIRE 1
#define MOUSE_AIM 2

typedef struct {
    s16 mag;
    s16 wait;
    s16 reload; // Frames, but that of a single shell for all but the AK
    s16 pellets;
    f32 damage;
    s16 spread;
    s16 hipSpread;
    s16 climb;
    f32 shake;
    f32 back; // How far the camera is thrown back
    f32 flash;
    u8 rumble;
    u8 sound;
    f32 volume;
} GunSpec;

// What a shot does to the gun and to him. All of them are springs, which are pushed by every shot and swing back.
enum {
    RECOIL_BACK, // Units
    RECOIL_RISE, // Radians, and so are the rest
    RECOIL_SIDE,
    RECOIL_TILT,
    RECOIL_LEAN,
    RECOIL_PUSH,
    RECOIL_MAX,
};

typedef struct {
    f32 kick[RECOIL_MAX];
    f32 speed; // Of the gun's springs
    f32 bodySpeed;
} GunRecoil;

static const GunRecoil sRecoils[GUN_MAX] = {
    // Hard jolts, each one nearly over before the next
    { { 2.6f, 0.19f, 0.07f, 0.12f, 0.09f, 0.11f }, 1.5f, 0.8f },
    // Not a sharp kick, because grenades are heavy but slow: one long shove
    { { 2.3f, 0.20f, 0.03f, 0.08f, 0.13f, 0.13f }, 0.62f, 0.42f },
    // The hardest one
    { { 3.0f, 0.36f, 0.05f, 0.12f, 0.17f, 0.19f }, 0.80f, 0.50f },
    // Or not: this one nearly hits him in the face.
    { { 3.4f, 0.74f, 0.10f, 0.22f, 0.24f, 0.24f }, 0.60f, 0.42f },
    // It only trembles, see SprayFire.
    { { 0.5f, 0.02f, 0.03f, 0.03f, 0.02f, 0.02f }, 0.9f, 0.6f },
};

static const GunSpec sSpecs[GUN_MAX] = {
    // A shot every 0.13 seconds, see Fire
    { 30, 3, 44, 1, 5.0f, 0x50, 0x180, 0xC0, 9.5f, 10.0f, 1.9f, 250, GUN_SOUND_AK, 1.95f },
    { 6, 12, 10, 1, 0.0f, 0x00, 0x00, 0x140, 6.0f, 10.0f, 0.8f, 220, GUN_SOUND_LAUNCHER, 1.95f },
    { 8, 15, 8, 9, 1.0f, 0x340, 0x400, 0x1C0, 12.0f, 14.0f, 2.1f, 255, GUN_SOUND_SHOTGUN, 1.95f },
    { 5, 11, 48, 1, 25.0f, 0x18, 0xE0, 0x4C0, 19.0f, 24.0f, 4.2f, 255, GUN_SOUND_REVOLVER, 1.95f },
    // The magazine is its fuel, and half a second is five of it.
    { 99, 0, 34, 0, 0.0f, 0x00, 0x00, 0x00, 1.0f, 0.0f, 0.0f, 70, GUN_SOUND_FLAME, 1.2f },
};

typedef struct {
    Vec3f pos;
    Vec3f prev;
    Vec3f dir;
    s16 life;
    u8 gun;
    u8 isNew;
    u8 passed; // How many people it went through
    u8 isTheirs; // Fired in the other game, so here it only looks like it hits someone. The player, plus 1
    Actor* last;
} Bullet;

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    s16 life;
} Spark;

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    s16 fuse; // 0 if there is none
    s16 yaw;
    s16 spin;
    s16 spinSpeed;
    u8 isRolling;
    u8 isTheirs;
} Grenade;

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    f32 floorY;
    s16 yaw;
    s16 spin;
    s16 spinSpeed;
    s16 life;
    u8 isShell; // Or 2 for one of the revolver
    f32 magScale; // Not 0 if it is an empty magazine
} Casing;

static Vec3f sMagMiddle = { 0.0f, -3.0f, 3.6f }; // On the gun

static s32 sIsOut;     // He has them
static s32 sIsActive;  // And can use them right now
static s32 sIsAiming;
static s32 sHasCamera;
static s32 sGun;
static s32 sNextGun;
static PlayState* sIconPlay;
static u8 sHiddenItems[QUICK_BUTTONS];
static s16 sAmmo[GUN_MAX] = { 30, 6, 8, 5, 99 };
static s16 sFlameTime; // Since it started
static s16 sFlameFade;
static s32 sIsSceneBurning; // The flamethrower is used in an execution.
static MtxF sBackMtx;
static s32 sHasBackMtx;
static Actor* sTraceIgnored;
static Actor* sTraceShooter; // Another player. It starts inside of them when they are a bit further along over there.
static s16 sAimYaw;
static s16 sAimPitch;
static f32 sRestYaw;
static f32 sRestPitch;
static f32 sAim;
static f32 sZoom;
static f32 sKick;
static f32 sPump;
static f32 sShake;
static f32 sBlast; // The same, but for explosions
static f32 sDrum;  // How far the launcher's drum still has to turn
static f32 sBack;
static f32 sRecoil[RECOIL_MAX];
static f32 sRecoilSpeed[RECOIL_MAX];
static s32 sShots;     // In a row
static s16 sSinceShot;
static s16 sClimb;     // How far the recoil has moved the aim, for the part that comes back by itself
static s16 sTurn;      // How far his hips still are from where he aims
static s16 sLastAimYaw;
// What he looks like, which follows everything above without ever jumping
typedef struct {
    f32 aim;
    f32 pitch;
    f32 reload;
    s32 wasEmpty;
    f32 reloadMix;
    f32 body;
    f32 arms;
    f32 lag; // The barrel comes a bit later when he turns
    f32 seatTurn; // In a vehicle: how far he turns away from where it goes
    f32 seatHips; // And how much of that is more than his back can do
    f32 swayX;
    f32 swayZ;
    f32 swayYaw;
    Vec3f root;
    s32 hasRoot;
    s32 form;
    u32 frame;
} GunLook;

static GunLook sLook;
static f32 sHeat;
static s16 sWait;
static s16 sHip;
static s16 sSwap;
static s16 sReload; // 0 if he isn't
static s16 sPumpTimer;
static s16 sTrigger; // A press is remembered for a few frames
static s16 sFlash;
static s16 sLightTimer;
static u8 sIsHeld;
static u8 sWasEmpty;
static u8 sMouse;
static u8 sPrevMouse;
static s16 sMouseAge;
static u8 sSong[SONG_LENGTH];
static s32 sSongPos;

static Bullet sBullets[MAX_BULLETS];
static Spark sSparks[MAX_SPARKS];
static Casing sCasings[MAX_CASINGS];
static Grenade sGrenades[MAX_GRENADES];
static CollisionPoly* sTracePoly;
static s32 sTraceBgId;
static f32 sTraceWidth; // For something thicker than a bullet
static s32 sNextGrenade;
static s32 sNextBullet;
static s32 sNextSpark;
static s32 sNextCasing;
static GunHit sHits[MAX_HITS];
static s32 sHitCount;
static ColliderCylinder sEnemyHits[MAX_ENEMY_HITS];
static s32 sEnemyHitCount;
static LightInfo sLightInfo;
static LightNode* sLight;

static GunPlace sPlace;
static MtxF sGunMtx;
static s32 sHasGunMtx;
static u32 sGunFrame;
static s32 sIsPosed;
static s32 sForm;
static Vec3s sSavedJoints[PLAYER_JOINTS];
static Vec3s sSavedHeadRot;
static Vec3s sSavedUpperRot;
static s16 sSavedUpperYaw;
static u8 sSavedHands[2];
static Gfx** sSavedHandDLs[2];
static Gfx** sSavedSheathDLs;
static u8 sSavedSheath;
static Gfx* sSavedScabbard[2];
static s32 sHiddenScabbard; // Which sword it's for, or 0
static s32 sIsPlaying;      // An execution decides where the gun is.
static GunScene sScene;
static s16 sHoldB; // How long he has held it with someone in front of him, or 0
#define HOLD_TIME 8

// Everything that decides what the other player looks like with a gun. It takes the place of our own while he is drawn.
typedef struct {
    s32 sIsActive;
    s32 sIsAiming;
    s32 sGun;
    s16 sAimYaw;
    s16 sAimPitch;
    s16 sLastAimYaw;
    s16 sTurn;
    s16 sReload;
    s16 sSwap;
    s16 sFlash;
    u8 sWasEmpty;
    f32 sAim;
    f32 sPump;
    f32 sDrum;
    GunPlace sPlace;
    MtxF sGunMtx;
    s32 sHasGunMtx;
    u32 sGunFrame;
    f32 sRecoil[RECOIL_MAX];
    GunLook sLook;
    s32 sIsPlaying;
    GunScene sScene;
} Hands;

static Hands sAllHands[LINK_PEERS];
#define sTheirHands sAllHands[gLinkPeer]

static ColliderCylinderInit sEnemyHitInit = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER, AC_NONE, OC1_NONE, OC2_TYPE_PLAYER, COLSHAPE_CYLINDER },
    {
        ELEM_MATERIAL_UNK2,
        { DMG_NORMAL_ARROW, 0x00, 0x02 },
        { 0x00000000, 0x00, 0x00 },
        ATELEM_ON | ATELEM_SFX_NONE,
        ACELEM_NONE,
        OCELEM_NONE,
    },
    { 7, 14, -7, { 0, 0, 0 } },
};

// Called by the small add-on that reads the mouse buttons, which the game itself can't.
RECOMP_EXPORT void AttackNpcs_SetMouseButtons(u32 buttons) {
    sMouse = buttons;
    sMouseAge = 0;
}

s32 Guns_AreOut(void) {
    return sIsActive;
}

s32 Guns_AreAimed(void) {
    return sIsAiming;
}

void Guns_Reset(void) {
    sIsActive = sIsAiming = sHasCamera = false;
    sHasGunMtx = sIsPosed = sIsPlaying = false;
    sHoldB = 0;
    for (gLinkPeer = 0; gLinkPeer < LINK_PEERS; gLinkPeer++) {
        sTheirHands.sIsPlaying = false;
    }
    gLinkPeer = 0;
    sReload = sSwap = sTrigger = sHip = sFlash = sPumpTimer = sLightTimer = 0;
    sAim = sZoom = sKick = sPump = sShake = sBlast = sDrum = sBack = sHeat = 0.0f;
    bzero(sRecoil, sizeof(sRecoil));
    bzero(sRecoilSpeed, sizeof(sRecoilSpeed));
    bzero(&sLook, sizeof(sLook));
    sShots = sClimb = sTurn = 0;
    sSinceShot = 100;
    sGun = sNextGun;
    sLight = NULL; // Goes away with the area
    sSongPos = 0;
    bzero(sBullets, sizeof(sBullets));
    bzero(sSparks, sizeof(sSparks));
    bzero(sCasings, sizeof(sCasings));
    bzero(sGrenades, sizeof(sGrenades));
    sFlameTime = sFlameFade = 0;
    Flames_Reset();
    GunWheel_Reset();
    Emotes_Reset();
    GunSound_OnPlayDestroy();
}

static void PlaySound(GunSoundId id, f32 volume) {
    // Right in the player's ears, wherever the camera is
    // The shots at exactly their own pitch, because anything else makes them less sharp
    GunSound_Play(&gSfxDefaultPos, id, (id <= GUN_SOUND_REVOLVER) ? 1.0f : 0.98f + (Rand_ZeroOne() * 0.04f),
                  MIN(volume / 1.95f, 1.0f));
}

// The song

static u8 sPutAwayTimer;

static void ToggleGuns(void) {
    sIsOut = !sIsOut;
    sPutAwayTimer = sIsOut ? 100 : 0;
    sReload = sSwap = sTrigger = 0;
    sAim = 0.0f;
    if (sIsOut) {
        sGun = sNextGun;
        GunSound_Preload();
        PlaySound(GUN_SOUND_BOLT, 1.6f);
    } else {
        PlaySound(GUN_SOUND_MAG_OUT, 1.2f);
    }
}

static void ListenForSong(PlayState* play) {
    static const u8 sSongOfVehicles[SONG_LENGTH] = { OCARINA_BTN_C_UP, OCARINA_BTN_C_LEFT, OCARINA_BTN_C_RIGHT, OCARINA_BTN_C_RIGHT };
    MessageContext* msgCtx = &play->msgCtx;
    s32 pos;
    s32 i;

    if ((msgCtx->msgMode != MSGMODE_OCARINA_PLAYING) || (msgCtx->ocarinaStaff == NULL)) {
        sSongPos = 0;
        return;
    }
    // The game counts the notes, and starts over after the eighth.
    pos = msgCtx->ocarinaStaff->pos;
    if (pos == sSongPos) {
        return;
    }
    sSongPos = pos;
    if (pos == 0) {
        return;
    }
    for (i = 0; i < SONG_LENGTH - 1; i++) {
        sSong[i] = sSong[i + 1];
    }
    sSong[SONG_LENGTH - 1] = msgCtx->ocarinaStaff->buttonIndex;
    for (i = 0; i < SONG_LENGTH; i++) {
        if (sSong[i] != sSongOfVehicles[i]) {
            return;
        }
    }
    if (!Vehicle_IsEnabled()) {
        return;
    }
    bzero(sSong, sizeof(sSong));
    // Not AudioOcarina_SetOcarinaDisableTimer: that one only counts while the ocarina is on, so it would cut off the next song.
    AudioOcarina_SetInstrument(OCARINA_INSTRUMENT_OFF);
    msgCtx->ocarinaMode = OCARINA_MODE_END;
    Message_CloseTextbox(play);
    Audio_PlaySfx(NA_SE_SY_CORRECT_CHIME);
    Vehicle_OnSong(play);
}

// Input

static s32 sCanSit; // While the guns ask

// Nothing keeps him from standing there and using his hands.
s32 Guns_IsFree(PlayState* play, Player* player) {
    u32 busy = PLAYER_STATE1_1 | PLAYER_STATE1_20 | PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_200 |
               PLAYER_STATE1_400 | PLAYER_STATE1_CARRYING_ACTOR | PLAYER_STATE1_2000 | PLAYER_STATE1_4000 |
               PLAYER_STATE1_100000 | PLAYER_STATE1_200000 | PLAYER_STATE1_800000 | PLAYER_STATE1_8000000 |
               PLAYER_STATE1_20000000 | PLAYER_STATE1_80000000;

    return (!Vehicle_IsDriving() || (sCanSit && Vehicle_IsShooter())) && !Execution_IsActive() && !Feral_IsActive() && !Vest_IsActive() &&
           (player->actor.init == NULL) && (play->csCtx.state == CS_STATE_IDLE) &&
           (CutsceneManager_GetCurrentCsId() == CS_ID_NONE) && !IsTextOpen(play) &&
           (play->transitionTrigger == TRANS_TRIGGER_OFF) && (play->transitionMode == TRANS_MODE_OFF) &&
           !Player_InCsMode(play) && (player->heldActor == NULL) && (player->rideActor == NULL) &&
           !(player->stateFlags1 & busy) && !(player->stateFlags3 & PLAYER_STATE3_1000) &&
           (gSaveContext.save.saveInfo.playerData.health > 0) && (gSaveContext.gameMode == GAMEMODE_NORMAL);
}

// Also next to or behind someone who drives
static s32 CanUseGuns(PlayState* play, Player* player) {
    s32 isFree;

    sCanSit = true;
    isFree = Guns_IsFree(play, player);
    sCanSit = false;
    return isFree && ((player->transformation == PLAYER_FORM_HUMAN) || (player->transformation == PLAYER_FORM_ZORA) ||
                      (player->transformation == PLAYER_FORM_FIERCE_DEITY));
}

void Guns_PutAway(void) {
    if (sIsOut) {
        ToggleGuns();
    }
}

// With the hookshot in his hands there is no room for a gun, so he puts it away after the song, in the same way as with A.
static void PutHookshotAway(Player* player, Input* input) {
    if (sPutAwayTimer == 0) {
        return;
    }
    sPutAwayTimer--;
    if ((player == NULL) || (player->heldActor == NULL) || (player->heldActor->id != ACTOR_ARMS_HOOK)) {
        return;
    }
    if ((player->putAwayCooldownTimer == 0) && (player->talkActor == NULL) && (player->speedXZ < 0.1f) &&
        (ABS_ALT(input->cur.stick_x) < 10) && (ABS_ALT(input->cur.stick_y) < 10) && ((sPutAwayTimer % 4) == 0)) {
        input->press.button |= BTN_A;
    }
}

static void StartReload(void) {
    if ((sReload == 0) && (sSwap == 0) && (sAmmo[sGun] < sSpecs[sGun].mag)) {
        sReload = 1;
        sWasEmpty = sAmmo[sGun] == 0;
    }
}

static void SelectGun(s32 gun) {
    if (gun == sNextGun) {
        return;
    }
    sNextGun = gun;
    sReload = 0;
    if (sSwap == 0) {
        sSwap = SWAP_FRAMES;
    } else if (sSwap < SWAP_FRAMES / 2) {
        sSwap = SWAP_FRAMES - sSwap; // Down again, from where it is now
    }
}

// For the add-on with keys of your own: what the buttons and the mouse do at the moment
RECOMP_EXPORT u32 AttackNpcs_GetMode(void) {
    return (Vehicle_IsDriving() ? 1 : 0) | (sIsActive ? 2 : 0) | (sIsAiming ? 4 : 0) | (GunWheel_HoldsCamera() ? 8 : 0) |
           (Vehicle_IsFlying() ? 16 : 0) | (Vehicle_IsShooter() ? 32 : 0);
}

RECOMP_EXPORT void AttackNpcs_SwitchGun(s32 step) {
    if (sIsActive) {
        SelectGun(GunWheel_GetNext(sNextGun, step));
    }
}

static u16 GetOcarinaButton(void) {
    static const u16 sButtons[] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sButtons); i++) {
        if (GET_CUR_FORM_BTN_ITEM(EQUIP_SLOT_C_LEFT + i) == ITEM_OCARINA_OF_TIME) {
            return sButtons[i];
        }
    }
    return 0;
}

// How far the gyroscope, the mouse and the right stick turn the aim, which is the same as for the bow. Down is positive.
void Guns_ReadAim(f32* yawOut, f32* pitchOut) {
    f32 gyroX;
    f32 gyroY;
    f32 mouseX;
    f32 mouseY;
    f32 stickX;
    f32 stickY;
    f32 yaw;
    f32 pitch;
    f32 speed = GET_SETTING(double, "aim_stick_speed") * 0.01;
    s32 invertX;
    s32 invertY;

    recomp_get_gyro_deltas(&gyroX, &gyroY);
    if (IsMenuOpen()) {
        gyroX = gyroY = 0.0f;
    }
    ReadMouse(&mouseX, &mouseY);
    ReadCameraStick(&stickX, &stickY);
    recomp_get_inverted_axes(&invertX, &invertY);
    yaw = (gyroY * 3.0f) + (mouseX * -20.0f);
    pitch = (gyroX * -3.0f) + (mouseY * 20.0f);

    stickX = CLAMP(stickX, -1.0f, 1.0f) * (invertX ? -1.0f : 1.0f);
    stickY = CLAMP(stickY, -1.0f, 1.0f) * (invertY ? -1.0f : 1.0f);
    yaw -= stickX * (0.3f + (0.7f * fabsf(stickX))) * 1150.0f * speed;
    pitch += stickY * (0.3f + (0.7f * fabsf(stickY))) * 750.0f * speed;
    *yawOut = yaw;
    *pitchOut = pitch;
}

static void Aim(void) {
    f32 yaw;
    f32 pitch;

    Guns_ReadAim(&yaw, &pitch);

    // Keep the fractions, so that slow movements aren't lost.
    yaw = CLAMP(yaw + sRestYaw, -30000.0f, 30000.0f);
    pitch = CLAMP(pitch + sRestPitch, -30000.0f, 30000.0f);
    sRestYaw = yaw - (s32)yaw;
    sRestPitch = pitch - (s32)pitch;
    if (pitch > 0.0f) {
        sClimb = MAX(sClimb - (s32)pitch, 0); // Already corrected by the player
    }
    sAimYaw += (s32)yaw;
    sAimPitch = CLAMP(sAimPitch + (s32)pitch, -MAX_PITCH, MAX_PITCH);
}

// Aiming counts as Z-targeting, and A is a jump attack then if the sword is still in his hand. With a gun it has to be a roll,
// so the sword isn't there for as long as the game decides what A does.
static Player* sSwordOwner;
static s8 sHiddenSword;

RECOMP_HOOK("Player_ActionHandler_10") void Guns_BeforeRoll(Player* player, PlayState* play) {
    sSwordOwner = NULL;
    if (sIsActive && (player == GET_PLAYER(play)) && (Player_GetMeleeWeaponHeld(player) != PLAYER_MELEEWEAPON_NONE)) {
        sSwordOwner = player;
        sHiddenSword = player->heldItemAction;
        player->heldItemAction = PLAYER_IA_NONE;
    }
}

RECOMP_HOOK_RETURN("Player_ActionHandler_10") void Guns_AfterRoll(void) {
    if ((sSwordOwner != NULL) && (sSwordOwner->heldItemAction == PLAYER_IA_NONE)) {
        sSwordOwner->heldItemAction = sHiddenSword;
    }
    sSwordOwner = NULL;
}

void Guns_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Input* input = CONTROLLER1(&play->state);
    u16 taken = BTN_B | BTN_R | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN;
    u16 press;
    u8 click;
    f32 stickX;
    f32 stickY;
    s32 wasAiming = sIsAiming;
    s32 pick = 0;
    s32 isSeated = Vehicle_IsShooter();
    s32 i;

    GunSound_Update();
    if (++sMouseAge > 3) {
        sMouse = 0;
        sMouseAge = 4;
    }
    click = sMouse & ~sPrevMouse;
    sPrevMouse = sMouse;
    if (gSaveContext.gameMode != GAMEMODE_NORMAL) {
        sIsOut = false;
    }
    if (gSaveContext.gameMode == GAMEMODE_NORMAL) {
        ListenForSong(play);
    }
    sIsActive = (player != NULL) && CanUseGuns(play, player);
    switch (GunWheel_Update(play, sIsActive, sIsOut ? sNextGun : WHEEL_SWORD, &pick)) {
        case WHEEL_TOGGLE:
            ToggleGuns();
            break;
        case WHEEL_PICK:
            if (pick == WHEEL_SWORD) {
                if (sIsOut) {
                    ToggleGuns();
                }
            } else if (sIsOut) {
                SelectGun(pick);
            } else {
                sNextGun = pick;
                ToggleGuns();
            }
            break;
        default:
            break;
    }
    sIsActive = sIsActive && sIsOut;
    if (!sIsActive) {
        if (sIsOut && !IsTextOpen(play)) {
            PutHookshotAway(player, input);
        }
        sIsAiming = false;
        sIsHeld = false;
        sTrigger = sHip = sReload = sHoldB = 0;
        return;
    }

    press = input->press.button;
    sIsAiming = CHECK_BTN_ALL(input->cur.button, BTN_Z) || (sMouse & MOUSE_AIM);
    sIsHeld = CHECK_BTN_ALL(input->cur.button, BTN_R) || (sMouse & MOUSE_FIRE);
    if (CHECK_BTN_ALL(press, BTN_R) || (click & MOUSE_FIRE)) {
        sTrigger = 5;
    }
    // With someone right in front of him, B has to be let go again for a reload. Held down, it's an execution.
    if (CHECK_BTN_ALL(press, BTN_B)) {
        if (!CHECK_BTN_ALL(input->cur.button, BTN_L) && (sReload == 0) && (sSwap == 0) &&
            GunExec_CanStart(play, player, sGun, sAmmo[sGun])) {
            sHoldB = 1;
        } else {
            StartReload();
        }
    } else if (sHoldB > 0) {
        if (!CHECK_BTN_ALL(input->cur.button, BTN_B)) {
            sHoldB = 0;
            StartReload();
        } else if (++sHoldB > HOLD_TIME) {
            sHoldB = 0;
            if (GunExec_TryStart(play, player, sGun, sAmmo[sGun])) {
                sIsActive = sIsAiming = sIsHeld = false;
                sTrigger = sHip = 0;
                input->press.button &= ~taken;
                input->cur.button &= ~taken;
                return;
            }
            StartReload();
        }
    }
    // Without the analog camera setting, the right stick also presses the C buttons.
    ReadCameraStick(&stickX, &stickY);
    if (!sIsAiming || ((fabsf(stickX) < 0.3f) && (fabsf(stickY) < 0.3f))) {
        static const u16 sQuickButtons[QUICK_BUTTONS] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };

        for (i = 0; i < QUICK_BUTTONS; i++) {
            // Sitting next to a driver, C-Left still gets him out.
            if (CHECK_BTN_ALL(press, sQuickButtons[i]) && !Vehicle_IsCallHeld(input) && !(isSeated && (i == 0))) {
                SelectGun(GunWheel_GetQuick(i));
                break;
            }
        }
    }

    // The sword, the shield and the items stay where they are.
    if (Vehicle_IsCallHeld(input)) {
        taken &= ~BTN_CDOWN;
    }
    if (isSeated) {
        taken &= ~BTN_CLEFT;
    }
    if (sIsAiming) {
        taken |= BTN_CUP;
        input->cur.button |= BTN_Z; // The mouse counts too
        if (!wasAiming) {
            input->press.button |= BTN_Z;
        }
    }
    input->press.button &= ~taken;
    input->cur.button &= ~taken;
    // D-Pad Down is the ocarina, just like in the D-Pad mod that comes with the game. It also works without that mod, as long
    // as the ocarina is on a C button.
    if (!sIsAiming && CHECK_BTN_ALL(press, BTN_DDOWN)) {
        u16 ocarina = GetOcarinaButton();

        input->press.button |= ocarina;
        input->cur.button |= ocarina;
    }

    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    if (sIsAiming) {
        if (!wasAiming) {
            sAimYaw = isSeated ? Math_Vec3f_Yaw(&play->view.eye, &play->view.at) : Camera_GetCamDirYaw(GET_ACTIVE_CAM(play));
            sAimPitch = 0;
            sClimb = 0;
            sLastAimYaw = sAimYaw;
            sTurn = isSeated ? 0 : (s16)(sTurn + (s16)(player->actor.shape.rot.y - sAimYaw));
        }
        if (!GunWheel_HoldsCamera()) {
            Aim();
        }
        if (!isSeated) {
            player->parallelYaw = sAimYaw;
            player->actor.shape.rot.y = sAimYaw;
        }
    } else if (isSeated && ((sTrigger > 0) || sIsHeld || (sHip > 0))) {
        // Where he looks, because he can't turn around himself
        sAimYaw = Math_Vec3f_Yaw(&play->view.eye, &play->view.at);
        sAimPitch = 0;
    }
}

// Bullets

static f32 DotOf(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static Vec3f Along(const Vec3f* from, const Vec3f* dir, f32 dist) {
    Vec3f pos;

    pos.x = from->x + (dir->x * dist);
    pos.y = from->y + (dir->y * dist);
    pos.z = from->z + (dir->z * dist);
    return pos;
}

static void GetDir(s16 yaw, s16 pitch, Vec3f* dir) {
    dir->x = Math_SinS(yaw) * Math_CosS(pitch);
    dir->y = -Math_SinS(pitch);
    dir->z = Math_CosS(yaw) * Math_CosS(pitch);
}

// These return how far along the line it is, or a negative number.
static f32 HitSphere(const Vec3f* from, const Vec3f* dir, f32 x, f32 y, f32 z, f32 radius) {
    Vec3f to;
    f32 along;
    f32 inside;

    to.x = x - from->x;
    to.y = y - from->y;
    to.z = z - from->z;
    along = DotOf(&to, dir);
    inside = SQ(radius) - (DotOf(&to, &to) - SQ(along));
    if ((inside < 0.0f) || ((along + radius) < 0.0f)) {
        return -1.0f;
    }
    along -= sqrtf(inside);
    return MAX(along, 0.0f);
}

static f32 HitCylinder(const Vec3f* from, const Vec3f* dir, Cylinder16* dim) {
    f32 bottom = dim->pos.y + dim->yShift;
    f32 top = bottom + dim->height;
    f32 radius = dim->radius + 1.0f;
    f32 x = from->x - dim->pos.x;
    f32 z = from->z - dim->pos.z;
    f32 a = SQ(dir->x) + SQ(dir->z);
    f32 b = (x * dir->x) + (z * dir->z);
    f32 c = SQ(x) + SQ(z) - SQ(radius);
    f32 enter = 0.0f;
    f32 leave = 1.0e6f;
    f32 t1;
    f32 t2;

    if (a > 0.0001f) {
        f32 inside = SQ(b) - (a * c);

        if (inside < 0.0f) {
            return -1.0f;
        }
        inside = sqrtf(inside);
        enter = MAX(enter, (-b - inside) / a);
        leave = (-b + inside) / a;
    } else if (c > 0.0f) {
        return -1.0f;
    }
    if (fabsf(dir->y) > 0.0001f) {
        t1 = (bottom - from->y) / dir->y;
        t2 = (top - from->y) / dir->y;
        enter = MAX(enter, MIN(t1, t2));
        leave = MIN(leave, MAX(t1, t2));
    } else if ((from->y < bottom) || (from->y > top)) {
        return -1.0f;
    }
    return (enter <= leave) ? enter : -1.0f;
}

static f32 HitTriangle(const Vec3f* from, const Vec3f* dir, Vec3f* a, Vec3f* b, Vec3f* c) {
    Vec3f ab;
    Vec3f ac;
    Vec3f to;
    Vec3f p;
    Vec3f q;
    f32 det;
    f32 u;
    f32 v;

    Math_Vec3f_Diff(b, a, &ab);
    Math_Vec3f_Diff(c, a, &ac);
    to.x = from->x - a->x;
    to.y = from->y - a->y;
    to.z = from->z - a->z;
    p.x = (dir->y * ac.z) - (dir->z * ac.y);
    p.y = (dir->z * ac.x) - (dir->x * ac.z);
    p.z = (dir->x * ac.y) - (dir->y * ac.x);
    det = DotOf(&ab, &p);
    if (fabsf(det) < 0.0001f) {
        return -1.0f;
    }
    u = DotOf(&to, &p) / det;
    q.x = (to.y * ab.z) - (to.z * ab.y);
    q.y = (to.z * ab.x) - (to.x * ab.z);
    q.z = (to.x * ab.y) - (to.y * ab.x);
    v = DotOf(dir, &q) / det;
    if ((u < 0.0f) || (v < 0.0f) || ((u + v) > 1.0f)) {
        return -1.0f;
    }
    return DotOf(&ac, &q) / det;
}

static s32 CanHitElement(ColliderElement* elem, s32 isAnyone) {
    return (elem->acElemFlags & ACELEM_ON) && (isAnyone || (elem->acDmgInfo.dmgFlags & DMG_NORMAL_ARROW));
}

static f32 Nearest(f32 a, f32 b) {
    return ((a < 0.0f) || ((b >= 0.0f) && (b < a))) ? b : a;
}

static f32 HitCollider(const Vec3f* from, const Vec3f* dir, Collider* col, s32 isAnyone) {
    f32 best = -1.0f;
    s32 i;

    switch (col->shape) {
        case COLSHAPE_CYLINDER:
            if (CanHitElement(&((ColliderCylinder*)col)->elem, isAnyone)) {
                best = HitCylinder(from, dir, &((ColliderCylinder*)col)->dim);
            }
            break;
        case COLSHAPE_SPHERE:
            if (CanHitElement(&((ColliderSphere*)col)->elem, isAnyone)) {
                Sphere16* sphere = &((ColliderSphere*)col)->dim.worldSphere;

                best = HitSphere(from, dir, sphere->center.x, sphere->center.y, sphere->center.z, sphere->radius);
            }
            break;
        case COLSHAPE_JNTSPH:
            for (i = 0; i < ((ColliderJntSph*)col)->count; i++) {
                ColliderJntSphElement* elem = &((ColliderJntSph*)col)->elements[i];
                Sphere16* sphere = &elem->dim.worldSphere;

                if (CanHitElement(&elem->base, isAnyone)) {
                    best = Nearest(best, HitSphere(from, dir, sphere->center.x, sphere->center.y, sphere->center.z,
                                                   sphere->radius));
                }
            }
            break;
        case COLSHAPE_TRIS:
            for (i = 0; i < ((ColliderTris*)col)->count; i++) {
                ColliderTrisElement* elem = &((ColliderTris*)col)->elements[i];

                if (CanHitElement(&elem->base, isAnyone)) {
                    best = Nearest(best, HitTriangle(from, dir, &elem->dim.vtx[0], &elem->dim.vtx[1], &elem->dim.vtx[2]));
                }
            }
            break;
        case COLSHAPE_QUAD:
            if (CanHitElement(&((ColliderQuad*)col)->elem, isAnyone)) {
                Vec3f* quad = ((ColliderQuad*)col)->dim.quad;

                best = Nearest(HitTriangle(from, dir, &quad[2], &quad[3], &quad[1]),
                               HitTriangle(from, dir, &quad[2], &quad[1], &quad[0]));
            }
            break;
        default:
            break;
    }
    return best;
}

// Where someone's head is, and how big. The cylinder is the space that they take up.
static f32 GetHead(PlayState* play, Actor* actor, Cylinder16* dim, Vec3f* pos) {
    NpcData* data = GetNpcData(actor);
    f32 height = dim->height;
    f32 focus = actor->focus.pos.y - (dim->pos.y + dim->yShift);
    f32 radius = CLAMP(height * 0.17f, 7.0f, 14.0f);

    pos->x = dim->pos.x;
    pos->y = dim->pos.y + dim->yShift + (height * 0.87f);
    pos->z = dim->pos.z;
    if ((data->headFrame != 0) && ((play->gameplayFrames - data->headFrame) <= 3)) {
        // As it was drawn, once the mod knows the skeleton
        *pos = data->headPos;
    } else if ((data->state == NPC_STATE_NORMAL) && (focus > (height * 0.6f)) && (focus < (height * 1.35f)) &&
               (Math_Vec3f_DistXZ(&actor->focus.pos, pos) < (dim->radius + 15.0f))) {
        *pos = actor->focus.pos;
        radius += 2.0f;
    }
    return radius;
}

// Follows a bullet, and returns how far it gets. hit->col stays NULL if there's nobody in the way.
static f32 Trace(PlayState* play, Player* player, Vec3f* from, Vec3f* dir, f32 length, GunHit* hit, s32* isWall) {
    s32 isDrawn;
    Player* driver = Vehicle_GetShootersDriver(); // He shoots past the one who sits in front of him.
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    Vec3f to = Along(from, dir, length);
    Vec3f wall;
    CollisionPoly* poly;
    s32 bgId;
    s32 i;

    hit->col = NULL;
    hit->actor = NULL;
    hit->isHead = false;
    // A grenade can't leave through a door, and a bullet can.
    *isWall = Surface_LineTest(play, from, &to, &wall, &poly, &bgId, sTraceWidth <= 0.0f, &isDrawn);
    sTracePoly = poly;
    sTraceBgId = bgId;
    if (*isWall) {
        length = Math_Vec3f_DistXYZ(from, &wall);
    }
    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        Actor* actor;
        s32 isNpc;
        s32 isFriend;
        s32 isHead = false;
        f32 dist;

        if ((col == NULL) || !(col->acFlags & AC_ON) || !(col->acFlags & AC_TYPE_PLAYER)) {
            continue;
        }
        actor = col->actor;
        if ((actor == NULL) || (actor == &player->actor) || (actor == sTraceIgnored) ||
            (actor == sTraceShooter) || (actor->update == NULL) ||
            ((driver != NULL) && (actor == &driver->actor))) {
            continue;
        }
        isFriend = Link_IsFriend(actor);
        isNpc = !isFriend && IsAttackable(actor, player);
        dist = HitCollider(from, dir, col, isNpc || isFriend);
        if (isFriend) {
            Vec3f* head = &((Player*)actor)->bodyPartsPos[PLAYER_BODYPART_HEAD];
            f32 headDist = HitSphere(from, dir, head->x, head->y, head->z, 9.0f);

            if ((headDist >= 0.0f) && (Math_Vec3f_DistXYZ(head, &actor->world.pos) < 150.0f)) {
                dist = headDist;
                isHead = true;
            }
        }
        if ((dist < 0.0f) && (sTraceWidth > 0.0f) && (col->shape == COLSHAPE_CYLINDER)) {
            Cylinder16* dim = &((ColliderCylinder*)col)->dim;
            f32 middle = CLAMP(from->y, dim->pos.y + dim->yShift, dim->pos.y + dim->yShift + dim->height);

            dist = HitSphere(from, dir, dim->pos.x, middle, dim->pos.z, dim->radius + sTraceWidth);
        }
        if (isNpc && (col->shape == COLSHAPE_CYLINDER)) {
            Vec3f head;
            f32 radius = GetHead(play, actor, &((ColliderCylinder*)col)->dim, &head);
            f32 headDist = HitSphere(from, dir, head.x, head.y, head.z, radius);

            // The body only counts as in the way when it's hit well before the head.
            if ((headDist >= 0.0f) && ((dist < 0.0f) || (headDist < (dist + ((ColliderCylinder*)col)->dim.radius + radius)))) {
                dist = headDist;
                isHead = true;
            }
        }
        if ((dist >= 0.0f) && ((dist < length) || ((dist <= length) && isHead && (hit->actor == actor)))) {
            length = dist;
            hit->col = col;
            hit->actor = actor;
            hit->isHead = isHead;
            *isWall = false;
        }
    }
    hit->pos = Along(from, dir, length);
    hit->dir = *dir;
    return length;
}

f32 Guns_Trace(PlayState* play, Player* player, Vec3f* from, Vec3f* dir, f32 length, f32 width, GunHit* hit, s32* isWall,
               CollisionPoly** poly) {
    sTraceWidth = width;
    length = Trace(play, player, from, dir, length, hit, isWall);
    sTraceWidth = 0.0f;
    *poly = (sTraceBgId == BGCHECK_SCENE) ? sTracePoly : NULL;
    return length;
}

// The door, block or web that the last trace ended at, or NULL
Actor* Guns_GetTracedActor(PlayState* play) {
    DynaPolyActor* dyna = (sTraceBgId == BGCHECK_SCENE) ? NULL : DynaPoly_GetActor(&play->colCtx, sTraceBgId);

    return (dyna != NULL) ? &dyna->actor : NULL;
}

static void AddSparks(Vec3f* pos, const Vec3f* dir, s32 count, f32 speed) {
    s32 i;

    for (i = 0; i < count; i++) {
        Spark* spark = &sSparks[sNextSpark];

        sNextSpark = (sNextSpark + 1) % MAX_SPARKS;
        spark->pos = *pos;
        spark->velocity.x = (dir->x * speed * 0.6f) + Rand_CenteredFloat(speed * 1.6f);
        spark->velocity.y = (dir->y * speed * 0.6f) + Rand_CenteredFloat(speed * 1.6f) + (speed * 0.4f);
        spark->velocity.z = (dir->z * speed * 0.6f) + Rand_CenteredFloat(speed * 1.6f);
        spark->life = 3 + (s16)(Rand_ZeroOne() * 5.0f);
    }
}

static void AddHit(GunHit* hit, s32 gun) {
    s32 i;

    // The pellets of a shotgun add up.
    for (i = 0; i < sHitCount; i++) {
        if ((sHits[i].actor == hit->actor) && ((hit->col != NULL) || (sHits[i].piece == hit->piece))) {
            sHits[i].count++;
            sHits[i].damage += sSpecs[gun].damage;
            if (hit->isHead && !sHits[i].isHead) {
                sHits[i].isHead = true;
                sHits[i].pos = hit->pos;
            }
            return;
        }
    }
    if (sHitCount < MAX_HITS) {
        hit->count = 1;
        hit->damage = sSpecs[gun].damage;
        hit->isShotgun = gun == GUN_SHOTGUN;
        hit->isHeavy = gun == GUN_REVOLVER;
        sHits[sHitCount++] = *hit;
    }
}

static void HitEverythingElse(PlayState* play, Player* player, GunHit* hit) {
    ColliderCylinder* collider;

    // Enemies, pots, switches and so on react to it like to an arrow. The game checks this at the start of the next frame.
    if (sEnemyHitCount >= MAX_ENEMY_HITS) {
        return;
    }
    collider = &sEnemyHits[sEnemyHitCount++];
    Collider_InitAndSetCylinder(play, collider, &player->actor, &sEnemyHitInit);
    collider->elem.atDmgInfo.damage = CLAMP((s32)(hit->damage + 0.5f), 1, 8);
    switch (hit->actor->id) {
        case ACTOR_OBJ_KIBAKO:
        case ACTOR_OBJ_KIBAKO2:
        case ACTOR_OBJ_TARU:
            // Crates and barrels only break from something stronger than an arrow.
            if (Destruction_IsEnabled()) {
                collider->elem.atDmgInfo.dmgFlags |= DMG_EXPLOSIVES;
            }
            break;
        default:
            break;
    }
    collider->dim.pos.x = hit->pos.x + (hit->dir.x * 4.0f);
    collider->dim.pos.y = hit->pos.y + (hit->dir.y * 4.0f);
    collider->dim.pos.z = hit->pos.z + (hit->dir.z * 4.0f);
    CollisionCheck_SetAT(play, &play->colChkCtx, &collider->base);
}

// Whatever a flame touched. Only now and then for the things that take damage every time.
void Guns_Burn(PlayState* play, Player* player, GunHit* hit, s32 isLoud) {
    if (Pvp_Burn(hit->actor) || Sprout_Burn(hit->actor)) {
        return;
    }
    if (IsAttackable(hit->actor, player)) {
        BurnNpc(play, player, hit->actor, hit->col);
        return;
    }
    if (!isLoud) {
        return;
    }
    hit->damage = 2.0f;
    hit->count = 1;
    hit->isShotgun = hit->isHeavy = false;
    if (!Army_Shoot(play, player, hit)) {
        s32 index = sEnemyHitCount;

        HitEverythingElse(play, player, hit);
        if (index < sEnemyHitCount) {
            sEnemyHits[index].elem.atDmgInfo.dmgFlags = DMG_FIRE_ARROW;
        }
    }
}

// Fire on something solid that can burn or melt. The game itself knows what happens then.
void Guns_BurnSolid(PlayState* play, Player* player, GunHit* hit) {
    s32 index = sEnemyHitCount;

    hit->damage = 2.0f;
    HitEverythingElse(play, player, hit);
    if (index < sEnemyHitCount) {
        ColliderCylinder* collider = &sEnemyHits[index];

        collider->elem.atDmgInfo.dmgFlags = DMG_FIRE_ARROW;
        collider->dim.radius = 20;
        collider->dim.height = 40;
        collider->dim.yShift = -20;
    }
}

static void UpdateBullets(PlayState* play, Player* player) {
    s32 i;

    sHitCount = 0;
    sEnemyHitCount = 0;
    for (i = 0; i < MAX_BULLETS; i++) {
        Bullet* bullet = &sBullets[i];
        GunHit hit;
        Vec3f back;
        f32 dist;
        s32 isCorpse;
        s32 isWall;

        if (bullet->life == 0) {
            continue;
        }
        bullet->life--;
        bullet->prev = bullet->pos;
        sTraceIgnored = bullet->last;
        if (bullet->isTheirs && (Link_GetFriend(bullet->isTheirs - 1) != NULL)) {
            sTraceShooter = &Link_GetFriend(bullet->isTheirs - 1)->actor;
        }
        dist = Trace(play, player, &bullet->pos, &bullet->dir, BULLET_SPEED, &hit, &isWall);
        sTraceIgnored = sTraceShooter = NULL;
        isCorpse = Corpse_Trace(play, &bullet->pos, &bullet->dir, &dist, &hit);
        if (isCorpse) {
            hit.pos = Along(&bullet->pos, &bullet->dir, dist);
            hit.col = NULL;
            hit.isHead = false;
        }
        if ((hit.col == NULL) && !isCorpse && Destruction_Trace(play, &bullet->pos, &bullet->dir, &dist, isWall)) {
            hit.pos = Along(&bullet->pos, &bullet->dir, dist);
            isWall = true;
            sTracePoly = NULL; // No hole in something that is about to break
        }
        bullet->pos = hit.pos;
        // Eight pellets at once are eight small splashes.
        Water_Shoot(play, &bullet->prev, &bullet->pos, (bullet->gun == GUN_SHOTGUN) ? 0.8f : 1.0f);
        if ((hit.col != NULL) || isCorpse) {
            if (!bullet->isTheirs) {
                AddHit(&hit, bullet->gun);
            }
            if ((bullet->gun == GUN_REVOLVER) && !isCorpse && (bullet->passed < 3) && IsAttackable(hit.actor, player)) {
                bullet->passed++; // Right through, and on to whoever stands behind
                bullet->last = hit.actor;
            } else {
                bullet->life = 0;
            }
        } else if (isWall) {
            Vec3f zero = { 0.0f, 0.0f, 0.0f };
            Vec3f up = { 0.0f, 0.6f, 0.0f };

            bullet->life = 0;
            back.x = -bullet->dir.x;
            back.y = -bullet->dir.y;
            back.z = -bullet->dir.z;
            Destruction_BulletHit(play, &hit.pos, &bullet->dir, sTracePoly, sTraceBgId, bullet->gun == GUN_SHOTGUN,
                                  bullet->gun == GUN_REVOLVER, bullet->isTheirs);
            hit.pos = Along(&hit.pos, &back, 2.0f);
            AddSparks(&hit.pos, &back, (bullet->gun == GUN_REVOLVER) ? 16 : (bullet->gun == GUN_SHOTGUN) ? 3 : 6,
                      (bullet->gun == GUN_REVOLVER) ? 13.0f : 7.0f);
            func_800B1210(play, &hit.pos, &up, &zero, (bullet->gun == GUN_REVOLVER) ? 190 : 70, (bullet->gun == GUN_REVOLVER) ? 26 : 12);
        }
    }
    for (i = 0; i < sHitCount; i++) {
        GunHit* hit = &sHits[i];
        Vec3f back;

        if (hit->actor->update == NULL) {
            continue;
        }
        back.x = -hit->dir.x;
        back.y = -hit->dir.y;
        back.z = -hit->dir.z;
        if (hit->col == NULL) {
            if (IsSafeToAttack(play, player)) {
                Corpse_Shoot(play, hit);
            }
        } else if (Pvp_Shoot(play, hit) || Sprout_Shoot(play, hit)) {
            // Nothing else to do
        } else if (Army_Shoot(play, player, hit)) {
            AddSparks(&hit->pos, &back, 5, 8.0f);
        } else if (IsAttackable(hit->actor, player)) {
            if (IsSafeToAttack(play, player)) {
                ShootNpc(play, player, hit);
            }
        } else {
            AddSparks(&hit->pos, &back, 4, 6.0f);
            HitEverythingElse(play, player, hit);
            Destruction_ShootActor(play, hit->actor, &player->actor.world.pos);
        }
    }
}

// Grenades

// What it looks and sounds like. The other game shows this too.
static void ShowBlast(PlayState* play, Player* player, Vec3f* pos) {
    static Vec3f sZero;
    static Vec3f sUp = { 0.0f, 1.0f, 0.0f };
    Vec3f center = *pos;
    f32 dist = Math_Vec3f_DistXYZ(pos, &player->actor.world.pos);
    f32 near = CLAMP(1.2f - (dist / 1600.0f), 0.3f, 1.0f);
    s32 i;

    center.y += 6.0f;
    for (i = 0; i < 3; i++) {
        Vec3f at = center;

        at.x += Rand_CenteredFloat(70.0f);
        at.y += Rand_ZeroOne() * 45.0f;
        at.z += Rand_CenteredFloat(70.0f);
        EffectSsBomb2_SpawnLayered(play, &at, &sZero, &sZero, 120, 24);
    }
    AddSparks(&center, &sUp, 28, 20.0f);
    Vehicle_Blast(play, &center, 130.0f, true);

    GunSound_PlayExplosion(near);
    sBlast = MAX(sBlast, 46.0f * near);
    if (!sIsAiming) {
        Actor_RequestQuake(play, (s16)(18.0f * near), 26);
    }
    Rumble_Request(0.0f, (u8)(255.0f * near), 24, 60);
}

static void Explode(PlayState* play, Player* player, Vec3f* pos) {
    EnBom* bomb;

    // The game's own powder keg does the damage.
    bomb = (EnBom*)Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOM, pos->x, pos->y + 6.0f, pos->z,
                               BOMB_EXPLOSIVE_TYPE_POWDER_KEG, 0, 0, BOMB_TYPE_BODY);
    if (bomb != NULL) {
        bomb->timer = 0;
    }
    ShowBlast(play, player, pos);
    if (Link_CanSend()) {
        u32 words[3];

        words[0] = Link_Word(pos->x);
        words[1] = Link_Word(pos->y);
        words[2] = Link_Word(pos->z);
        Link_Send(LINK_BLAST, words, 3);
    }
    Reactions_HearShot(play, player, pos);
}


static void SendRay(LinkEvent event, const Vec3f* from, const Vec3f* dir) {
    u32 words[6];

    words[0] = Link_Word(from->x);
    words[1] = Link_Word(from->y);
    words[2] = Link_Word(from->z);
    words[3] = Link_Word(dir->x);
    words[4] = Link_Word(dir->y);
    words[5] = Link_Word(dir->z);
    Link_Send(event, words, 6);
}

static void ThrowGrenade(const Vec3f* from, const Vec3f* dir) {
    Grenade* grenade = &sGrenades[sNextGrenade];

    grenade->isTheirs = Link_IsReplaying();
    if (Link_CanSend()) {
        SendRay(LINK_GRENADE, from, dir);
    }

    sNextGrenade = (sNextGrenade + 1) % MAX_GRENADES;
    grenade->pos = *from;
    grenade->velocity.x = dir->x * GRENADE_SPEED;
    grenade->velocity.y = (dir->y * GRENADE_SPEED) + GRENADE_LIFT;
    grenade->velocity.z = dir->z * GRENADE_SPEED;
    grenade->fuse = GRENADE_FUSE;
    grenade->yaw = Math_Atan2S(dir->x, dir->z);
    grenade->spin = 0;
    grenade->spinSpeed = 0x1200 + (s16)(Rand_ZeroOne() * 0x1000);
    grenade->isRolling = false;
}

// Returns true when it touches someone.
static s32 MoveGrenade(PlayState* play, Player* player, Grenade* grenade) {
    f32 left = 1.0f; // Of this frame
    s32 i;

    for (i = 0; (i < 4) && (left > 0.01f); i++) {
        Vec3f dir = grenade->velocity;
        f32 length = Normalize(&dir) * left;
        f32 dist;
        f32 into;
        f32 bounce;
        f32 slide;
        Vec3f normal;
        GunHit hit;
        s32 isWall;

        if (length < 0.1f) {
            break;
        }
        sTraceWidth = GRENADE_REACH;
        dist = Trace(play, player, &grenade->pos, &dir, length + GRENADE_RADIUS, &hit, &isWall);
        sTraceWidth = 0.0f;
        if (hit.col != NULL) {
            grenade->pos = hit.pos;
            return true;
        }
        if (!isWall) {
            grenade->pos = Along(&grenade->pos, &dir, length);
            break;
        }
        normal.x = COLPOLY_GET_NORMAL(sTracePoly->normal.x);
        normal.y = COLPOLY_GET_NORMAL(sTracePoly->normal.y);
        normal.z = COLPOLY_GET_NORMAL(sTracePoly->normal.z);
        if (DotOf(&normal, &dir) > 0.0f) {
            normal.x = -normal.x;
            normal.y = -normal.y;
            normal.z = -normal.z;
        }
        grenade->pos = Along(&hit.pos, &normal, GRENADE_RADIUS);
        left *= 1.0f - CLAMP(dist / (length + GRENADE_RADIUS), 0.0f, 1.0f);

        into = -DotOf(&normal, &grenade->velocity);
        bounce = (normal.y > 0.7f) ? 1.6f : 1.5f;
        slide = (normal.y > 0.7f) ? 0.90f : 0.88f;
        grenade->velocity.x = (grenade->velocity.x + (normal.x * into * 1.5f)) * slide;
        grenade->velocity.y = (grenade->velocity.y + (normal.y * into * bounce)) * ((normal.y > 0.7f) ? 1.0f : 0.88f);
        grenade->velocity.z = (grenade->velocity.z + (normal.z * into * 1.5f)) * slide;
        if (into > 2.5f) {
            // Every bounce can be heard: softer and a bit higher when it's a small one, and softer far away
            f32 hard = CLAMP(into / 22.0f, 0.0f, 1.0f);
            f32 near = CLAMP(1.15f - (Math_Vec3f_DistXYZ(&grenade->pos, &player->actor.world.pos) / 2000.0f), 0.45f, 1.0f);

            GunSound_Play(&gSfxDefaultPos, GUN_SOUND_BOUNCE, 1.12f - (hard * 0.14f) + Rand_CenteredFloat(0.08f),
                          (0.56f + (hard * 0.44f)) * near);
        }
        if (into > 5.0f) {
            grenade->spinSpeed = -grenade->spinSpeed + (s16)Rand_CenteredFloat(0x1000);
        } else if ((normal.y > 0.7f) && (into < 3.0f)) {
            grenade->isRolling = true;
            grenade->velocity.y = 0.0f;
            break;
        }
    }
    return false;
}

static void UpdateGrenades(PlayState* play, Player* player) {
    static Vec3f sSlow = { 0.0f, 0.3f, 0.0f };
    s32 i;

    for (i = 0; i < MAX_GRENADES; i++) {
        Grenade* grenade = &sGrenades[i];
        Vec3f before;
        s32 hasHit;

        if (grenade->fuse == 0) {
            continue;
        }
        grenade->fuse--;
        if (grenade->isRolling) {
            CollisionPoly* poly = NULL;
            Vec3f above = grenade->pos; // They are so small that a slope could end up above them
            f32 floorY;

            above.y += 8.0f;
            floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);

            if ((poly != NULL) && (fabsf(grenade->pos.y - GRENADE_RADIUS - floorY) < 8.0f)) {
                // Slowly comes to a stop, unless it's on a slope
                f32 slope = COLPOLY_GET_NORMAL(poly->normal.y) * GRENADE_GRAVITY;

                grenade->pos.y = floorY + GRENADE_RADIUS;
                grenade->velocity.x = (grenade->velocity.x * 0.92f) + (COLPOLY_GET_NORMAL(poly->normal.x) * slope);
                grenade->velocity.y = 0.0f;
                grenade->velocity.z = (grenade->velocity.z * 0.92f) + (COLPOLY_GET_NORMAL(poly->normal.z) * slope);
                grenade->spinSpeed = sqrtf(SQ(grenade->velocity.x) + SQ(grenade->velocity.z)) * 1150.0f;
                if (SQ(grenade->velocity.x) + SQ(grenade->velocity.z) > 1.0f) {
                    grenade->yaw = Math_Atan2S(grenade->velocity.x, grenade->velocity.z);
                }
            } else {
                grenade->isRolling = false; // Over an edge
            }
        }
        if (!grenade->isRolling) {
            grenade->velocity.y -= GRENADE_GRAVITY;
        }
        grenade->spin += grenade->spinSpeed;
        before = grenade->pos;
        hasHit = (grenade->fuse == 0) || MoveGrenade(play, player, grenade);
        Water_Shoot(play, &before, &grenade->pos, 1.5f);
        if (hasHit) {
            grenade->fuse = 0;
            if (!grenade->isTheirs) { // Theirs goes off when the other game says so.
                Explode(play, player, &grenade->pos);
            }
        } else {
            AddSparks(&grenade->pos, &sSlow, 2, 3.5f);
        }
    }
}

// Shooting

static void GetShoulder(Player* player, Vec3f* pos) {
    if (Vehicle_IsShooter()) {
        Vehicle_GetShoulder(player, pos);
        return;
    }
    *pos = player->actor.world.pos;
    pos->y += (player->transformation == PLAYER_FORM_HUMAN) ? 38.0f : 54.0f;
}

// Over which shoulder the camera looks, 1 is the right one, and how much higher than usual
static f32 sSide = 1.0f;
static f32 sSideGoal = 1.0f;
static f32 sLift;

static f32 GetRoom(PlayState* play, Vec3f* from, Vec3f* dir, f32 dist) {
    Vec3f to = Along(from, dir, dist);
    Vec3f hit;
    CollisionPoly* poly;
    s32 bgId;

    if (BgCheck_CameraLineTest1(&play->colCtx, from, &to, &hit, &poly, true, true, true, true, &bgId)) {
        return Math_Vec3f_DistXYZ(from, &hit);
    }
    return dist;
}

// With a wall next to him the camera would end up right behind his head, so it takes the other side then. And with a wall
// behind him it looks over his head.
static void UpdateShoulder(PlayState* play, Player* player, s32 isInstant) {
    f32 size = (player->transformation == PLAYER_FORM_HUMAN) ? 1.0f : 1.3f;
    f32 room[2];
    f32 lift;
    Vec3f from;
    Vec3f dir;
    Vec3f side;
    s32 i;

    GetShoulder(player, &from);
    from.y += 8.0f * size;
    side.y = 0.0f;
    for (i = 0; i < 2; i++) {
        side.x = Math_CosS(sAimYaw) * (i ? -1.0f : 1.0f);
        side.z = Math_SinS(sAimYaw) * (i ? 1.0f : -1.0f);
        room[i] = GetRoom(play, &from, &side, 30.0f * size);
    }
    if (isInstant) {
        sSideGoal = 1.0f;
    }
    if (sSideGoal > 0.0f) {
        if ((room[1] < (22.0f * size)) && (room[0] > (room[1] + 6.0f))) {
            sSideGoal = -1.0f;
        }
    } else if ((room[1] >= (30.0f * size)) || (room[1] > (room[0] + 6.0f))) {
        sSideGoal = 1.0f;
    }
    Math_StepToF(&sSide, sSideGoal, isInstant ? 2.0f : 0.25f);

    GetDir(sAimYaw, sAimPitch, &dir);
    dir.x = -dir.x;
    dir.y = -dir.y;
    dir.z = -dir.z;
    lift = 1.0f - (GetRoom(play, &from, &dir, 44.0f * size) / (44.0f * size));
    lift = MAX(lift, 1.0f - fabsf(sSide)) * 17.0f * size;
    side.x = side.z = 0.0f;
    side.y = 1.0f;
    lift = MIN(lift, MAX(GetRoom(play, &from, &side, 30.0f * size) - (10.0f * size), 0.0f)); // Low ceilings
    Math_StepToF(&sLift, lift, isInstant ? 100.0f : 5.0f);
}

static void GetCameraPlace(PlayState* play, Player* player, Vec3f* at, Vec3f* eye, Vec3f* dir) {
    f32 size = (player->transformation == PLAYER_FORM_HUMAN) ? 1.0f : 1.3f;
    f32 out = 20.0f * size * fabsf(sSide);
    f32 back = 62.0f;
    Vec3f side;
    Vec3f hit;
    CollisionPoly* poly;
    s32 bgId;

    GetDir(sAimYaw, sAimPitch, dir);
    side.x = (sSide < 0.0f) ? Math_CosS(sAimYaw) : -Math_CosS(sAimYaw);
    side.y = 0.0f;
    side.z = (sSide < 0.0f) ? -Math_SinS(sAimYaw) : Math_SinS(sAimYaw);
    GetShoulder(player, at);
    at->y += (8.0f * size) + sLift;
    if (Vehicle_IsShooter()) {
        at->y += Vehicle_GetCameraLift(); // Over the back of the car
        back = 86.0f;
    }
    *eye = Along(at, &side, 30.0f * size);
    if (BgCheck_CameraLineTest1(&play->colCtx, at, eye, &hit, &poly, true, true, true, true, &bgId)) {
        *at = Along(at, &side, CLAMP(Math_Vec3f_DistXYZ(at, &hit) - 10.0f, 0.0f, out));
    } else {
        *at = Along(at, &side, out);
    }
    *eye = Along(at, dir, -back * size);
}

static void EjectCasing(PlayState* play, s32 isShell) {
    Casing* casing = &sCasings[sNextCasing];
    CollisionPoly* poly;
    Vec3f port;
    f32 speed = 3.0f + (Rand_ZeroOne() * 2.0f);

    if (!sHasGunMtx) {
        return;
    }
    sNextCasing = (sNextCasing + 1) % MAX_CASINGS;
    port.x = -1.2f * sPlace.scale;
    port.y = 1.7f * sPlace.scale;
    port.z = 1.6f * sPlace.scale;
    Matrix_Push();
    Matrix_Put(&sGunMtx);
    Matrix_MultVec3f(&port, &casing->pos);
    Matrix_Pop();
    // To the right, up, and a bit backwards
    casing->velocity.x = (-sGunMtx.xx * speed) + Rand_CenteredFloat(1.0f) - (sGunMtx.xz * 0.8f);
    casing->velocity.y = (-sGunMtx.yx * speed) + 3.5f + (Rand_ZeroOne() * 2.0f);
    casing->velocity.z = (-sGunMtx.zx * speed) + Rand_CenteredFloat(1.0f) - (sGunMtx.zz * 0.8f);
    casing->floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &casing->pos) + 0.4f;
    casing->yaw = Rand_ZeroOne() * 65535.0f;
    casing->spin = 0;
    casing->spinSpeed = 0x1800 + (s16)(Rand_ZeroOne() * 0x1000);
    casing->life = 60;
    casing->isShell = isShell;
    casing->magScale = 0.0f;
}

// All five at once, out of the back of the cylinder
static void DumpCases(PlayState* play) {
    s32 i;

    for (i = 0; i < 5; i++) {
        Casing* casing = &sCasings[sNextCasing];

        EjectCasing(play, 2);
        casing->velocity.x = (casing->velocity.x * 0.15f) - (sGunMtx.xz * 2.6f) + (sGunMtx.xx * 1.5f) + Rand_CenteredFloat(1.6f);
        casing->velocity.y = Rand_CenteredFloat(1.4f);
        casing->velocity.z = (casing->velocity.z * 0.15f) - (sGunMtx.zz * 2.6f) + (sGunMtx.zx * 1.5f) + Rand_CenteredFloat(1.6f);
        casing->life = 90;
    }
}

// The empty magazine leaves his hand to the left, turning over and over.
static void ThrowMagazine(PlayState* play, Player* player) {
    Casing* casing = &sCasings[sNextCasing];
    CollisionPoly* poly;
    Vec3f well;
    s16 yaw = player->actor.shape.rot.y;

    if (!sHasGunMtx) {
        return;
    }
    sNextCasing = (sNextCasing + 1) % MAX_CASINGS;
    Math_Vec3f_Sum(&sMagMiddle, &sPlace.magPos, &well);
    Math_Vec3f_Scale(&well, sPlace.scale);
    Matrix_Push();
    Matrix_Put(&sGunMtx);
    Matrix_MultVec3f(&well, &casing->pos);
    Matrix_Pop();
    casing->velocity.x = (Math_CosS(yaw) * 6.0f) + (Math_SinS(yaw) * 1.5f) + player->actor.velocity.x;
    casing->velocity.y = 4.5f;
    casing->velocity.z = (Math_SinS(yaw) * -6.0f) + (Math_CosS(yaw) * 1.5f) + player->actor.velocity.z;
    casing->floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &casing->pos) + (0.6f * sPlace.scale);
    casing->yaw = Math_Atan2S_XY(sGunMtx.zz, sGunMtx.xz);
    casing->spin = 0; // Starts the way he held it
    casing->spinSpeed = -0x1A00;
    casing->life = 100;
    casing->isShell = false;
    casing->magScale = sPlace.scale;
}

static void Push(s32 which, f32 amount, f32 speed) {
    // Half of it right away, and the other half as a swing
    sRecoil[which] += amount * 0.5f;
    sRecoilSpeed[which] += amount * speed * 0.9f;
}

static void KickBack(void) {
    const GunRecoil* recoil = &sRecoils[sGun];
    f32 power = sIsAiming ? 1.0f : 1.55f; // Without the shaking camera there has to be more to see.
    f32 side = Rand_CenteredFloat(2.0f);
    s32 i;

    if (sGun == GUN_AK) {
        // No two shots the same
        power *= 0.85f + (Rand_ZeroOne() * 0.35f);
        side = ((sShots & 2) ? 0.6f : -0.6f) + Rand_CenteredFloat(1.2f);
    }
    for (i = 0; i < RECOIL_MAX; i++) {
        f32 amount = recoil->kick[i] * power;

        if ((i == RECOIL_SIDE) || (i == RECOIL_TILT)) {
            amount *= side;
        }
        Push(i, amount, (i >= RECOIL_LEAN) ? recoil->bodySpeed : recoil->speed);
    }
    sShots++;
    sSinceShot = 0;
}

static void UpdateRecoil(void) {
    static const f32 sMost[RECOIL_MAX] = { 4.2f, 0.55f, 0.16f, 0.24f, 0.30f, 0.30f };
    f32 more = (sGun == GUN_REVOLVER) ? 1.9f : 1.0f;
    const GunRecoil* recoil = &sRecoils[sGun];
    s32 i;
    s32 k;

    for (i = 0; i < RECOIL_MAX; i++) {
        f32 speed = (i >= RECOIL_LEAN) ? recoil->bodySpeed : recoil->speed;

        for (k = 0; k < 4; k++) {
            sRecoilSpeed[i] -= ((SQ(speed) * sRecoil[i]) + (1.25f * speed * sRecoilSpeed[i])) * 0.25f;
            sRecoil[i] += sRecoilSpeed[i] * 0.25f;
        }
        sRecoil[i] = CLAMP(sRecoil[i], -sMost[i] * 0.5f, sMost[i] * more);
    }
    if (sSinceShot < 100) {
        sSinceShot++;
    }
    if (sSinceShot > 4) {
        sShots = 0;
        if (sIsAiming && (sClimb > 0)) {
            s16 step = MIN(MAX(sClimb / 5, 12), sClimb);

            sClimb -= step;
            sAimPitch = MIN(sAimPitch + step, MAX_PITCH);
        }
    }
}

static void AddBullets(Vec3f* start, s16 yaw, s16 pitch, f32 spread, s32 gun, u32 seed) {
    u32 saved = Rand_Next();
    s32 i;

    Rand_Seed(seed); // They go the same way in both games.
    for (i = 0; i < sSpecs[gun].pellets; i++) {
        Bullet* bullet = &sBullets[sNextBullet];
        s16 angle = Rand_ZeroOne() * 65535.0f;
        f32 off = sqrtf(Rand_ZeroOne()) * spread * ((i == 0) && (gun == GUN_SHOTGUN) ? 0.0f : 1.0f);

        sNextBullet = (sNextBullet + 1) % MAX_BULLETS;
        GetDir(yaw + (s16)(Math_SinS(angle) * off), pitch + (s16)(Math_CosS(angle) * off), &bullet->dir);
        bullet->pos = bullet->prev = *start;
        bullet->life = BULLET_LIFE;
        bullet->gun = gun;
        bullet->isNew = true;
        bullet->passed = 0;
        bullet->isTheirs = Link_IsReplaying() ? (gLinkPeer + 1) : 0;
        bullet->last = NULL;
    }
    Rand_Seed(saved);
}

static u8 sHasFired; // Nobody has heard it yet

// The guns in the doors of a helicopter
typedef struct {
    Vec3f pos;
    Vec3f dir;
    u8 time;
} DoorFlash;

static DoorFlash sDoorFlashes[LINK_PEERS + 1]; // The last one is our own.
static s16 sDoorKick;

static void ShowDoorFlash(s32 index, Vec3f* pos, s16 yaw, s16 pitch) {
    sDoorFlashes[index].pos = *pos;
    GetDir(yaw, pitch, &sDoorFlashes[index].dir);
    sDoorFlashes[index].time = 2;
}

// Hits what is below the crosshair, although the barrel is somewhat lower than his eyes.
void Guns_FireDoorGun(PlayState* play, Player* player, Vec3f* eye, Vec3f* dir, Vec3f* muzzle) {
    GunHit hit;
    Vec3f from = Along(eye, dir, 24.0f);
    Vec3f to;
    s32 isWall;
    s16 yaw;
    s16 pitch;
    u32 seed = Rand_Next();
    f32 dist = Trace(play, player, &from, dir, 3000.0f, &hit, &isWall);

    Corpse_Trace(play, &from, dir, &dist, &hit);
    to = Along(&from, dir, MAX(dist, 20.0f));
    to.x -= muzzle->x;
    to.y -= muzzle->y;
    to.z -= muzzle->z;
    yaw = Math_Atan2S(to.x, to.z);
    pitch = -Math_Atan2S(to.y, sqrtf(SQ(to.x) + SQ(to.z)));
    AddBullets(muzzle, yaw, pitch, 0x70, GUN_AK, seed);
    if (Link_CanSend()) {
        u32 words[7];

        words[0] = GUN_AK;
        words[1] = Link_Word(muzzle->x);
        words[2] = Link_Word(muzzle->y);
        words[3] = Link_Word(muzzle->z);
        words[4] = LINK_PACK(yaw, pitch);
        words[5] = Link_Word(112.0f);
        words[6] = seed;
        Link_Send(LINK_SHOT, words, 7);
    }
    ShowDoorFlash(LINK_PEERS, muzzle, yaw, pitch);
    sDoorKick = 3;
    sHasFired = true;
    PlaySound(GUN_SOUND_AK, 1.75f);
    Rumble_Request(0.0f, 170, 4, 40);
    if (sLight == NULL) {
        sLight = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
    }
    Lights_PointNoGlowSetInfo(&sLightInfo, muzzle->x, muzzle->y, muzzle->z, 255, 200, 110, 330);
    sLightTimer = 2;
}


// Where a shot starts, and which way it goes
static Vec3f sDrawnPos; // Where he was when he was drawn for the last time

static void GetShot(PlayState* play, Player* player, Vec3f* muzzlePos, Vec3f* startPos, s16* yawOut, s16* pitchOut) {
    Vec3f target;
    Vec3f from;
    Vec3f muzzle;
    Vec3f start;
    Vec3f shoulder;
    Vec3f dir;
    Vec3f at;
    Vec3f eye;
    GunHit hit;
    s32 isWall;
    s16 yaw = Vehicle_IsShooter() ? sAimYaw : player->actor.shape.rot.y;
    s16 pitch = 0;
    f32 dist;

    GetShoulder(player, &muzzle);
    if (sHasGunMtx && ((play->gameplayFrames - sGunFrame) <= 2)) {
        // From where the last frame showed the gun, plus how far he has moved since then
        Vec3f barrel;

        barrel.x = 0.0f;
        barrel.y = 1.5f * sPlace.scale;
        barrel.z = 2.0f * sPlace.scale;
        if (sGun == GUN_FLAMER) {
            barrel.y = GunPose_GetMuzzle(sGun, true) * sPlace.scale;
            barrel.z = GunPose_GetMuzzle(sGun, false) * sPlace.scale;
        }
        Matrix_Push();
        Matrix_Put(&sGunMtx);
        Matrix_MultVec3f(&barrel, &muzzle);
        Matrix_Pop();
        if (Vehicle_IsShooter()) {
            // Much faster than he can run
            Math_Vec3f_Diff(&player->actor.world.pos, &sDrawnPos, &dir);
            Math_Vec3f_Sum(&muzzle, &dir, &muzzle);
        }
    }
    start = muzzle;
    // Close to a wall, the end of the barrel can be on the other side of it.
    GetShoulder(player, &shoulder);
    dir.x = muzzle.x - shoulder.x;
    dir.y = muzzle.y - shoulder.y;
    dir.z = muzzle.z - shoulder.z;
    dist = Normalize(&dir);
    sTraceWidth = (sGun == GUN_LAUNCHER) ? 0.1f : 0.0f; // Grenades stop at doors
    if ((dist > 1.0f) && (Trace(play, player, &shoulder, &dir, dist, &hit, &isWall) < dist)) {
        start = Along(&shoulder, &dir, MAX(Math_Vec3f_DistXYZ(&shoulder, &hit.pos) - 4.0f, 0.0f));
    }
    sTraceWidth = 0.0f;
    if (sIsAiming) {
        // Whatever is below the crosshair
        GetCameraPlace(play, player, &at, &eye, &dir);
        from = Along(&eye, &dir, Math_Vec3f_DistXYZ(&eye, &at) + 10.0f);
        dist = Trace(play, player, &from, &dir, 3000.0f, &hit, &isWall);
        Corpse_Trace(play, &from, &dir, &dist, &hit);
        target = Along(&from, &dir, dist);
        if ((dist < 60.0f) && (sGun != GUN_LAUNCHER)) {
            start = Along(&from, &dir, MIN(dist, 4.0f) - 4.0f); // From the barrel it would come in from the side.
        }
        dir.x = target.x - start.x;
        dir.y = target.y - start.y;
        dir.z = target.z - start.z;
        if ((SQ(dir.x) + SQ(dir.y) + SQ(dir.z)) < 1.0f) {
            GetDir(sAimYaw, sAimPitch, &dir);
        }
        yaw = Math_Atan2S(dir.x, dir.z);
        pitch = -Math_Atan2S(dir.y, sqrtf(SQ(dir.x) + SQ(dir.z)));
    }
    *muzzlePos = muzzle;
    *startPos = start;
    *yawOut = yaw;
    *pitchOut = pitch;
}

// The flamethrower doesn't shoot once, but for as long as the trigger is held.
static void SprayFire(PlayState* play, Player* player) {
    Vec3f muzzle;
    Vec3f start;
    Vec3f dir;
    Vec3f velocity;
    s16 yaw;
    s16 pitch;
    s32 i;

    GetShot(play, player, &muzzle, &start, &yaw, &pitch);
    GetDir(yaw, pitch - 0x180, &dir); // A bit up, because it falls
    velocity = player->actor.velocity;
    if (Vehicle_IsShooter()) {
        Vehicle_GetVelocity(&velocity);
    }
    Flames_Shoot(&start, &dir, &velocity);
    if (Link_CanSend()) {
        SendRay(LINK_FIRE, &start, &dir);
    }
    if (sFlameTime == 0) {
        PlaySound(GUN_SOUND_WHOOMP, 1.9f);
        Push(RECOIL_BACK, 1.4f, 0.9f);
    }
    if ((sFlameTime % 18) == 2) {
        PlaySound(GUN_SOUND_FLAME, 1.75f);
    }
    sFlameTime++;
    sFlameFade = 8;
    if ((sFlameTime % 2) == 0) {
        sAmmo[sGun]--;
    }
    for (i = 0; i < RECOIL_MAX; i++) {
        Push(i, Rand_CenteredFloat(2.0f) * sRecoils[GUN_FLAMER].kick[i], 0.9f);
    }
    sRecoil[RECOIL_BACK] = MAX(sRecoil[RECOIL_BACK], 0.7f);
    sShake = MAX(sShake, 1.3f);
    sHasFired = true;
    sTrigger = 0;
    if ((sFlameTime % 4) == 0) {
        Rumble_Request(0.0f, sSpecs[GUN_FLAMER].rumble, 4, 40);
    }
}

static void Fire(PlayState* play, Player* player) {
    const GunSpec* spec = &sSpecs[sGun];
    Vec3f muzzle;
    Vec3f start; // Of the bullet
    Vec3f dir;
    s16 yaw;
    s16 pitch;
    f32 spread;
    s32 i;

    sWasEmpty = false; // Also when a reload was broken off
    GetShot(play, player, &muzzle, &start, &yaw, &pitch);
    spread = sIsAiming ? spec->spread : spec->hipSpread;
    spread *= 0.4f + sHeat;
    if (sGun == GUN_SHOTGUN) {
        spread = sIsAiming ? spec->spread : spec->hipSpread;
    }
    if (sGun == GUN_LAUNCHER) {
        GetDir(yaw, pitch, &dir);
        if (Vehicle_IsShooter()) {
            // It keeps the speed of the vehicle.
            Vec3f velocity;

            Vehicle_GetVelocity(&velocity);
            dir = Along(&dir, &velocity, 1.0f / GRENADE_SPEED);
        }
        ThrowGrenade(&start, &dir);
        sDrum += 1.0f;
    }
    if (sGun != GUN_LAUNCHER) {
        u32 seed = Rand_Next();

        AddBullets(&start, yaw, pitch, spread, sGun, seed);
        if (Link_CanSend()) {
            u32 words[7];

            words[0] = sGun;
            words[1] = Link_Word(start.x);
            words[2] = Link_Word(start.y);
            words[3] = Link_Word(start.z);
            words[4] = LINK_PACK(yaw, pitch);
            words[5] = Link_Word(spread);
            words[6] = seed;
            Link_Send(LINK_SHOT, words, 7);
        }
    }
    if (sGun == GUN_REVOLVER) {
        // The next chamber, and a cloud of smoke
        Vec3f away;
        Vec3f accel = { 0.0f, 0.15f, 0.0f };
        static Color_RGBA8 sSmokePrim = { 190, 190, 190, 130 };
        static Color_RGBA8 sSmokeEnv = { 120, 120, 120, 130 };

        sDrum += 1.0f;
        GetDir(yaw, pitch, &dir);
        for (i = 0; i < 4; i++) {
            Vec3f at = Along(&muzzle, &dir, (12.0f + (i * 7.0f)) * sPlace.scale * 0.7f);

            away.x = (dir.x * (4.0f - i)) + Rand_CenteredFloat(1.5f);
            away.y = (dir.y * 3.0f) + 0.6f;
            away.z = (dir.z * (4.0f - i)) + Rand_CenteredFloat(1.5f);
            func_800B0EB0(play, &at, &away, &accel, &sSmokePrim, &sSmokeEnv, 60 + (i * 14), 16, 14);
        }
    }

    sHasFired = true;
    sAmmo[sGun]--;
    sWait = spec->wait;
    if ((sGun == GUN_AK) && ((sShots % 5) & 1)) {
        sWait--; // 3, 2, 3, 2 and 3 updates: 2.6 on average, which is 0.13 seconds
    }
    sTrigger = 0;
    sKick = 1.0f;
    sPump = 1.0f;
    sFlash = 2;
    KickBack();
    sHeat = MIN(sHeat + ((sGun == GUN_AK) ? 0.32f : 0.22f), 1.6f);
    sShake = MIN(sShake + spec->shake, spec->shake * 2.2f);
    sBack = spec->back;
    if (sIsAiming) {
        // Up at first, and after a while more to the sides
        s16 climb = (sGun == GUN_AK) ? (s16)(spec->climb * MAX(1.0f - (sShots / 12.0f), 0.35f)) : spec->climb;

        if ((sAimPitch - climb) > -MAX_PITCH) {
            sAimPitch -= climb;
            sClimb += (climb * 3) / 4;
        }
        sAimYaw += (s16)((Math_SinF(sShots * 0.9f) * spec->climb * 0.6f) + Rand_CenteredFloat(spec->climb * 0.8f));
        Rumble_Request(0.0f, spec->rumble, 5, 40);
    } else {
        Actor_RequestQuakeAndRumble(&player->actor, play, (s16)(spec->shake * 1.2f), 4);
    }

    PlaySound(spec->sound, spec->volume);
    if (sGun == GUN_SHOTGUN) {
        sPump = 0.0f;
        sPumpTimer = spec->wait;
    } else if (sGun == GUN_AK) {
        EjectCasing(play, false);
    }

    // Lights up everything around him for a moment
    if (sLight == NULL) {
        sLight = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
    }
    Lights_PointNoGlowSetInfo(&sLightInfo, muzzle.x, muzzle.y + 8.0f, muzzle.z, 255, 200, 110, 220 * spec->flash);
    sLightTimer = 2;
}

static void UpdateReload(PlayState* play, Player* player) {
    const GunSpec* spec = &sSpecs[sGun];

    if (sReload == 0) {
        return;
    }
    if (sGun == GUN_REVOLVER) {
        if (sReload == (s16)(spec->reload * REVOLVER_OPEN)) {
            PlaySound(GUN_SOUND_MAG_OUT, 1.7f);
            Push(RECOIL_TILT, 0.08f, 0.9f);
        } else if (sReload == (s16)(spec->reload * REVOLVER_DUMP)) {
            DumpCases(play);
            PlaySound(GUN_SOUND_SHELL, 1.4f);
            Push(RECOIL_BACK, 1.2f, 1.0f);
        } else if (sReload == (s16)(spec->reload * REVOLVER_LOAD)) {
            PlaySound(GUN_SOUND_LOAD, 1.8f);
            Push(RECOIL_RISE, 0.09f, 1.0f);
        } else if (sReload == (s16)(spec->reload * REVOLVER_SHUT)) {
            PlaySound(GUN_SOUND_MAG_IN, 1.9f);
            Push(RECOIL_TILT, -0.14f, 1.0f);
            Push(RECOIL_SIDE, -0.06f, 1.0f);
            sDrum += 2.0f;
        }
    } else if (sGun == GUN_FLAMER) {
        if ((sReload == 10) || (sReload == 18)) {
            PlaySound(GUN_SOUND_DRY, 1.6f);
        } else if (sReload == 25) {
            PlaySound(GUN_SOUND_WHOOMP, 0.7f);
        }
    }
    if ((sGun == GUN_REVOLVER) || (sGun == GUN_FLAMER)) {
        if (++sReload > spec->reload) {
            sReload = 0;
            sAmmo[sGun] = spec->mag;
            sWasEmpty = false;
        }
        return;
    }
    if (sGun != GUN_AK) {
        if (sTrigger > 0) {
            if (sAmmo[sGun] > 0) {
                sReload = 0; // Enough for now
                return;
            }
        }
        if (sReload == (spec->reload / 2)) {
            sAmmo[sGun]++;
            PlaySound((sGun == GUN_SHOTGUN) ? GUN_SOUND_SHELL : GUN_SOUND_LOAD, 1.7f);
            Push(RECOIL_RISE, 0.05f, 0.8f);
            Push(RECOIL_TILT, -0.05f, 0.8f);
            if (sGun == GUN_LAUNCHER) {
                sDrum += 1.0f;
            }
        }
        if (++sReload > spec->reload) {
            sReload = (sAmmo[sGun] < spec->mag) ? 1 : 0;
            if ((sReload == 0) && (sGun == GUN_LAUNCHER)) {
                PlaySound(GUN_SOUND_MAG_IN, 1.6f);
            } else if ((sReload == 0) && sWasEmpty) {
                sPumpTimer = 11;
                sWait = 11;
            }
        }
        return;
    }
    if (sReload == (s16)(spec->reload * 0.14f)) {
        PlaySound(GUN_SOUND_MAG_OUT, 1.6f);
        Push(RECOIL_RISE, -0.06f, 1.0f);
    } else if ((sReload == (s16)(spec->reload * AK_MAG_THROWN) + 1) && sWasEmpty) {
        ThrowMagazine(play, player);
        Push(RECOIL_PUSH, 0.05f, 0.9f); // His whole upper body goes along with it.
    } else if (sReload == (s16)(spec->reload * 0.55f)) {
        PlaySound(GUN_SOUND_MAG_IN, 1.7f);
    } else if (sReload == ((s16)(spec->reload * 0.55f) + 3)) {
        // When it clicks into place
        Push(RECOIL_RISE, 0.1f, 1.0f);
        Push(RECOIL_LEAN, 0.03f, 0.8f);
    } else if ((sReload == (s16)(spec->reload * 0.76f)) && sWasEmpty) {
        PlaySound(GUN_SOUND_BOLT, 1.8f);
        Push(RECOIL_BACK, 1.0f, 1.0f);
        Push(RECOIL_TILT, 0.09f, 1.0f);
    }
    if (++sReload > (s16)(spec->reload * (sWasEmpty ? 1.0f : AK_QUICK_END))) {
        sReload = 0;
        sAmmo[sGun] = spec->mag;
        sWasEmpty = false;
    }
}

static void UpdateGun(PlayState* play, Player* player) {
    const GunSpec* spec = &sSpecs[sGun];
    f32 t;

    DECR(sWait);
    DECR(sHip);
    Math_StepToF(&sHeat, 0.0f, 0.07f);
    sKick *= (sGun == GUN_AK) ? 0.6f : 0.72f;
    Math_StepToF(&sDrum, 0.0f, 0.25f);
    UpdateRecoil();

    if (sSwap > 0) {
        if (--sSwap == (SWAP_FRAMES / 2)) {
            sGun = sNextGun;
            sWait = sPumpTimer = 0;
            PlaySound((sGun == GUN_SHOTGUN)    ? GUN_SOUND_PUMP
                      : (sGun == GUN_LAUNCHER) ? GUN_SOUND_LOAD
                      : (sGun == GUN_REVOLVER) ? GUN_SOUND_MAG_IN
                      : (sGun == GUN_FLAMER)   ? GUN_SOUND_WHOOMP
                                               : GUN_SOUND_BOLT,
                      (sGun == GUN_FLAMER) ? 0.7f : 1.4f);
        }
        sTrigger = 0;
    }
    if ((sTrigger > 0) || sIsHeld) {
        sHip = 24;
    }
    Math_StepToF(&sAim, (sIsAiming || (sHip > 0) || (sReload > 0)) ? 1.0f : 0.0f, 0.34f);

    UpdateReload(play, player);
    if ((sGun == GUN_FLAMER) && sHasGunMtx && (sSwap == 0) && (sPlace.scale > 0.0f)) {
        // The tip of the thin pipe below the nozzle
        Vec3f burner = { 0.0f, 0.56f * sPlace.scale, 15.85f * sPlace.scale };
        Vec3f pilot;

        Matrix_Push();
        Matrix_Put(&sGunMtx);
        Matrix_MultVec3f(&burner, &pilot);
        Matrix_Pop();
        Flames_SetPilot(&pilot);
    }
    if (sIsAiming && (sAim > 0.65f)) {
        Vec3f shoulder;
        Vec3f ahead;

        GetShoulder(player, &shoulder);
        GetDir(sAimYaw, sAimPitch, &ahead);
        Reactions_SeeGun(play, player, &shoulder, &ahead);
    }
    if ((sSwap == 0) && (sReload == 0) && (sWait == 0)) {
        if (sAmmo[sGun] <= 0) {
            if (sTrigger > 0) {
                PlaySound(GUN_SOUND_DRY, 1.5f);
                sTrigger = 0;
            }
            StartReload();
        } else if (((sTrigger > 0) || (sIsHeld && (sGun != GUN_REVOLVER))) && (sAim > 0.65f) && (sLook.aim > 0.55f) &&
                   (sLook.body > 0.5f)) {
            if (sGun == GUN_FLAMER) {
                SprayFire(play, player);
            } else {
                Fire(play, player);
            }
        }
    }
    if (sFlameFade > 0) {
        sFlameFade--;
        if (sFlameFade < 6) {
            GunSound_FadeFlame();
            sFlameTime = 0;
        }
    }
    if ((sTrigger > 0) && (sSwap == 0)) {
        sTrigger--;
    }

    // The pump or bolt
    if (sGun == GUN_SHOTGUN) {
        sPump = 0.0f;
        if (sPumpTimer > 0) {
            sPumpTimer--;
            t = (10.0f - sPumpTimer) / 10.0f; // Back and forth again
            sPump = (t > 0.0f) ? Math_SinF(t * 3.14159f) : 0.0f;
            if (sPumpTimer == 9) {
                PlaySound(GUN_SOUND_PUMP, 1.9f);
                Push(RECOIL_BACK, 0.8f, 0.9f);
                Push(RECOIL_RISE, -0.06f, 0.9f);
            } else if ((sPumpTimer == 6) && !sWasEmpty) {
                EjectCasing(play, true);
            } else if (sPumpTimer == 0) {
                sWasEmpty = false;
            }
        }
    } else if (sGun != GUN_AK) {
        // The hammer of the revolver falls, and he pulls it back for the next shot.
        sPump = (sGun != GUN_REVOLVER) ? 0.0f : (sWait > 5) ? 0.0f : (sWait > 0) ? (1.0f - (sWait * 0.16f)) : (sHip > 0) ? 1.0f : 0.2f;
    } else if ((sReload > 0) && sWasEmpty) {
        // Together with the sound: pulled all the way back, held for a moment, and let go
        static const f32 sPull[] = { 0.0f, 0.54f, 1.0f, 1.0f, 1.0f, 0.4f };
        s32 frame = sReload - (s16)(spec->reload * 0.76f);

        sPump = ((frame >= 0) && (frame < ARRAY_COUNT(sPull))) ? sPull[frame] : 0.0f;
    } else {
        // Thrown back by every shot, and closed again before the next one
        sPump = (sSinceShot == 0) ? 1.0f : (sSinceShot == 1) ? 0.35f : 0.0f;
    }
}

static void UpdateCamera(PlayState* play, Player* player) {
    // The one that follows a vehicle has already been moved for this update.
    Camera* mainCam = Vehicle_IsShooter() ? GET_ACTIVE_CAM(play) : Play_GetCamera(play, CAM_ID_MAIN);
    Vec3f at;
    Vec3f eye;
    Vec3f dir;
    Vec3f shake;
    f32 rattle;
    f32 fov = 50.0f + (sBack * 0.55f);
    f32 k;

    sShake *= 0.76f;
    sBlast *= 0.89f;
    sBack *= 0.6f;
    if (!sIsAiming) {
        if (sHasCamera) {
            sHasCamera = false;
            // Unless something else has already taken it over. The normal camera moves on from where this one is.
            if (!Execution_IsActive() && !Vehicle_IsDriving() && !Feral_IsActive()) {
                ModCamera_End(play);
            }
        }
        sZoom = 0.0f;
        return;
    }
    UpdateShoulder(play, player, !sHasCamera);
    if (!sHasCamera) {
        ModCamera_Start(play);
        sHasCamera = true;
    }
    Math_StepToF(&sZoom, 1.0f, 0.2f);
    k = sZoom * sZoom * (3.0f - (2.0f * sZoom));
    GetCameraPlace(play, player, &at, &eye, &dir);

    // Thrown back by the shot, and shaking in every direction
    rattle = sShake + sBlast;
    shake.x = Rand_CenteredFloat(rattle) - (dir.x * sBack);
    shake.y = Rand_CenteredFloat(rattle) - (dir.y * sBack);
    shake.z = Rand_CenteredFloat(rattle) - (dir.z * sBack);
    Math_Vec3f_Sum(&eye, &shake, &eye);
    Math_Vec3f_Sum(&at, &shake, &at);
    // And it turns a little too, which moves everything far away.
    at.x += Rand_CenteredFloat(rattle * 0.3f);
    at.y += Rand_CenteredFloat(rattle * 0.3f);
    at.z += Rand_CenteredFloat(rattle * 0.3f);
    if (k < 1.0f) {
        eye.x = mainCam->eye.x + ((eye.x - mainCam->eye.x) * k);
        eye.y = mainCam->eye.y + ((eye.y - mainCam->eye.y) * k);
        eye.z = mainCam->eye.z + ((eye.z - mainCam->eye.z) * k);
        at.x = mainCam->at.x + ((at.x - mainCam->at.x) * k);
        at.y = mainCam->at.y + ((at.y - mainCam->at.y) * k);
        at.z = mainCam->at.z + ((at.z - mainCam->at.z) * k);
        fov = mainCam->fov + ((fov - mainCam->fov) * k);
    }
    ModCamera_Set(play, &at, &eye, fov);
}

static void UpdateEffects(PlayState* play) {
    s32 i;

    DECR(sFlash);
    DECR(sDoorKick);
    for (i = 0; i < ARRAY_COUNT(sDoorFlashes); i++) {
        DECR(sDoorFlashes[i].time);
    }
    if (sLightTimer > 0) {
        sLightTimer--;
    } else if (sLight != NULL) {
        LightContext_RemoveLight(play, &play->lightCtx, sLight);
        sLight = NULL;
    }
    for (i = 0; i < MAX_SPARKS; i++) {
        Spark* spark = &sSparks[i];

        if (spark->life > 0) {
            spark->life--;
            spark->velocity.y -= 1.2f;
            Math_Vec3f_Sum(&spark->pos, &spark->velocity, &spark->pos);
        }
    }
    for (i = 0; i < MAX_CASINGS; i++) {
        Casing* casing = &sCasings[i];
        Vec3f prev;

        if (casing->life == 0) {
            continue;
        }
        casing->life--;
        casing->velocity.y -= 1.2f;
        prev = casing->pos;
        Math_Vec3f_Sum(&casing->pos, &casing->velocity, &casing->pos);
        casing->spin += casing->spinSpeed;
        if (casing->magScale > 0.0f) {
            if (casing->spinSpeed == 0) {
                Math_SmoothStepToS(&casing->spin, (casing->spin >= 0) ? 0x4000 : -0x4000, 2, 0x2000, 0x400); // On its side
            } else {
                // It flies further than an empty case, so there can be a wall or another floor.
                CollisionPoly* poly;
                Vec3f above;

                Feral_BounceOffWalls(play, &prev, &casing->pos, &casing->velocity);
                above = casing->pos;
                above.y += 20.0f;
                casing->floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above) + (0.6f * casing->magScale);
            }
        }
        if ((casing->pos.y < casing->floorY) && (casing->velocity.y < 0.0f)) {
            casing->pos.y = casing->floorY;
            if (casing->velocity.y < -2.5f) {
                casing->velocity.y *= -0.4f;
                casing->spinSpeed = -casing->spinSpeed / 2;
            } else {
                casing->velocity.y = 0.0f;
                casing->spinSpeed = 0;
                if (casing->magScale == 0.0f) {
                    casing->spin = 0;
                }
            }
            casing->velocity.x *= 0.5f;
            casing->velocity.z *= 0.5f;
        }
    }
}

// After everyone has moved, and the colliders for this frame are known
void Guns_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    UpdateEffects(play);
    if (sIsActive && !CanUseGuns(play, player)) {
        sIsActive = sIsAiming = false;
    }
    if (sIsSceneBurning) {
        sIsSceneBurning = false;
    } else if (!sIsActive || (sGun != GUN_FLAMER)) {
        if (sFlameFade > 0) {
            sFlameFade--;
            GunSound_FadeFlame();
        }
        sFlameTime = 0;
    }
    if (sIsActive) {
        if (sIsAiming && !Vehicle_IsShooter()) {
            player->actor.shape.rot.y = player->parallelYaw = sAimYaw;
        }
        UpdateGun(play, player);
    } else {
        sAim = 0.0f;
    }
    UpdateBullets(play, player);
    UpdateGrenades(play, player);
    Flames_Update(play, player);
    UpdateCamera(play, player);
    // Not for every single bullet, because it takes some looking around
    if (sHasFired && ((play->gameplayFrames % 4) == 0)) {
        sHasFired = false;
        Reactions_HearShot(play, player, &player->actor.world.pos);
    }
}

// Link himself

static void RotateVec(Vec3f* v, f32 sin, f32 cos) {
    f32 x = v->x;

    v->x = (x * cos) + (v->z * sin);
    v->z = (v->z * cos) - (x * sin);
}

static void RotateFrame(Frame* frame, f32 yaw) {
    f32 sin = Math_SinF(yaw);
    f32 cos = Math_CosF(yaw);

    RotateVec(&frame->x, sin, cos);
    RotateVec(&frame->y, sin, cos);
    RotateVec(&frame->z, sin, cos);
}

static void Follow(f32* value, f32 target, f32 k) {
    *value += (target - *value) * k;
}

// Once for every update, because a paused game keeps drawing.
static void UpdateLook(PlayState* play, Player* player, const Frame* root, f32 upright) {
    const FormShape* shape = &sShapes[player->transformation];
    Vec3s* joints = player->skelAnime.jointTable;
    s32 canPose = sIsActive && (upright > 0.75f);
    f32 lag;
    Vec3f pos;

    if ((sLook.frame == play->gameplayFrames) && sLook.hasRoot) {
        return;
    }
    sLook.frame = play->gameplayFrames;
    if (sLook.form != player->transformation) {
        sLook.form = player->transformation;
        sLook.arms = sLook.body = 0.0f;
        sLook.hasRoot = false;
    }

    // Eased by the pose itself
    Math_StepToF(&sLook.arms, sIsActive ? 1.0f : 0.0f, 0.25f);
    Math_StepToF(&sLook.body, canPose ? 1.0f : 0.0f, canPose ? 0.2f : 0.34f);
    Follow(&sLook.aim, sAim, 0.5f);
    Follow(&sLook.pitch, sIsAiming ? (sAimPitch * (3.14159265f / 32768.0f)) : 0.0f, sIsAiming ? 0.75f : 0.3f);
    if (sReload > 0) {
        sLook.reload = (f32)sReload / sSpecs[sGun].reload;
        sLook.wasEmpty = sWasEmpty; // Still needed while his arms go back
    }
    Math_StepToF(&sLook.reloadMix, (sReload > 0) ? 1.0f : 0.0f, 0.2f);

    if (Vehicle_IsDrawingShooter()) {
        f32 turn = (sAim > 0.5f) ? BINANG_TO_RAD((s16)(sAimYaw - player->actor.shape.rot.y)) : 0.0f;
        f32 rest = turn - sLook.seatTurn;

        // The short way around
        rest = (rest > 3.14159265f) ? (rest - 6.2831853f) : (rest < -3.14159265f) ? (rest + 6.2831853f) : rest;
        sLook.seatTurn += rest * 0.55f;
        sLook.seatTurn = (sLook.seatTurn > 3.14159265f)    ? (sLook.seatTurn - 6.2831853f)
                         : (sLook.seatTurn < -3.14159265f) ? (sLook.seatTurn + 6.2831853f)
                                                           : sLook.seatTurn;
        rest = (sLook.seatTurn > 1.3f) ? (sLook.seatTurn - 1.3f) : (sLook.seatTurn < -1.3f) ? (sLook.seatTurn + 1.3f) : 0.0f;
        Follow(&sLook.seatHips, rest, 0.4f);
    } else {
        sLook.seatTurn = sLook.seatHips = 0.0f;
    }
    lag = sIsAiming ? CLAMP((s16)(sAimYaw - sLastAimYaw) * (3.14159265f / 32768.0f) * -0.6f, -0.14f, 0.14f) : 0.0f;
    sLastAimYaw = sAimYaw;
    Follow(&sLook.lag, lag, 0.4f);
    sTurn = (ABS_ALT(sTurn) < 0x100) ? 0 : (s16)(sTurn * 0.55f);

    // The hips swing with every step. His back goes along with a little of that, and the gun with even less.
    pos.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    pos.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    pos.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;
    if (!sLook.hasRoot) {
        sLook.hasRoot = true;
        sLook.root = pos;
        sLook.swayX = sLook.swayZ = sLook.swayYaw = 0.0f;
    }
    Follow(&sLook.root.x, pos.x, 0.3f);
    Follow(&sLook.root.y, pos.y, 0.3f);
    Follow(&sLook.root.z, pos.z, 0.3f);
    if (canPose) {
        Frame waist; // X points down here, and Y backwards.

        GetJointFrame(root, &joints[JOINT_WAIST], &waist);
        Follow(&sLook.swayX, CLAMP(waist.x.x * -0.35f, -0.12f, 0.12f), 0.4f);
        Follow(&sLook.swayZ, CLAMP(waist.x.z * -0.30f, -0.10f, 0.12f), 0.4f);
        Follow(&sLook.swayYaw, CLAMP(waist.y.x * 0.22f, -0.13f, 0.13f), 0.4f);
    }
}

// Makes the left arm longer until RestoreArm, like the legs on a motorcycle.
static s16* sArmBones[2];
static s16 sArmLengths[2];

static void StretchArm(Player* player, f32 stretch) {
    static const u8 sLimbs[] = { PLAYER_LIMB_LEFT_FOREARM - 1, PLAYER_LIMB_LEFT_HAND - 1 };
    s32 i;

    for (i = 0; i < 2; i++) {
        LodLimb* limb = Lib_SegmentedToVirtual(player->skelAnime.skeleton[sLimbs[i]]);

        sArmBones[i] = &limb->jointPos.x;
        sArmLengths[i] = limb->jointPos.x;
        limb->jointPos.x = (s16)(s32)(limb->jointPos.x * stretch);
    }
}

static void RestoreArm(void) {
    s32 i;

    for (i = 0; i < 2; i++) {
        if (sArmBones[i] != NULL) {
            *sArmBones[i] = sArmLengths[i];
            sArmBones[i] = NULL;
        }
    }
}

// The tanks are on his back instead of his sword and shield. For human Link, the game looks up the scabbard itself.
static void HideSheath(Player* player) {
    static Gfx* sNothing[2] = { NULL, NULL };

    player->sheathType = PLAYER_MODELTYPE_SHEATH_13;
    player->sheathDLists = sNothing;
    if (sHiddenScabbard > 0) {
        return; // Still hidden
    }
    sHiddenScabbard = GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SWORD);
    if (sHiddenScabbard > 0) {
        Gfx** scabbard = &gPlayerSwordSheaths[2 * (sHiddenScabbard - 1)];

        sSavedScabbard[0] = scabbard[0];
        sSavedScabbard[1] = scabbard[1];
        scabbard[0] = scabbard[1] = NULL;
    }
}

static void SaveLook(Player* player) {
    s32 i;

    for (i = 0; i < PLAYER_JOINTS; i++) {
        sSavedJoints[i] = player->skelAnime.jointTable[i];
    }
    sSavedHeadRot = player->headLimbRot;
    sSavedUpperRot = player->upperLimbRot;
    sSavedUpperYaw = player->upperLimbYawSecondary;
    sSavedHands[0] = player->leftHandType;
    sSavedHands[1] = player->rightHandType;
    sSavedHandDLs[0] = player->leftHandDLists;
    sSavedHandDLs[1] = player->rightHandDLists;
    sSavedSheath = player->sheathType;
    sSavedSheathDLs = player->sheathDLists;
    sHasBackMtx = false;
    sIsPosed = true;
    sForm = player->transformation;
}

static void PlaceSceneGun(const Vec3f* from) {
    Vec3f y = Cross(&sScene.z, &sScene.x);

    bzero(&sGunMtx, sizeof(sGunMtx));
    sGunMtx.xx = sScene.x.x;
    sGunMtx.yx = sScene.x.y;
    sGunMtx.zx = sScene.x.z;
    sGunMtx.xy = y.x;
    sGunMtx.yy = y.y;
    sGunMtx.zy = y.z;
    sGunMtx.xz = sScene.z.x;
    sGunMtx.yz = sScene.z.y;
    sGunMtx.zz = sScene.z.z;
    sGunMtx.xw = from->x + sScene.pos.x;
    sGunMtx.yw = from->y + sScene.pos.y;
    sGunMtx.zw = from->z + sScene.pos.z;
    sGunMtx.ww = 1.0f;
    bzero(&sPlace, sizeof(sPlace));
    sPlace.scale = sScene.scale;
    sPlace.stretch = 1.0f;
    sPlace.hasMag = true;
    sHasGunMtx = true;
}

// The arms are posed already, by whoever plays this.
static void PrepareScene(PlayState* play, Player* player) {
    static Vec3s sZero;
    s32 form = 2 * player->transformation;

    SaveLook(player);
    player->headLimbRot = player->upperLimbRot = sZero;
    player->upperLimbYawSecondary = 0;
    player->leftHandType = sScene.isLeftClosed ? PLAYER_MODELTYPE_LH_CLOSED : PLAYER_MODELTYPE_LH_OPEN;
    player->rightHandType = sScene.isRightClosed ? PLAYER_MODELTYPE_RH_CLOSED : PLAYER_MODELTYPE_RH_OPEN;
    player->leftHandDLists = sScene.isLeftClosed ? &gPlayerLeftHandClosedDLs[form] : &gPlayerLeftHandOpenDLs[form];
    player->rightHandDLists = sScene.isRightClosed ? &gPlayerRightHandClosedDLs[form] : &gPlayerRightHandOpenDLs[form];
    if (sGun == GUN_FLAMER) {
        HideSheath(player);
    }
    if ((sScene.mix < 1.0f) && ((play->gameplayFrames - sGunFrame) < 3)) {
        MtxF last = sGunMtx;
        f32* from = (f32*)&last;
        f32* to = (f32*)&sGunMtx;
        s32 i;

        PlaceSceneGun(&player->actor.world.pos);
        for (i = 0; i < 16; i++) {
            to[i] = from[i] + ((to[i] - from[i]) * sScene.mix);
        }
    } else {
        PlaceSceneGun(&player->actor.world.pos);
    }
    sLook.arms = sLook.body = 0.0f;
    sLook.hasRoot = false;
}

void Guns_BeforePlayerDraw(PlayState* play, Player* player) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Vec3s* joints = player->skelAnime.jointTable;
    const FormShape* shape = &sShapes[player->transformation];
    GunPose pose;
    f32 turn;
    f32 yaw;
    f32 keep;
    Frame root;
    Frame upper;

    sIsPosed = false;
    sHasGunMtx = false;
    if (player == GET_PLAYER(play)) {
        sDrawnPos = player->actor.world.pos;
    }
    if (sIsPlaying && (joints != NULL)) {
        PrepareScene(play, player);
        return;
    }
    if ((joints == NULL) || (!sIsActive && ((sLook.arms <= 0.0f) || Vehicle_IsDriving() || Feral_IsActive() ||
                                            (sLook.form != player->transformation)))) {
        sLook.arms = sLook.body = 0.0f;
        sLook.hasRoot = false;
        return;
    }
    SaveLook(player);

    if (sIsActive) {
        player->leftHandType = PLAYER_MODELTYPE_LH_CLOSED;
        player->rightHandType = PLAYER_MODELTYPE_RH_CLOSED;
        player->leftHandDLists = &gPlayerLeftHandClosedDLs[2 * player->transformation];
        player->rightHandDLists = &gPlayerRightHandClosedDLs[2 * player->transformation];
        if (sGun == GUN_FLAMER) {
            HideSheath(player);
        }
    }

    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &root);
    GetJointFrame(&root, &joints[JOINT_UPPER], &upper);
    // While he rolls or does a flip, his back moves like the game wants it to, with the gun held against his chest.
    UpdateLook(play, player, &root, upper.x.y);
    keep = 1.0f - sLook.body;
    player->headLimbRot.x *= keep;
    player->headLimbRot.y *= keep;
    player->headLimbRot.z *= keep;
    player->upperLimbRot.x *= keep;
    player->upperLimbRot.y *= keep;
    player->upperLimbRot.z *= keep;
    player->upperLimbYawSecondary *= keep;

    // He already faces where he aims. His hips take a moment to get there, and his back only as long as it can't twist any
    // further.
    turn = sTurn * (3.14159265f / 32768.0f);
    yaw = (turn > 0.6f) ? (turn - 0.6f) : (turn < -0.6f) ? (turn + 0.6f) : 0.0f;
    if (sTurn != 0) {
        RotateFrame(&root, turn);
        SetJoint(&joints[JOINT_ROOT], &sWorld, &root);
        RotateFrame(&root, -yaw); // What follows is seen from his back.
    } else if (Vehicle_IsDrawingShooter() && (sLook.seatTurn != 0.0f)) {
        // On his seat only his back turns, and his hips if that isn't enough.
        RotateFrame(&root, sLook.seatHips);
        SetJoint(&joints[JOINT_ROOT], &sWorld, &root);
        RotateFrame(&root, -sLook.seatTurn);
    }

    pose.form = player->transformation;
    pose.gun = sGun;
    pose.aim = sLook.aim;
    pose.pitch = sLook.pitch;
    pose.reload = sLook.reload;
    pose.wasEmpty = sLook.wasEmpty;
    pose.reloadMix = sLook.reloadMix;
    pose.pump = sPump;
    pose.swap = (sSwap > 0) ? (1.0f - (fabsf(sSwap - (SWAP_FRAMES * 0.5f)) / (SWAP_FRAMES * 0.5f))) : 0.0f;
    pose.swap = pose.swap * pose.swap * (3.0f - (2.0f * pose.swap));
    pose.tuck = sIsActive ? keep : 0.0f;
    pose.back = sRecoil[RECOIL_BACK];
    pose.rise = sRecoil[RECOIL_RISE] + (Math_SinF(play->gameplayFrames * 0.09f) * 0.012f); // And he breathes.
    pose.side = sRecoil[RECOIL_SIDE] + sLook.lag;
    pose.tilt = sRecoil[RECOIL_TILT] + (sLook.lag * 0.8f);
    pose.lean = sRecoil[RECOIL_LEAN];
    pose.push = sRecoil[RECOIL_PUSH];
    pose.swayX = sLook.swayX;
    pose.swayZ = sLook.swayZ;
    pose.swayYaw = sLook.swayYaw;
    pose.bob.x = (sLook.root.x - (joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale)) * 0.65f;
    pose.bob.y = (sLook.root.y - (joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale)) * 0.65f;
    pose.bob.z = (sLook.root.z - (joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale)) * 0.65f;
    pose.bob.x = CLAMP(pose.bob.x, -2.0f, 2.0f) * sLook.body;
    pose.bob.y = CLAMP(pose.bob.y, -2.0f, 2.0f) * sLook.body;
    pose.bob.z = CLAMP(pose.bob.z, -2.0f, 2.0f) * sLook.body;
    pose.body = sLook.body * sLook.body * (3.0f - (2.0f * sLook.body));
    pose.arms = sLook.arms * sLook.arms * (3.0f - (2.0f * sLook.arms));
    pose.isUpright = upper.x.y > 0.6f;
    GunPose_Apply(&pose, &root, joints, &sPlace);
    StretchArm(player, 1.0f + ((sPlace.stretch - 1.0f) * pose.arms));
}

static void CopyAxis(Vec3f* axis, f32 x, f32 y, f32 z) {
    axis->x = x;
    axis->y = y;
    axis->z = z;
    Normalize(axis);
}

// The gun is wherever his right hand is.
void Guns_AfterLimb(s32 limbIndex) {
    MtxF hand;
    Frame axes;
    Vec3f pos;
    f32 scale = sPlace.scale;
    f32 length;

    if (sIsPosed && (sIsActive || sIsPlaying) && (limbIndex == PLAYER_LIMB_TORSO)) {
        Matrix_Get(&sBackMtx);
        sHasBackMtx = true;
    }
    if (!sIsPosed || !sIsActive || sIsPlaying || (limbIndex != PLAYER_LIMB_RIGHT_HAND)) {
        return;
    }
    Matrix_Get(&hand);
    CopyAxis(&axes.y, hand.xx, hand.yx, hand.zx);
    CopyAxis(&axes.z, hand.xy, hand.yy, hand.zy);
    CopyAxis(&axes.x, hand.xz, hand.yz, hand.zz);
    pos.x = hand.xw;
    pos.y = hand.yw;
    pos.z = hand.zw;
    length = GunPose_GetHandLength(sForm);
    AddScaled(&pos, &axes.z, length);
    GunPose_TiltHand(sGun, &axes.y, &axes.z, &axes.x, true);
    pos = Offset(&pos, &axes, GunPose_GetGrip(sGun, 0) * scale, GunPose_GetGrip(sGun, 1) * scale,
                 GunPose_GetGrip(sGun, 2) * scale);

    bzero(&sGunMtx, sizeof(sGunMtx));
    sGunMtx.xx = axes.x.x;
    sGunMtx.yx = axes.x.y;
    sGunMtx.zx = axes.x.z;
    sGunMtx.xy = axes.y.x;
    sGunMtx.yy = axes.y.y;
    sGunMtx.zy = axes.y.z;
    sGunMtx.xz = axes.z.x;
    sGunMtx.yz = axes.z.y;
    sGunMtx.zz = axes.z.z;
    sGunMtx.xw = pos.x;
    sGunMtx.yw = pos.y;
    sGunMtx.zw = pos.z;
    sGunMtx.ww = 1.0f;
    sHasGunMtx = true;
}

static void DrawPart(GraphicsContext* gfxCtx, Gfx* part, f32 x, f32 y, f32 z) {
    Matrix_Put(&sGunMtx);
    Matrix_Scale(sPlace.scale, sPlace.scale, sPlace.scale, MTXMODE_APPLY);
    Matrix_Translate(x, y, z, MTXMODE_APPLY);
    Vehicle_DrawModel(gfxCtx, part);
}

// The tanks on his back, and the hose from there to the gun
#define HOSE_POINTS 7

static void DrawTanks(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    const FormShape* shape = &sShapes[sForm];
    f32 scale = sPlace.scale * 0.72f;
    Vec3f spine;
    Vec3f front;
    Vec3f side;
    MtxF mtx;

    CopyAxis(&spine, sBackMtx.xx, sBackMtx.yx, sBackMtx.zx);
    CopyAxis(&front, sBackMtx.xy, sBackMtx.yy, sBackMtx.zy);
    CopyAxis(&side, sBackMtx.xz, sBackMtx.yz, sBackMtx.zz);
    bzero(&mtx, sizeof(mtx));
    mtx.xx = -side.x;
    mtx.yx = -side.y;
    mtx.zx = -side.z;
    mtx.xy = spine.x;
    mtx.yy = spine.y;
    mtx.zy = spine.z;
    mtx.xz = -front.x;
    mtx.yz = -front.y;
    mtx.zz = -front.z;
    mtx.xw = sBackMtx.xw + (spine.x * (shape->shoulder.x + 1.0f)) - (front.x * 4.4f * scale);
    mtx.yw = sBackMtx.yw + (spine.y * (shape->shoulder.x + 1.0f)) - (front.y * 4.4f * scale);
    mtx.zw = sBackMtx.zw + (spine.z * (shape->shoulder.x + 1.0f)) - (front.z * 4.4f * scale);
    mtx.ww = 1.0f;
    Matrix_Put(&mtx);
    Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
    Vehicle_DrawModel(gfxCtx, flamer_tanks_dl);
    {
        // From below the right tank, hanging down a little, to the back of the gun
        static const Vec3f sFrom = { -1.75f, -6.6f, 1.8f };
        static const Vec3f sTo = { 0.0f, 0.4f, -3.4f };
        Vec3f points[4];
        Vec3f last;
        s32 i;

        Matrix_MultVec3f((Vec3f*)&sFrom, &points[0]);
        points[1] = points[0];
        AddScaled(&points[1], &spine, -6.0f * scale);
        Matrix_Put(&sGunMtx);
        Matrix_Scale(sPlace.scale, sPlace.scale, sPlace.scale, MTXMODE_APPLY);
        Matrix_MultVec3f((Vec3f*)&sTo, &points[3]);
        points[2] = points[3];
        points[2].x -= sGunMtx.xz * 3.0f * sPlace.scale;
        points[2].y -= (sGunMtx.yz * 3.0f * sPlace.scale) + (4.0f * scale);
        points[2].z -= sGunMtx.zz * 3.0f * sPlace.scale;
        last = points[0];
        for (i = 1; i <= HOSE_POINTS; i++) {
            f32 t = (f32)i / HOSE_POINTS;
            f32 u = 1.0f - t;
            Vec3f next = { 0.0f, 0.0f, 0.0f };
            Vec3f way;
            f32 length;

            AddScaled(&next, &points[0], u * u * u);
            AddScaled(&next, &points[1], 3.0f * u * u * t);
            AddScaled(&next, &points[2], 3.0f * u * t * t);
            AddScaled(&next, &points[3], t * t * t);
            way = next;
            AddScaled(&way, &last, -1.0f);
            length = Normalize(&way);
            Matrix_Translate(last.x, last.y, last.z, MTXMODE_NEW);
            Matrix_RotateYS(Math_Atan2S(way.x, way.z), MTXMODE_APPLY);
            Matrix_RotateXS(-Math_Atan2S(way.y, sqrtf(SQ(way.x) + SQ(way.z))), MTXMODE_APPLY);
            Matrix_Scale(scale, scale, (length * 1.12f), MTXMODE_APPLY);
            Vehicle_DrawModel(gfxCtx, flamer_hose_dl);
            last = next;
        }
    }
}

void Guns_AfterPlayerDraw(PlayState* play, Player* player) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Vec3f pos;
    s32 i;

    if (!sIsPosed) {
        return;
    }
    sIsPosed = false;
    RestoreArm();
    for (i = 0; i < PLAYER_JOINTS; i++) {
        player->skelAnime.jointTable[i] = sSavedJoints[i];
    }
    player->headLimbRot = sSavedHeadRot;
    player->upperLimbRot = sSavedUpperRot;
    player->upperLimbYawSecondary = sSavedUpperYaw;
    player->leftHandType = sSavedHands[0];
    player->rightHandType = sSavedHands[1];
    player->leftHandDLists = sSavedHandDLs[0];
    player->rightHandDLists = sSavedHandDLs[1];
    player->sheathType = sSavedSheath;
    player->sheathDLists = sSavedSheathDLs;
    if (sHiddenScabbard > 0) {
        gPlayerSwordSheaths[2 * (sHiddenScabbard - 1)] = sSavedScabbard[0];
        gPlayerSwordSheaths[(2 * (sHiddenScabbard - 1)) + 1] = sSavedScabbard[1];
        sHiddenScabbard = 0;
    }
    if (!sHasGunMtx) {
        return;
    }
    sGunFrame = play->gameplayFrames;

    pos.x = sGunMtx.xw;
    pos.y = sGunMtx.yw;
    pos.z = sGunMtx.zw;
    OPEN_DISPS(gfxCtx);
    Matrix_Push();
    Vehicle_SetupModels(play, &pos);
    if (sGun == GUN_AK) {
        DrawPart(gfxCtx, ak_body_dl, 0.0f, 0.0f, 0.0f);
        DrawPart(gfxCtx, ak_bolt_dl, 0.0f, 0.0f, -BOLT_LENGTH * sPump);
    } else if (sGun == GUN_LAUNCHER) {
        DrawPart(gfxCtx, launcher_body_dl, 0.0f, 0.0f, 0.0f);
        Matrix_Put(&sGunMtx);
        Matrix_Scale(sPlace.scale, sPlace.scale, sPlace.scale, MTXMODE_APPLY);
        Matrix_Translate(0.0f, 1.3f, 0.0f, MTXMODE_APPLY);
        Matrix_RotateZF(sDrum * (3.14159265f / 3.0f), MTXMODE_APPLY); // One chamber further
        Vehicle_DrawModel(gfxCtx, launcher_drum_dl);
        if ((sReload > 0) && sPlace.hasShell) {
            Vec3f shell = sPlace.shellPos;

            AddScaled(&shell, &sPlace.pos, -1.0f);
            DrawPart(gfxCtx, grenade_dl, Dot(&shell, &sPlace.axes.x) / sPlace.scale,
                     Dot(&shell, &sPlace.axes.y) / sPlace.scale, Dot(&shell, &sPlace.axes.z) / sPlace.scale);
        }
    } else if (sGun == GUN_REVOLVER) {
        DrawPart(gfxCtx, revolver_body_dl, 0.0f, 0.0f, 0.0f);
        Matrix_Put(&sGunMtx);
        Matrix_Scale(sPlace.scale, sPlace.scale, sPlace.scale, MTXMODE_APPLY);
        Matrix_Translate(1.9f * sPlace.open, 2.1f - (0.7f * sPlace.open), 0.0f, MTXMODE_APPLY);
        Matrix_RotateZF((sDrum * (3.14159265f * 0.4f)) - (sPlace.open * 0.6f), MTXMODE_APPLY);
        Vehicle_DrawModel(gfxCtx, revolver_cylinder_dl);
        Matrix_Put(&sGunMtx);
        Matrix_Scale(sPlace.scale, sPlace.scale, sPlace.scale, MTXMODE_APPLY);
        Matrix_Translate(0.0f, 2.7f, -0.9f, MTXMODE_APPLY);
        Matrix_RotateXF(-0.75f * sPump, MTXMODE_APPLY);
        Vehicle_DrawModel(gfxCtx, revolver_hammer_dl);
        if ((sReload > 0) && sPlace.hasShell) {
            Vec3f shell = sPlace.shellPos;

            AddScaled(&shell, &sPlace.pos, -1.0f);
            DrawPart(gfxCtx, revolver_rounds_dl, Dot(&shell, &sPlace.axes.x) / sPlace.scale,
                     Dot(&shell, &sPlace.axes.y) / sPlace.scale, Dot(&shell, &sPlace.axes.z) / sPlace.scale);
        }
    } else if (sGun == GUN_FLAMER) {
        DrawPart(gfxCtx, flamer_body_dl, 0.0f, 0.0f, 0.0f);
        if (sHasBackMtx) {
            DrawTanks(play);
        }
    } else {
        DrawPart(gfxCtx, shotgun_body_dl, 0.0f, 0.0f, 0.0f);
        DrawPart(gfxCtx, shotgun_pump_dl, 0.0f, 0.0f, -PUMP_LENGTH * sPump);
        if ((sReload > 0) && sPlace.hasShell) {
            Vec3f shell = sPlace.shellPos;

            AddScaled(&shell, &sPlace.pos, -1.0f);
            DrawPart(gfxCtx, gunshell_dl, Dot(&shell, &sPlace.axes.x) / sPlace.scale,
                     Dot(&shell, &sPlace.axes.y) / sPlace.scale, Dot(&shell, &sPlace.axes.z) / sPlace.scale);
        }
    }
    if ((sGun == GUN_AK) && sPlace.hasMag) {
        DrawPart(gfxCtx, ak_mag_dl, sPlace.magPos.x, sPlace.magPos.y, sPlace.magPos.z);
    }
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    Matrix_Pop();
    CLOSE_DISPS(gfxCtx);
}

// Bullets, flashes and sparks are bright lines that always face the camera. They share one matrix, so that the port doesn't
// mix them up when it draws extra frames in between.
static Vec3f sOrigin;

static void DrawLine(PlayState* play, const Vec3f* from, const Vec3f* to, f32 width, f32 endWidth, u32 color, u32 endColor) {
    Vtx* vtx;
    Vec3f line;
    Vec3f eye;
    Vec3f side;
    f32 length;
    s32 i;
    s32 k;

    line.x = to->x - from->x;
    line.y = to->y - from->y;
    line.z = to->z - from->z;
    eye.x = play->view.eye.x - from->x;
    eye.y = play->view.eye.y - from->y;
    eye.z = play->view.eye.z - from->z;
    side = Cross(&line, &eye);
    length = Normalize(&side);
    if (length < 0.01f) {
        return;
    }
    vtx = GRAPH_ALLOC(play->state.gfxCtx, 4 * sizeof(Vtx));
    for (i = 0; i < 4; i++) {
        const Vec3f* end = (i & 2) ? to : from;
        f32 sign = ((i & 2) ? endWidth : width) * ((i & 1) ? 0.5f : -0.5f);
        f32 pos[3];
        u32 rgba = (i & 2) ? endColor : color;

        pos[0] = (end->x - sOrigin.x) + (side.x * sign);
        pos[1] = (end->y - sOrigin.y) + (side.y * sign);
        pos[2] = (end->z - sOrigin.z) + (side.z * sign);
        for (k = 0; k < 3; k++) {
            vtx[i].v.ob[k] = (s16)CLAMP(pos[k] * 10.0f, -32000.0f, 32000.0f);
        }
        vtx[i].v.flag = 0;
        vtx[i].v.tc[0] = vtx[i].v.tc[1] = 0;
        vtx[i].v.cn[0] = rgba >> 24;
        vtx[i].v.cn[1] = (rgba >> 16) & 0xFF;
        vtx[i].v.cn[2] = (rgba >> 8) & 0xFF;
        vtx[i].v.cn[3] = rgba & 0xFF;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gSPVertex(POLY_XLU_DISP++, vtx, 4, 0);
    gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 1, 3, 2, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawFlash(PlayState* play) {
    f32 size = sSpecs[sGun].flash * ((sFlash == 2) ? 1.0f : 0.55f) * sPlace.scale;
    Vec3f local;
    Vec3f muzzle;
    Vec3f end;
    s32 spikes = (sGun == GUN_SHOTGUN) ? 9 : 7;
    s32 start = Rand_ZeroOne() * 65535.0f;
    s32 i;

    if (sIsAiming && (sGun == GUN_REVOLVER)) {
        size *= 0.6f; // Right in front of the camera. You have to be able to see what you hit.
    }
    local.x = 0.0f;
    local.y = GunPose_GetMuzzle(sGun, true) * sPlace.scale;
    local.z = GunPose_GetMuzzle(sGun, false) * sPlace.scale;
    Matrix_Push();
    Matrix_Put(&sGunMtx);
    Matrix_MultVec3f(&local, &muzzle);
    for (i = 0; i < spikes; i++) {
        s16 angle = start + ((i * 0x10000) / spikes);
        f32 length = size * (8.0f + (Rand_ZeroOne() * 7.0f));
        Vec3f spike;

        spike.x = local.x + (Math_SinS(angle) * length * 0.75f);
        spike.y = local.y + (Math_CosS(angle) * length * 0.75f);
        spike.z = local.z + (length * 0.7f);
        Matrix_MultVec3f(&spike, &end);
        DrawLine(play, &muzzle, &end, size * 7.0f, 0.3f, 0xFFF4C0FF, 0xFF9020C0);
    }
    local.z += size * 24.0f;
    Matrix_MultVec3f(&local, &end);
    DrawLine(play, &muzzle, &end, size * 9.0f, 0.5f, 0xFFFFFFFF, 0xFFB030A0);
    if (sGun == GUN_REVOLVER) {
        // And up, out of the cuts in the barrel
        for (i = 0; i < 4; i++) {
            Vec3f port;
            Vec3f from;

            port.x = 0.0f;
            port.y = 3.6f * sPlace.scale;
            port.z = (9.0f + ((i >> 1) * 1.1f)) * sPlace.scale;
            Matrix_MultVec3f(&port, &from);
            port.x = ((i & 1) ? 5.5f : -5.5f) * size * (0.7f + (Rand_ZeroOne() * 0.6f));
            port.y += 7.5f * size * (0.7f + (Rand_ZeroOne() * 0.6f));
            Matrix_MultVec3f(&port, &end);
            DrawLine(play, &from, &end, size * 3.4f, 0.4f, 0xFFF4C0FF, 0xFF8018A0);
        }
    }
    Matrix_Pop();
}

static void DrawDoorFlash(PlayState* play, DoorFlash* flash, f32 size) {
    Vec3f side = { 0.0f, 0.0f, 0.0f };
    Vec3f up;
    Vec3f end;
    s32 start = Rand_ZeroOne() * 65535.0f;
    s32 i;

    side.x = flash->dir.z;
    side.z = -flash->dir.x;
    Normalize(&side);
    up = Cross(&flash->dir, &side);
    for (i = 0; i < 7; i++) {
        s16 angle = start + ((i * 0x10000) / 7);
        f32 length = size * (8.0f + (Rand_ZeroOne() * 7.0f));

        end = Along(&flash->pos, &side, Math_SinS(angle) * length * 0.7f);
        end = Along(&end, &up, Math_CosS(angle) * length * 0.7f);
        end = Along(&end, &flash->dir, length * 0.7f);
        DrawLine(play, &flash->pos, &end, size * 6.0f, 0.3f, 0xFFF4C0FF, 0xFF9020C0);
    }
    end = Along(&flash->pos, &flash->dir, size * 26.0f);
    DrawLine(play, &flash->pos, &end, size * 8.0f, 0.5f, 0xFFFFFFFF, 0xFFB030A0);
}

static Vec3f sBlinks[GUN_EXEC_SLOTS];
static s32 sBlinkCount;

static s32 IsAnythingFlying(void) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sDoorFlashes); i++) {
        if (sDoorFlashes[i].time > 0) {
            return true;
        }
    }

    for (i = 0; i < MAX_BULLETS; i++) {
        if ((sBullets[i].life != 0) || sBullets[i].isNew) {
            return true;
        }
    }
    for (i = 0; i < MAX_GRENADES; i++) {
        if (sGrenades[i].fuse > 0) {
            return true;
        }
    }
    for (i = 0; i < MAX_SPARKS; i++) {
        if (sSparks[i].life > 0) {
            return true;
        }
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (sAllHands[i].sFlash > 0) {
            return true;
        }
    }
    return (sBlinkCount > 0) || ((sFlash > 0) && sHasGunMtx && (sIsActive || sIsPlaying));
}

static void DrawBullets(PlayState* play) {
    s32 i;

    if (!IsAnythingFlying()) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    sOrigin = GET_PLAYER(play)->actor.world.pos;
    Matrix_Push();
    Matrix_Translate(sOrigin.x, sOrigin.y, sOrigin.z, MTXMODE_NEW);
    Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);

    for (i = 0; i < MAX_BULLETS; i++) {
        Bullet* bullet = &sBullets[i];
        Vec3f tail;
        Vec3f core;
        f32 length;
        f32 width;

        // Those that hit something right away are shown for one frame too.
        if ((bullet->life == 0) && !bullet->isNew) {
            continue;
        }
        bullet->isNew = false;
        length = MIN(Math_Vec3f_DistXYZ(&bullet->prev, &bullet->pos), 75.0f);
        if (length < 1.0f) {
            continue;
        }
        // Far away they would be too thin to see.
        width = ((bullet->gun == GUN_REVOLVER) ? 9.0f : (bullet->gun == GUN_SHOTGUN) ? 3.2f : 4.6f) *
                (1.0f + (Math_Vec3f_DistXYZ(&bullet->pos, &play->view.eye) / 450.0f));
        tail = Along(&bullet->pos, &bullet->dir, -length);
        core = Along(&bullet->pos, &bullet->dir, -length * 0.55f);
        DrawLine(play, &tail, &bullet->pos, width * 0.4f, width, 0xFF700000, 0xFF9A20D8);
        DrawLine(play, &core, &bullet->pos, width * 0.3f, width * 0.55f, 0xFFE06080, 0xFFFFE8FF);
    }
    // A bright trail behind the grenades
    for (i = 0; i < MAX_GRENADES; i++) {
        Grenade* grenade = &sGrenades[i];

        if (grenade->fuse > 0) {
            Vec3f tail = Along(&grenade->pos, &grenade->velocity, -2.2f);

            DrawLine(play, &tail, &grenade->pos, 0.5f, GRENADE_TRAIL, 0xFF500000, 0xFFB040C0);
        }
    }
    for (i = 0; i < MAX_SPARKS; i++) {
        Spark* spark = &sSparks[i];

        if (spark->life > 0) {
            Vec3f tail = Along(&spark->pos, &spark->velocity, -0.9f);

            DrawLine(play, &tail, &spark->pos, 0.3f, 1.8f, 0xFF8010A0, 0xFFF0A0FF);
        }
    }
    // The light on a grenade that is stuck in someone
    for (i = 0; i < sBlinkCount; i++) {
        // As high as it is wide
        Vec3f low = sBlinks[i];
        Vec3f high = sBlinks[i];

        low.y -= 3.5f;
        high.y += 3.5f;
        DrawLine(play, &low, &high, 7.0f, 7.0f, 0xFF201060, 0xFF201060);
        low.y += 2.0f;
        high.y -= 2.0f;
        DrawLine(play, &low, &high, 3.0f, 3.0f, 0xFFB090FF, 0xFFB090FF);
    }
    sBlinkCount = 0;
    if ((sFlash > 0) && sHasGunMtx && (sIsActive || sIsPlaying)) {
        DrawFlash(play);
    }
    for (gLinkPeer = 0; gLinkPeer < LINK_PEERS; gLinkPeer++) {
        if (sTheirHands.sFlash > 0) {
            Guns_SwapFriend();
            if (sHasGunMtx && (sIsActive || sIsPlaying)) {
                DrawFlash(play);
            }
            Guns_SwapFriend();
        }
    }
    gLinkPeer = 0;
    for (i = 0; i < ARRAY_COUNT(sDoorFlashes); i++) {
        if (sDoorFlashes[i].time > 0) {
            // His own is right in front of the camera.
            DrawDoorFlash(play, &sDoorFlashes[i], ((i == LINK_PEERS) ? 0.6f : 1.5f) * ((sDoorFlashes[i].time == 2) ? 1.0f : 0.6f));
        }
    }
    Matrix_Pop();
    gDPPipeSync(POLY_XLU_DISP++);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawCasings(PlayState* play) {
    s32 isReady = false;
    s32 i;

    for (i = 0; i < MAX_CASINGS; i++) {
        Casing* casing = &sCasings[i];

        if (casing->life == 0) {
            continue;
        }
        if (!isReady) {
            isReady = true;
            Matrix_Push();
            Vehicle_SetupModels(play, &casing->pos);
        }
        Matrix_Translate(casing->pos.x, casing->pos.y, casing->pos.z, MTXMODE_NEW);
        Matrix_RotateYS(casing->yaw, MTXMODE_APPLY);
        if (casing->magScale > 0.0f) {
            Matrix_RotateZS(casing->spin, MTXMODE_APPLY);
            Matrix_Scale(casing->magScale, casing->magScale, casing->magScale, MTXMODE_APPLY);
            Matrix_Translate(-sMagMiddle.x, -sMagMiddle.y, -sMagMiddle.z, MTXMODE_APPLY);
            Vehicle_DrawModel(play->state.gfxCtx, ak_mag_dl);
            continue;
        }
        Matrix_RotateXS(casing->spin, MTXMODE_APPLY);
        Matrix_Scale(1.5f, 1.5f, 1.5f, MTXMODE_APPLY);
        Vehicle_DrawModel(play->state.gfxCtx, (casing->isShell == 2) ? bigcase_dl : casing->isShell ? gunshell_dl : casing_dl);
    }
    for (i = 0; i < MAX_GRENADES; i++) {
        Grenade* grenade = &sGrenades[i];

        if (grenade->fuse == 0) {
            continue;
        }
        if (!isReady) {
            isReady = true;
            Matrix_Push();
            Vehicle_SetupModels(play, &grenade->pos);
        }
        Matrix_Translate(grenade->pos.x, grenade->pos.y, grenade->pos.z, MTXMODE_NEW);
        if (grenade->isRolling) {
            Matrix_RotateYS(grenade->yaw + 0x4000, MTXMODE_APPLY); // On its side
            Matrix_RotateZS(grenade->spin, MTXMODE_APPLY);
        } else {
            Matrix_RotateYS(grenade->yaw, MTXMODE_APPLY);
            Matrix_RotateXS(grenade->spin, MTXMODE_APPLY);
        }
        Matrix_Scale(GRENADE_SCALE * GRENADE_FATNESS, GRENADE_SCALE * GRENADE_FATNESS, GRENADE_SCALE, MTXMODE_APPLY);
        Vehicle_DrawModel(play->state.gfxCtx, grenade_big_dl);
    }
    if (isReady) {
        OPEN_DISPS(play->state.gfxCtx);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
        CLOSE_DISPS(play->state.gfxCtx);
        Matrix_Pop();
    }
}

static void DrawNumber(PlayState* play, s32 number, s32 x, s32 y, s32 r, s32 g, s32 b, s32 alpha) {
    u8* digits = play->interfaceCtx.parameterSegment + SEGMENT_OFFSET(gCounterDigit0Tex);
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < 2; i++) {
        s32 digit = (i == 0) ? (number / 10) : (number % 10);

        if ((i == 0) && (digit == 0)) {
            continue;
        }
        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 0, 0, 0, alpha);
        OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, digits + (8 * 16 * digit), 8, 16, x + (i * 8) + 1, y + 1, 8, 16,
                                         1 << 10, 1 << 10);
        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, r, g, b, alpha);
        OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, digits + (8 * 16 * digit), 8, 16, x + (i * 8), y, 8, 16, 1 << 10,
                                         1 << 10);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawAmmo(PlayState* play) {
    s32 ammo = sAmmo[sGun];
    s32 mag = sSpecs[sGun].mag;
    s32 isLow = ammo <= (mag / 4);
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL39_Overlay(play->state.gfxCtx);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    DrawNumber(play, ammo, 268, 208, 255, isLow ? 70 : 255, isLow ? 50 : 255, 255);
    DrawNumber(play, mag, 288, 208, 190, 170, 110, 200);

    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    if (sGun == GUN_FLAMER) {
        // The gauge of the fuel
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 40, 40, 40, 170);
        gDPFillRectangle(OVERLAY_DISP++, 232, 226, 304, 232);
        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, isLow ? 60 : 140, 30, 255);
        gDPFillRectangle(OVERLAY_DISP++, 304 - ((ammo * 72) / mag), 226, 304, 232);
    }
    // One mark for every bullet
    for (i = 0; (i < mag) && (sGun != GUN_FLAMER); i++) {
        s32 step = (mag > 20) ? 3 : (mag > 10) ? 4 : (mag == 5) ? 8 : 6;
        s32 x = 304 - (step * (mag - i));
        s32 isLeft = i >= (mag - ammo);

        gDPPipeSync(OVERLAY_DISP++);
        if (!isLeft) {
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 40, 40, 40, 150);
        } else if (sGun == GUN_SHOTGUN) {
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 220, 40, 30, 255);
        } else if (sGun == GUN_LAUNCHER) {
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 120, 170, 60, 255);
        } else {
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 190, 60, 255);
        }
        gDPFillRectangle(OVERLAY_DISP++, x, 226, x + step - 1, 232);
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawCrosshair(PlayState* play) {
    s32 isDoor = Vehicle_IsGunner();

    OPEN_DISPS(play->state.gfxCtx);
    if (isDoor || (sIsAiming && (sReload == 0))) {
        s32 gap = isDoor ? (5 + sDoorKick)
                         : (4 + (s32)((sHeat * 4.0f) + (sKick * 5.0f)) + ((sGun == GUN_SHOTGUN) ? 7 : 0));
        s32 pass;

        Gfx_SetupDL39_Overlay(play->state.gfxCtx);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
        // Black edges first, then the crosshair itself
        for (pass = 0; pass < 2; pass++) {
            s32 e = pass ? 0 : 1;

            gDPPipeSync(OVERLAY_DISP++);
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, pass ? 255 : 0, pass ? 255 : 0, pass ? 255 : 0, pass ? 235 : 130);
            gDPFillRectangle(OVERLAY_DISP++, 160 - gap - 5 - e, 120 - e, 160 - gap + e, 121 + e);
            gDPFillRectangle(OVERLAY_DISP++, 161 + gap - e, 120 - e, 166 + gap + e, 121 + e);
            gDPFillRectangle(OVERLAY_DISP++, 160 - e, 120 - gap - 5 - e, 161 + e, 120 - gap + e);
            gDPFillRectangle(OVERLAY_DISP++, 160 - e, 121 + gap - e, 161 + e, 126 + gap + e);
        }
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}

// The three C buttons show the guns. The game doesn't draw an icon for an empty button, so it gets to see three of those.
void Guns_BeforeButtonIcons(PlayState* play) {
    s32 i;

    sIconPlay = NULL;
    if (!sIsActive || (play->pauseCtx.state != PAUSE_STATE_OFF)) {
        return;
    }
    sIconPlay = play;
    for (i = 0; i < QUICK_BUTTONS; i++) {
        sHiddenItems[i] = BUTTON_ITEM_EQUIP(0, EQUIP_SLOT_C_LEFT + i);
        BUTTON_ITEM_EQUIP(0, EQUIP_SLOT_C_LEFT + i) = ITEM_NONE;
    }
}

void Guns_AfterButtonIcons(void) {
    static const s16 sIconX[] = { 227, 249, 271 };
    static const s16 sIconY[] = { 18, 34, 18 };
    PlayState* play = sIconPlay;
    u8* digits;
    s32 i;

    if (play == NULL) {
        return;
    }
    sIconPlay = NULL;
    for (i = 0; i < QUICK_BUTTONS; i++) {
        BUTTON_ITEM_EQUIP(0, EQUIP_SLOT_C_LEFT + i) = sHiddenItems[i];
    }
    digits = play->interfaceCtx.parameterSegment + SEGMENT_OFFSET(gAmmoDigit0Tex);
    DrawAmmo(play); // Here it ends up on top of the map.

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < QUICK_BUTTONS; i++) {
        s32 gun = GunWheel_GetQuick(i);
        s32 alpha = (gun == sNextGun) ? 255 : 120;
        s32 ammo = sAmmo[gun];
        s32 x = sIconX[i];
        s32 y = sIconY[i];

        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, alpha);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPLoadTextureBlock(OVERLAY_DISP++, gGunIcons[gun], G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0,
                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);
        gSPTextureRectangle(OVERLAY_DISP++, x << 2, y << 2, (x + 24) << 2, (y + 24) << 2, G_TX_RENDERTILE, 0, 0, 1360,
                            1360);

        // The ammo in the corner, like for the bow
        gDPPipeSync(OVERLAY_DISP++);
        gDPSetEnvColor(OVERLAY_DISP++, 0, 0, 0, 0);
        gDPSetCombineLERP(OVERLAY_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                          PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
        if (ammo == 0) {
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 70, 50, alpha);
        }
        if (ammo >= 10) {
            OVERLAY_DISP = Gfx_DrawTexRectIA8(OVERLAY_DISP, digits + ((ammo / 10) * 64), 8, 8, x + 1, y + 17, 8, 8,
                                              1 << 10, 1 << 10);
        }
        OVERLAY_DISP =
            Gfx_DrawTexRectIA8(OVERLAY_DISP, digits + ((ammo % 10) * 64), 8, 8, x + 7, y + 17, 8, 8, 1 << 10, 1 << 10);
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}

void Guns_Draw(PlayState* play) {
    if (GET_PLAYER(play) == NULL) {
        return;
    }
    DrawCasings(play);
    GunExec_Draw(play);
    DrawBullets(play);
    Flames_Draw(play);
    if (play->pauseCtx.state == PAUSE_STATE_OFF) {
        if (sIsActive || Vehicle_IsGunner()) {
            DrawCrosshair(play);
        }
        GunWheel_Draw(play, sAmmo);
        Emotes_Draw(play);
    }
}

// ---- Executions ----

void Guns_SetScene(const GunScene* scene) {
    if (scene == NULL) {
        if (sIsPlaying) {
            sIsPlaying = false;
            sIsActive = sIsOut; // Otherwise it would be gone for a moment.
        }
        return;
    }
    sIsPlaying = true;
    sScene = *scene;
    sGun = scene->gun;
    sPump = scene->pump;
    sReload = 0;
    Math_StepToF(&sDrum, 0.0f, 0.25f);
}

static Vec3f GetSceneMuzzle(void) {
    Vec3f local = { 0.0f, 0.0f, 0.0f };
    Vec3f muzzle;

    local.y = GunPose_GetMuzzle(sGun, true) * sPlace.scale;
    local.z = GunPose_GetMuzzle(sGun, false) * sPlace.scale;
    Matrix_Push();
    Matrix_Put(&sGunMtx);
    Matrix_MultVec3f(&local, &muzzle);
    Matrix_Pop();
    return muzzle;
}

// The gun itself, whoever holds it
static void ShowShot(PlayState* play, const Vec3f* from, f32 near) {
    const GunSpec* spec = &sSpecs[sGun];
    Vec3f muzzle;

    PlaceSceneGun(from);
    muzzle = GetSceneMuzzle();
    sFlash = 2;
    PlaySound(spec->sound, spec->volume * near);
    if (sGun == GUN_AK) {
        EjectCasing(play, false);
    } else if ((sGun == GUN_REVOLVER) || (sGun == GUN_LAUNCHER)) {
        static Color_RGBA8 sPrim = { 190, 190, 190, 130 };
        static Color_RGBA8 sEnv = { 120, 120, 120, 130 };
        Vec3f accel = { 0.0f, 0.15f, 0.0f };
        s32 i;

        sDrum += 1.0f;
        for (i = 0; i < 3; i++) {
            Vec3f at = Along(&muzzle, &sScene.z, 4.0f + (i * 5.0f));
            Vec3f away = Along(&accel, &sScene.z, 3.0f - i);

            func_800B0EB0(play, &at, &away, &accel, &sPrim, &sEnv, 50 + (i * 12), 14, 14);
        }
    }
    if (sLight == NULL) {
        sLight = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
    }
    Lights_PointNoGlowSetInfo(&sLightInfo, muzzle.x, muzzle.y + 8.0f, muzzle.z, 255, 200, 110, 220 * spec->flash);
    sLightTimer = 2;
}

void Guns_PlayShot(PlayState* play, Player* player) {
    const GunSpec* spec = &sSpecs[sGun];

    ShowShot(play, &player->actor.world.pos, 1.0f);
    sAmmo[sGun] = MAX(sAmmo[sGun] - 1, 0);
    sHasFired = true;
    ModCamera_Shake(play, (s32)(spec->shake * 0.35f), (s32)(spec->shake * 0.25f), 100, (sGun == GUN_AK) ? 3 : 7);
    Rumble_Request(0.0f, spec->rumble, 5, 40);
}

Vec3f Guns_GetMuzzle(PlayState* play) {
    PlaceSceneGun(&GET_PLAYER(play)->actor.world.pos);
    return GetSceneMuzzle();
}

void Guns_PlayPump(PlayState* play) {
    PlaySound(GUN_SOUND_PUMP, 1.9f);
    EjectCasing(play, true);
}

void Guns_PlayFlame(PlayState* play, s32 frame) {
    static const Vec3f sStill = { 0.0f, 0.0f, 0.0f };
    Vec3f muzzle;
    Vec3f dir = sScene.z;

    PlaceSceneGun(&GET_PLAYER(play)->actor.world.pos);
    muzzle = GetSceneMuzzle();
    dir.y -= 0.22f; // At the belly
    Normalize(&dir);
    Flames_Shoot(&muzzle, &dir, &sStill);
    if (Link_CanSend()) {
        SendRay(LINK_FIRE, &muzzle, &dir);
    }
    if (frame == 0) {
        PlaySound(GUN_SOUND_WHOOMP, 1.9f);
        PlaySound(GUN_SOUND_FLAME, 1.75f);
    }
    if (frame & 1) {
        sAmmo[GUN_FLAMER] = MAX(sAmmo[GUN_FLAMER] - 1, 0);
    }
    sIsSceneBurning = true;
    sFlameFade = 8;
    sHasFired = true;
}

void Guns_PuffSmoke(PlayState* play, f32 blow) {
    static Color_RGBA8 sPrim = { 200, 200, 200, 110 };
    static Color_RGBA8 sEnv = { 130, 130, 130, 110 };
    Player* player = GET_PLAYER(play);
    Vec3f accel = { 0.0f, 0.03f, 0.0f };
    Vec3f away;
    Vec3f muzzle;

    PlaceSceneGun(&player->actor.world.pos);
    muzzle = GetSceneMuzzle();
    away.x = (Math_SinS(player->actor.shape.rot.y) * blow) + Rand_CenteredFloat(0.3f);
    away.y = (blow > 0.0f) ? 0.2f : 0.9f;
    away.z = (Math_CosS(player->actor.shape.rot.y) * blow) + Rand_CenteredFloat(0.3f);
    func_800B0EB0(play, &muzzle, &away, &accel, &sPrim, &sEnv, 16, 9, 12);
}

void Guns_HitFloor(PlayState* play, Vec3f* pos) {
    static Vec3f sZero;
    Vec3f up = { 0.0f, 1.0f, 0.0f };
    Vec3f rise = { 0.0f, 0.6f, 0.0f };
    Vec3f at = *pos;

    at.y += 1.0f;
    AddSparks(&at, &up, 6, 7.0f);
    func_800B1210(play, &at, &rise, &sZero, 80, 14);
}

void Guns_Explode(PlayState* play, Player* player, Vec3f* pos) {
    Explode(play, player, pos);
}

// With its nose inside, so this is the back of it.
void Guns_DrawStuckGrenade(PlayState* play, const Vec3f* pos, const Vec3f* dir, s32 isLit) {
    Vec3f at = *pos;

    Matrix_Push();
    Vehicle_SetupModels(play, &at);
    Matrix_Translate(at.x, at.y, at.z, MTXMODE_NEW);
    Matrix_RotateYS(Math_Atan2S_XY(-dir->z, -dir->x), MTXMODE_APPLY);
    Matrix_RotateXS(Math_Atan2S_XY(sqrtf(SQ(dir->x) + SQ(dir->z)), dir->y), MTXMODE_APPLY);
    Matrix_Scale(3.4f, 3.4f, 3.0f, MTXMODE_APPLY);
    Vehicle_DrawModel(play->state.gfxCtx, grenade_big_dl);
    OPEN_DISPS(play->state.gfxCtx);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(play->state.gfxCtx);
    Matrix_Pop();
    if (isLit && (sBlinkCount < GUN_EXEC_SLOTS)) {
        sBlinks[sBlinkCount++] = Along(&at, dir, 5.5f);
    }
}

// ---- Playing together ----

void Guns_SeeScene(PlayState* play, s32 peer, const GunScene* scene, const Vec3f* pos, s32 isShot) {
    s32 lastPeer = gLinkPeer;
    f32 near;

    gLinkPeer = peer;
    Guns_SwapFriend();
    if (scene == NULL) {
        sIsPlaying = false;
    } else {
        Guns_SetScene(scene);
        if (isShot) {
            near = CLAMP(1.1f - (Math_Vec3f_DistXYZ((Vec3f*)pos, &GET_PLAYER(play)->actor.world.pos) / 1700.0f), 0.12f, 1.0f);
            ShowShot(play, pos, near);
        }
    }
    Guns_SwapFriend();
    gLinkPeer = lastPeer;
}

#define SWAP_HANDS(name)                             \
    {                                          \
        static __typeof__(name) sTemp;         \
                                               \
        sTemp = name;                          \
        name = sTheirHands.name;               \
        sTheirHands.name = sTemp;              \
    }

void Guns_SwapFriend(void) {
    s32 i;

    SWAP_HANDS(sIsActive);
    SWAP_HANDS(sIsAiming);
    SWAP_HANDS(sGun);
    SWAP_HANDS(sAimYaw);
    SWAP_HANDS(sAimPitch);
    SWAP_HANDS(sLastAimYaw);
    SWAP_HANDS(sTurn);
    SWAP_HANDS(sReload);
    SWAP_HANDS(sSwap);
    SWAP_HANDS(sFlash);
    SWAP_HANDS(sWasEmpty);
    SWAP_HANDS(sAim);
    SWAP_HANDS(sPump);
    SWAP_HANDS(sDrum);
    SWAP_HANDS(sPlace);
    SWAP_HANDS(sGunMtx);
    SWAP_HANDS(sHasGunMtx);
    SWAP_HANDS(sGunFrame);
    SWAP_HANDS(sLook);
    SWAP_HANDS(sIsPlaying);
    SWAP_HANDS(sScene);
    for (i = 0; i < RECOIL_MAX; i++) {
        SWAP_HANDS(sRecoil[i]);
    }
}

void Guns_Describe(void) {
    u32 words[7];

    if (!sIsActive) {
        return;
    }
    words[0] = ((u32)sGun << 24) | (sIsAiming ? 1 : 0) | (sWasEmpty ? 2 : 0);
    words[1] = LINK_PACK(sAimYaw, sAimPitch);
    words[2] = LINK_PACK(sTurn, (s16)(sAim * 1000.0f));
    words[3] = LINK_PACK(sReload, sSwap);
    words[4] = LINK_PACK((s16)(sPump * 1000.0f), (s16)(sDrum * 1000.0f));
    words[5] = LINK_PACK((s16)(sRecoil[RECOIL_BACK] * 4000.0f), (s16)(sRecoil[RECOIL_RISE] * 8000.0f));
    words[6] = LINK_PACK((s16)(sRecoil[RECOIL_LEAN] * 8000.0f), (s16)(sRecoil[RECOIL_PUSH] * 8000.0f));
    Link_AddShow(SHOW_GUN, 0, words, sizeof(words));
}

void Guns_Unsee(void) {
    sTheirHands.sIsActive = false;
    DECR(sTheirHands.sFlash);
}

void Guns_See(u32* words, s32 size) {
    s32 gun = words[0] >> 24;

    if ((size != 7) || (gun >= GUN_MAX)) {
        return;
    }
    sTheirHands.sIsActive = true;
    sTheirHands.sGun = gun;
    sTheirHands.sIsAiming = words[0] & 1;
    sTheirHands.sWasEmpty = (words[0] & 2) != 0;
    sTheirHands.sAimYaw = LINK_HIGH(words[1]);
    sTheirHands.sAimPitch = LINK_LOW(words[1]);
    sTheirHands.sTurn = LINK_HIGH(words[2]);
    sTheirHands.sAim = LINK_LOW(words[2]) / 1000.0f;
    sTheirHands.sReload = LINK_HIGH(words[3]);
    sTheirHands.sSwap = LINK_LOW(words[3]);
    sTheirHands.sPump = LINK_HIGH(words[4]) / 1000.0f;
    sTheirHands.sDrum = LINK_LOW(words[4]) / 1000.0f;
    sTheirHands.sRecoil[RECOIL_BACK] = LINK_HIGH(words[5]) / 4000.0f;
    sTheirHands.sRecoil[RECOIL_RISE] = LINK_LOW(words[5]) / 8000.0f;
    sTheirHands.sRecoil[RECOIL_LEAN] = LINK_HIGH(words[6]) / 8000.0f;
    sTheirHands.sRecoil[RECOIL_PUSH] = LINK_LOW(words[6]) / 8000.0f;
}

// What the other one fires, seen from here
void Guns_OnLink(PlayState* play, LinkEvent event, u32* words, s32 size) {
    static Vec3f sZero;
    Player* player = GET_PLAYER(play);
    Vec3f pos;
    Vec3f dir;
    f32 near;

    if (event == LINK_SHOT) {
        s32 gun = words[0];

        if ((size != 7) || (gun >= GUN_MAX) || (gun < 0) || (gun == GUN_LAUNCHER)) {
            return;
        }
        pos.x = Link_Float(words[1]);
        pos.y = Link_Float(words[2]);
        pos.z = Link_Float(words[3]);
        AddBullets(&pos, LINK_HIGH(words[4]), LINK_LOW(words[4]), CLAMP(Link_Float(words[5]), 0.0f, 8000.0f), gun, words[6]);
        near = CLAMP(1.1f - (Math_Vec3f_DistXYZ(&pos, &player->actor.world.pos) / 1700.0f), 0.12f, 1.0f);
        PlaySound(sSpecs[gun].sound, sSpecs[gun].volume * near);
        if (Vehicle_IsFriendGunner(gLinkPeer)) {
            ShowDoorFlash(gLinkPeer, &pos, LINK_HIGH(words[4]), LINK_LOW(words[4]));
        } else {
            sTheirHands.sFlash = 2;
        }
        return;
    }
    pos.x = Link_Float(words[0]);
    pos.y = Link_Float(words[1]);
    pos.z = Link_Float(words[2]);
    if (event == LINK_BLAST) {
        ShowBlast(play, player, &pos);
        return;
    }
    if (size != 6) {
        return;
    }
    dir.x = Link_Float(words[3]);
    dir.y = Link_Float(words[4]);
    dir.z = Link_Float(words[5]);
    near = CLAMP(1.1f - (Math_Vec3f_DistXYZ(&pos, &player->actor.world.pos) / 1700.0f), 0.12f, 1.0f);
    if (event == LINK_GRENADE) {
        ThrowGrenade(&pos, &dir);
        PlaySound(GUN_SOUND_LAUNCHER, sSpecs[GUN_LAUNCHER].volume * near);
        sTheirHands.sFlash = 2;
    } else {
        Flames_Shoot(&pos, &dir, &sZero);
        if ((play->gameplayFrames % 18) == 2) {
            PlaySound(GUN_SOUND_FLAME, 1.75f * near);
        }
    }
}
