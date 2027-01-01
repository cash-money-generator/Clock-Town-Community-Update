#include "base.h"
#include "guns.h"
#include "gun_wheel.h"
#include "link.h"
#include "tracks.h"
#include "carve.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"
#include "recompconfig.h"
#include "vehicle_engine.h"
#include "vehicle_lights.h"
#include "vehicle_look.h"
#include "vehicle_models.h"
#include "vehicle_physics.h"
#include "vehicle_pose.h"
#include "vehicle_ragdoll.h"
#include "vehicle_sound.h"

RECOMP_IMPORT("*", s32 recomp_get_analog_cam_enabled(void));
RECOMP_IMPORT("*", void recomp_get_analog_inverted_axes(s32* x, s32* y));

// A supercar and a small Honda Grom, which can be called with a song of their own. How they drive is in vehicle_physics.c.
//
// The vehicle isn't an actor, so it works in every area. While driving, the player's own update function is paused and
// the player is placed in the seat.

typedef enum {
    VEHICLE_CAR,
    VEHICLE_BIKE,
    VEHICLE_COUNT, // Of those that can be called
    VEHICLE_HELI = VEHICLE_COUNT, // Only taken from the army
    VEHICLE_TYPES,
} VehicleType;

typedef struct {
    f32 bodyFront; // Where the collision spheres are
    f32 bodyRear;
    f32 bodyRadius;
    f32 wallHeight; // Walls lower than this don't stop it
    f32 sideDist;   // Where the player gets off
    f32 cameraDist;
    f32 cameraHeight;
    f32 lookHeight;
    Vec3f seat;
} VehicleSpec;

static VehicleSpec sSpecs[VEHICLE_TYPES] = {
    { 46.0f, -46.0f, 30.0f, 26.0f, 58.0f, 185.0f, 72.0f, 42.0f, { 14.2f, 17.0f, -5.0f } },
    { 17.0f, -17.0f, 11.0f, 22.0f, 24.0f, 122.0f, 56.0f, 36.0f, { 0.0f, 25.5f, -7.0f } },
    { 58.0f, -58.0f, 38.0f, 40.0f, 66.0f, 300.0f, 122.0f, 56.0f, { 0.0f, 15.2f, 46.0f } },
};

#define HELI_HEALTH 14
#define MAX_ROCKETS 14
#define ROCKET_FRAMES 5       // Between two rockets
#define ROCKET_REFILL_FRAMES 9 // For each new one
#define MAX_BLASTS 6
#define HELI_HEIGHT 96.0f
#define HELI_LOW 60.0f // Below this height the ground counts, for example for loading zones

typedef struct {
    s32 exists;
    s32 type;
    s16 sceneId;
    VehicleBody body;
    Vec3f pos; // Below the center of mass, where the ground is when the wheels are down
    s16 yaw;
    f32 frontSpin;
    f32 rearSpin;
    s32 braking;
    s32 onGround;
    s32 crashed; // The rider is about to fall off
    CollisionPoly* floorPoly;
    s32 floorBgId;
    f32 floorY;

    // Helicopter
    s16 pitch; // Positive is nose down
    s16 roll;  // Positive is to the right
    f32 yawSpeed;
    f32 rotor; // 0 to 1, how fast it turns
    f32 rotorAngle;
    Vec3f safePos; // Where it last stood on something
} Vehicle;

typedef struct {
    Vec3f pos;
    u32 frame;
} VehicleBlast;

static Vehicle sVehicle;
static s32 sNextType = VEHICLE_CAR;
static s32 sDriving;
static s32 sLeaving; // Drives on by itself while the area changes
static s32 sPendingCall;
static s32 sContinueDriving; // Get back in after the area has changed
static s32 sContinueTimer;
static f32 sContinueSpeed;
static s32 sArriving; // Rolls in by itself until the player does something, or it's clear of the entrance
static s32 sSaveArrival; // The spot to return to after a fall still has to be set
static s32 sArriveTime;
static Vec3f sArriveFrom;
static s16 sArriveYaw;
static s32 sOnEntrance; // Still on the ground that leads back to the last area
static s32 sEntranceShot; // Above 0 while the game may still show its own shot of someone walking in
static s32 sSoundFade; // 0 to 10
static VehicleEngine sEngine;
static s32 sLeaveTime;
static f32 sFeet; // 0 to 1, down from the pegs
static f32 sStand; // 0 to 1, how far the motorcycle's side stand is folded up
static f32 sSquat; // How far the springs give way while a short rider leans on one foot
static s32 sFootDown; // The one that touched the ground last: 0 for left and 1 for right
static f32 sCameraYaw;
static f32 sCameraY;
static VehicleLook sLook;
static Vec3f sCrashVelocity; // Before the wall stopped it
static Ragdoll sRagdoll;
static s32 sIsRagdoll;
static s32 sRagdollHitTimer;
static s16 sCrashTimer;
static s16 sHeliHealth;
static u8 sHeliIsArmy; // The kind that was taken last. Only those of the army have rockets.
static s16 sRockets;
static s16 sRocketWait;
static s16 sRocketRefill;
static u8 sIsThrown; // Tumbles because of an explosion: 1, or 2 if that was the player's
static VehicleBlast sBlasts[MAX_BLASTS];
static s32 sNextBlast;
static s32 sIsBailingOut; // Jumps out instead of being thrown out
static ActorFunc sPlayerUpdate;
static ActorFunc sPlayerDraw;
static f32 sPegStand; // 0 to 1, how far the rider stands up on the pegs
static u8 sIsTheirs; // The other player's one is being drawn.

// While riding along with another player, sVehicle is a copy of theirs, sDriving is also set, and our own one waits here.
static s32 sRide; // Whose it is, plus 1
static s32 sIsDrawingShooter;
static s32 sDoor; // Behind the gun in one of a helicopter's doors: DOOR_LEFT or DOOR_RIGHT
static s32 sContinueDoor;
static f32 sDoorYaw; // Where he aims, which stays the same while the helicopter turns
static f32 sDoorPitch;
static DoorGun sDoorGun; // The same, as seen from the door
static s16 sDoorWait;
static Vehicle sParked;
static s32 sContinueRide; // Get back in after the area has changed
static s32 sRideTimer;
static s32 sHasDriver; // The owner can get out first, and then his vehicle just stands there with the passenger in it.
static s32 sRideAge;   // How long ago we heard about it, while he is in this area
static u8 sIsPassenger; // The one being drawn is a passenger.
static u8 sDrawnDoor;
static DoorGun sDrawnGun;
static f32 sGas;

typedef struct {
    Vehicle vehicle;
    s32 driving;
    s32 isRagdoll;
    s32 isArmy;
    f32 feet;
    f32 stand;
    f32 squat;
    f32 pegStand;
    f32 gas;
    s32 riding;  // Along with this player, plus 1. From RIDE_DOOR on it's which door, and then the feet and pegStand
                 // are where the gun points.
    s32 leaving; // Where to, plus 1
} VehicleState;

#define RIDE_DRIVER(riding) ((riding) & 0xF)
#define RIDE_DOOR(riding) (((riding) >> 4) & 3)
#define DOOR_LEFT 1
#define DOOR_RIGHT 2
#define DOOR_SIDE(door) (((door) == DOOR_LEFT) ? 1 : -1) // Of the helicopter, positive is left
#define DOOR_YAW_MAX 0x3000 // The body of the helicopter is in the way further on.
#define DOOR_PITCH_UP -0x1400
#define DOOR_PITCH_DOWN 0x2C00
#define HELI_JUMP 45.0f // Getting out above this height is a jump.

static VehicleState sAllTheirs[LINK_PEERS];
#define sTheirs sAllTheirs[gLinkPeer]
// What we heard last about the one we sit in. It waits for our own update, or else the vehicle would already be drawn
// further on than the seat and the camera.
static VehicleState sNextRide;
static s32 sHasNextRide;
static ColliderCylinder sAttack;

static ColliderCylinderInit sAttackInit = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER, AC_NONE, OC1_NONE, OC2_NONE, COLSHAPE_CYLINDER },
    {
        ELEM_MATERIAL_UNK0,
        { DMG_GORON_SPIKES, 0x00, 0x01 },
        { 0x00000000, 0x00, 0x00 },
        ATELEM_ON | ATELEM_SFX_NONE,
        ACELEM_NONE,
        OCELEM_NONE,
    },
    { 40, 50, 0, { 0, 0, 0 } },
};

extern PlayerAnimationHeader gPlayerAnim_link_uma_wait_1;
extern PlayerAnimationHeader gPlayerAnim_link_uma_anim_fastrun;
extern Gfx gCircleShadowDL[];
extern Gfx* gPlayerLeftHandClosedDLs[];
extern Gfx* gPlayerRightHandClosedDLs[];

// These belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);
s32 Player_SetAction(PlayState* play, Player* player, PlayerActionFunc actionFunc, s32 arg3);
void Player_Action_23(Player* player, PlayState* play); // Getting up
void Player_AnimSfx_PlayVoice(Player* player, u16 sfxId);
extern PlayerAnimationHeader gPlayerAnim_link_normal_front_down_wake; // From his back
extern PlayerAnimationHeader gPlayerAnim_link_normal_back_down_wake;  // From his face
void Player_InitItemAction(PlayState* play, Player* player, PlayerItemAction itemAction);
s32 func_801226E0(PlayState* play, s32 arg1); // Remembers where to come back to after falling
void func_800E0348(Camera* camera);            // Skips the camera's own arrival movement
bool func_8082DA90(PlayState* play);           // Whether the picture is fading in or out
s32 Player_HandleExitsAndVoids(PlayState* play, Player* player, CollisionPoly* poly, s32 bgId);

static void Vehicle_PlayerUpdate(Actor* thisx, PlayState* play);
static void Ragdoll_PlayerUpdate(Actor* thisx, PlayState* play);
static void PlaceRagdoll(Player* player);
static void UpdateLook(f32 basePitch);

static s32 IsEnabled(void) {
    return GET_SETTING(u32, "vehicles") == 0;
}

s32 Vehicle_IsEnabled(void) {
    return IsEnabled();
}

s32 Vehicle_IsDriving(void) {
    return sDriving || sIsRagdoll;
}

s32 Vehicle_IsPassenger(void) {
    return sRide != 0;
}

s32 Vehicle_IsGunner(void) {
    return sDriving && (sRide != 0) && (sDoor != 0);
}

static s32 IsHeli(void);

s32 Vehicle_IsShooter(void) {
    return sDriving && (sRide != 0) && (sDoor == 0) && !sLeaving && !sIsRagdoll && !IsHeli();
}

Player* Vehicle_GetShootersDriver(void) {
    return (Vehicle_IsShooter() && sHasDriver) ? Link_GetFriend(sRide - 1) : NULL;
}

void Vehicle_GetVelocity(Vec3f* velocity) {
    *velocity = sVehicle.body.velocity;
}

// While he sits
void Vehicle_GetShoulder(Player* player, Vec3f* pos) {
    f32 height = ((sVehicle.type == VEHICLE_BIKE) ? 47.0f : 34.0f) + ((player->transformation == PLAYER_FORM_HUMAN) ? 0.0f : 9.0f);
    Vec3f* up = &sVehicle.body.up;

    pos->x = player->actor.world.pos.x + (up->x * height);
    pos->y = player->actor.world.pos.y + (up->y * height);
    pos->z = player->actor.world.pos.z + (up->z * height);
}

f32 Vehicle_GetCameraLift(void) {
    return (sVehicle.type == VEHICLE_BIKE) ? 4.0f : 22.0f;
}

s32 Vehicle_IsDrawingShooter(void) {
    return sIsDrawingShooter;
}

s32 Vehicle_IsFriendGunner(s32 peer) {
    return RIDE_DOOR(sAllTheirs[peer].riding) != 0;
}

// The one that our own player is in
static s32 IsOurs(void) {
    return (sRide != 0) ? (sIsTheirs && (gLinkPeer == (sRide - 1))) : !sIsTheirs;
}

s32 Vehicle_IsTogether(s32 peer) {
    s32 us = Link_GetUs();

    if (sRide != 0) {
        return (sRide == (peer + 1)) || (RIDE_DRIVER(sAllTheirs[peer].riding) == sRide);
    }
    return sDriving && (RIDE_DRIVER(sAllTheirs[peer].riding) == (us + 1));
}

s32 Vehicle_IsAttack(Collider* attack) {
    return attack == &sAttack.base;
}

f32 Vehicle_GetSpeed(void) {
    return sqrtf(SQ(sVehicle.body.velocity.x) + SQ(sVehicle.body.velocity.z));
}

s16 Vehicle_GetMoveYaw(void) {
    return Math_Atan2S_XY(sVehicle.body.velocity.z, sVehicle.body.velocity.x);
}

static s32 IsHeli(void) {
    return sVehicle.type == VEHICLE_HELI;
}

s32 Vehicle_IsFlying(void) {
    return Vehicle_IsDriving() && IsHeli();
}

static f32 GetHeight(void) {
    return sVehicle.pos.y - sVehicle.floorY;
}

static s32 IsHere(PlayState* play) {
    return sVehicle.exists && (sVehicle.sceneId == play->sceneId);
}

// On foot, in control and not in the middle of something
s32 IsPlayerReady(PlayState* play, Player* player) {
    u32 busy = PLAYER_STATE1_1 | PLAYER_STATE1_20 | PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_200 |
               PLAYER_STATE1_400 | PLAYER_STATE1_CARRYING_ACTOR | PLAYER_STATE1_2000 | PLAYER_STATE1_4000 |
               PLAYER_STATE1_40000 | PLAYER_STATE1_80000 | PLAYER_STATE1_200000 | PLAYER_STATE1_800000 |
               PLAYER_STATE1_8000000 | PLAYER_STATE1_20000000 | PLAYER_STATE1_80000000;

    return !sDriving && !Execution_IsActive() && !Feral_IsActive() && !Vest_IsActive() && (player->actor.init == NULL) && (play->csCtx.state == CS_STATE_IDLE) &&
           (CutsceneManager_GetCurrentCsId() == CS_ID_NONE) && !IsTextOpen(play) &&
           (play->transitionTrigger == TRANS_TRIGGER_OFF) && (play->transitionMode == TRANS_MODE_OFF) &&
           !Player_InCsMode(play) && (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && (player->heldActor == NULL) &&
           (player->rideActor == NULL) && !(player->stateFlags1 & busy) && !(player->stateFlags3 & PLAYER_STATE3_1000) &&
           (gSaveContext.save.saveInfo.playerData.health > 0);
}

static f32 GetFloor(PlayState* play, Actor* actor, f32 x, f32 y, f32 z, CollisionPoly** poly, s32* bgId) {
    Vec3f pos;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return BgCheck_EntityRaycastFloor5(&play->colCtx, poly, bgId, actor, &pos);
}

static void SpawnVehicle(PlayState* play, Player* player, s32 type, Vec3f* pos, s16 yaw) {
    CollisionPoly* poly = NULL;
    s32 bgId = BGCHECK_SCENE;

    bzero(&sVehicle, sizeof(sVehicle));
    sIsThrown = false;
    sVehicle.exists = true;
    sVehicle.type = type;
    sVehicle.sceneId = play->sceneId;
    sVehicle.pos = *pos;
    sVehicle.yaw = yaw;
    sVehicle.floorY = GetFloor(play, &player->actor, pos->x, pos->y + 30.0f, pos->z, &poly, &bgId);
    if (sVehicle.floorY <= BGCHECK_Y_MIN) {
        sVehicle.floorY = pos->y;
    }
    sVehicle.pos.y = sVehicle.floorY;
    sVehicle.safePos = (poly != NULL) ? sVehicle.pos : player->actor.world.pos;
    sVehicle.floorPoly = poly;
    sVehicle.floorBgId = bgId;
    sVehicle.onGround = true;
    VehiclePhysics_Place(&sVehicle.body, &sVehicle.pos, BINANG_TO_RAD(yaw));
    if (type == VEHICLE_HELI) {
        sVehicle.rotor = 1.0f;
    } else {
        sNextType = (type + 1) % VEHICLE_COUNT;
    }
}

// Every call brings the other vehicle.
static void Summon(PlayState* play, Player* player) {
    VehicleSpec* spec = &sSpecs[sNextType];
    f32 dist = spec->bodyRadius + 40.0f;
    Vec3f from = player->actor.world.pos;
    Vec3f best = from;
    Vec3f burst;
    s32 i;

    from.y += 25.0f;
    for (i = 0; i < 8; i++) {
        s16 angle = player->actor.shape.rot.y + 0x2000 + (i * 0x2000);
        CollisionPoly* poly;
        Vec3f to;
        Vec3f hit;
        f32 floorY;
        s32 bgId;

        // Room for the whole body on that side
        to.x = from.x + (Math_SinS(angle) * (dist + spec->bodyRadius));
        to.y = from.y;
        to.z = from.z + (Math_CosS(angle) * (dist + spec->bodyRadius));
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
            continue;
        }
        to.x = from.x + (Math_SinS(angle) * dist);
        to.z = from.z + (Math_CosS(angle) * dist);
        floorY = GetFloor(play, &player->actor, to.x, to.y, to.z, &poly, &bgId);
        if (fabsf(floorY - player->actor.world.pos.y) > 20.0f) {
            continue;
        }
        best = to;
        best.y = floorY;
        break;
    }

    SpawnVehicle(play, player, sNextType, &best, player->actor.shape.rot.y);
    burst = sVehicle.pos;
    burst.y += 5.0f;
    Actor_SpawnFloorDustRing(play, &player->actor, &burst, 30.0f, 12, 4.0f, 200, 20, true);
    Actor_PlaySfx(&player->actor, NA_SE_EV_HORSE_SLIP);
}

// Where the helicopter's axes are, for everything that is also used for the other vehicles
static void PlaceHeliBody(void) {
    static Vec3f sAxes[4] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    VehicleBody* body = &sVehicle.body;
    Vec3f axes[4];
    s32 i;

    Matrix_Push();
    Army_SetHelicopterMatrix(&sVehicle.pos, sVehicle.yaw, sVehicle.pitch, sVehicle.roll);
    for (i = 0; i < 4; i++) {
        Matrix_MultVec3f(&sAxes[i], &axes[i]);
    }
    Matrix_Pop();
    body->pos = axes[0];
    Math_Vec3f_Diff(&axes[1], &axes[0], &body->left);
    Math_Vec3f_Diff(&axes[2], &axes[0], &body->up);
    Math_Vec3f_Diff(&axes[3], &axes[0], &body->forward);
}

static void StartDriving(PlayState* play, Player* player, s32 isArriving) {
    // Pick it up first if it fell over.
    if (sVehicle.body.riderless || (sVehicle.body.up.y < 0.7f)) {
        VehiclePhysics_Place(&sVehicle.body, &sVehicle.pos, BINANG_TO_RAD(sVehicle.yaw));
    }
    sVehicle.crashed = false;
    sIsThrown = false;

    sDriving = true;
    sLeaving = false;
    sLeaveTime = 0;
    sFeet = 0.0f;
    sSquat = 0.0f;
    sArriving = false;
    sSaveArrival = false;
    sOnEntrance = false;
    sEntranceShot = 0;
    sSoundFade = 10;
    sArriveTime = 1000;
    if (!isArriving) {
        VehicleEngine_Reset(&sEngine);
    }
    sPlayerUpdate = player->actor.update;
    player->actor.update = Vehicle_PlayerUpdate;

    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Stop attacking
    Player_InitItemAction(play, player, PLAYER_IA_NONE);
    player->heldItemId = ITEM_FE;
    Player_SetModelGroup(player, PLAYER_MODELGROUP_DEFAULT);

    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    if (sVehicle.type == VEHICLE_BIKE) {
        // Leaning forwards, holding still
        PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_link_uma_anim_fastrun, 0.0f, 0.0f, 1.0f,
                               ANIMMODE_LOOP, 0.0f);
    } else {
        PlayerAnimation_PlayLoop(play, &player->skelAnime, &gPlayerAnim_link_uma_wait_1);
    }

    Collider_InitAndSetCylinder(play, &sAttack, &player->actor, &sAttackInit);
    sCameraYaw = sVehicle.yaw;
    sCameraY = sVehicle.pos.y;
    VehicleLook_Reset(&sLook);
    if (!isArriving) {
        ModCamera_Start(play);
        Actor_PlaySfx(&player->actor, NA_SE_EV_IRON_DOOR_CLOSE);
    }
}

static void StopDriving(PlayState* play, Player* player) {
    VehicleSpec* spec = &sSpecs[sVehicle.type];
    Vec3f from;
    Vec3f best;
    s32 side = (sRide == 0) ? 1 : (sDoor != 0) ? DOOR_SIDE(sDoor) : -1;
    s32 i;

    if (IsHeli() && (GetHeight() > HELI_LOW) && (sVehicle.floorPoly != NULL)) {
        // Something in the story starts while flying, so put it on the ground.
        sVehicle.pos.y = sVehicle.floorY;
        sVehicle.body.velocity.x = sVehicle.body.velocity.y = sVehicle.body.velocity.z = 0.0f;
        sVehicle.pitch = sVehicle.roll = 0;
        PlaceHeliBody();
    }
    from = sVehicle.pos;
    best = sVehicle.pos;

    // Step out on the left, or else on the right. Passengers do it the other way around.
    from.y += 25.0f;
    for (i = 0; i < 2; i++, side = -side) {
        CollisionPoly* poly;
        Vec3f to;
        Vec3f hit;
        f32 floorY;
        s32 bgId;

        to.x = from.x + (Math_CosS(sVehicle.yaw) * side * (spec->sideDist + 12.0f));
        to.y = from.y;
        to.z = from.z - (Math_SinS(sVehicle.yaw) * side * (spec->sideDist + 12.0f));
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
            continue;
        }
        to.x = from.x + (Math_CosS(sVehicle.yaw) * side * spec->sideDist);
        to.z = from.z - (Math_SinS(sVehicle.yaw) * side * spec->sideDist);
        floorY = GetFloor(play, &player->actor, to.x, to.y, to.z, &poly, &bgId);
        if (fabsf(floorY - (IsHeli() ? sVehicle.floorY : sVehicle.pos.y)) < 30.0f) {
            best = to;
            best.y = floorY;
            break;
        }
    }

    sDriving = false;
    sLeaving = false;
    VehicleSound_StopEngine();
    player->actor.update = sPlayerUpdate;
    player->actor.world.pos = best;
    player->actor.prevPos = best;
    player->actor.home.pos = best;
    player->actor.shape.rot.x = player->actor.shape.rot.z = 0;
    player->actor.shape.rot.y = player->actor.world.rot.y = sVehicle.yaw;
    player->actor.shape.yOffset = 0.0f;
    player->actor.speed = 0.0f;
    player->speedXZ = 0.0f;
    player->fallStartHeight = best.y;
    func_8085B384(player, play); // Stand idle
    ModCamera_End(play);
}

static f32 GetSpinAngle(f32 angle, f32 dist, f32 radius) {
    angle += (dist / radius) * (0x8000 / M_PI);
    while (angle > 65536.0f) {
        angle -= 65536.0f;
    }
    while (angle < 0.0f) {
        angle += 65536.0f;
    }
    return angle;
}

typedef struct {
    PlayState* play;
    Actor* actor;
} GroundArg;

static s32 GetGround(void* arg, Vec3f* from, VehicleGround* ground) {
    GroundArg* groundArg = arg;
    CollisionPoly* poly = NULL;
    s32 bgId;

    ground->y = GetFloor(groundArg->play, groundArg->actor, from->x, from->y, from->z, &poly, &bgId);
    if ((ground->y <= BGCHECK_Y_MIN) || (poly == NULL)) {
        return false;
    }
    ground->normal.x = COLPOLY_GET_NORMAL(poly->normal.x);
    ground->normal.y = COLPOLY_GET_NORMAL(poly->normal.y);
    ground->normal.z = COLPOLY_GET_NORMAL(poly->normal.z);
    return true;
}

// How hard a wall has to be hit, straight into it, to throw the rider out. Scraping along a wall doesn't count.
static void CheckCrash(f32 into, Vec3f* velocity) {
    if ((into > ((sVehicle.type == VEHICLE_BIKE) ? 10.0f : 26.0f)) && !sVehicle.crashed) {
        sVehicle.crashed = true;
        sCrashVelocity = *velocity;
    }
}

static void Bump(Actor* sfxActor, f32 offset, f32 nx, f32 nz) {
    VehicleBody* body = &sVehicle.body;
    f32 into = (body->velocity.x * nx) + (body->velocity.z * nz);
    f32 lift;
    f32 bounce = (sVehicle.type == VEHICLE_BIKE) ? 1.05f : 1.3f;

    if (into >= 0.0f) {
        return;
    }
    CheckCrash(-into, &body->velocity);
    // Bounce back a little and turn, depending on which end was hit. Scraping along a wall costs little speed.
    body->velocity.x -= nx * into * bounce;
    body->velocity.z -= nz * into * bounce;
    body->velocity.x *= 0.985f;
    body->velocity.z *= 0.985f;
    body->spin.y += ((body->forward.z * nx) - (body->forward.x * nz)) * offset * -into * 0.00009f;

    // Running into something head-on throws the back up.
    lift = into * offset * ((body->forward.x * nx) + (body->forward.z * nz)) *
           ((sVehicle.type == VEHICLE_BIKE) ? 0.0006f : 0.00005f);
    lift = CLAMP(lift, -0.2f, 0.2f);
    body->spin.x += body->left.x * lift;
    body->spin.y += body->left.y * lift;
    body->spin.z += body->left.z * lift;

    if ((into < -5.0f) && (sCrashTimer == 0)) {
        sCrashTimer = 8;
        if (sfxActor != NULL) {
            Actor_PlaySfx(sfxActor, NA_SE_EV_IRON_DOOR_CLOSE);
        }
    }
}

static void CollideWithWalls(PlayState* play, Actor* actor, Vec3f* prevCenter) {
    VehicleSpec* spec = &sSpecs[sVehicle.type];
    const VehiclePhysicsSpec* physics = &gVehiclePhysics[sVehicle.type];
    VehicleBody* body = &sVehicle.body;
    Vec3f center = VehiclePhysics_GetCenter(body, physics);
    // On a slope, look higher up, or else the back of a ramp would be in the way.
    f32 y = -physics->centerY + (fabsf(body->forward.y) * spec->bodyRadius * 1.2f);
    CollisionPoly* poly;
    f32 floorY;
    s32 bgId;
    s32 i;

    for (i = 0; i < 3; i++) {
        f32 offset = (i == 0) ? spec->bodyFront : ((i == 1) ? 0.0f : spec->bodyRear);
        Vec3f from;
        Vec3f to;
        Vec3f result;

        to.x = center.x + (body->forward.x * offset);
        to.y = center.y + y + (body->forward.y * offset);
        to.z = center.z + (body->forward.z * offset);
        from.x = prevCenter->x + (body->forward.x * offset);
        from.y = to.y;
        from.z = prevCenter->z + (body->forward.z * offset);
        result = to;
        if (BgCheck_EntitySphVsWall3(&play->colCtx, &result, &to, &from, spec->bodyRadius, &poly, &bgId, actor,
                                     spec->wallHeight)) {
            f32 dx = result.x - to.x;
            f32 dz = result.z - to.z;
            f32 length = sqrtf(SQ(dx) + SQ(dz));

            // A wall can't push forwards.
            if ((length > 0.01f) && (((body->velocity.x * dx) + (body->velocity.z * dz)) < (length * 2.0f))) {
                center.x += dx;
                center.z += dz;
                body->pos.x += dx;
                body->pos.z += dz;
                Bump(actor, offset, dx / length, dz / length);
            }
        }
    }

    floorY = GetFloor(play, actor, center.x, center.y + 20.0f, center.z, &poly, &bgId);
    if ((floorY <= BGCHECK_Y_MIN) || (floorY > (center.y + 14.0f))) {
        // The edge of the level, or a step that's too high
        if (floorY > BGCHECK_Y_MIN) {
            CheckCrash(sqrtf(SQ(body->velocity.x) + SQ(body->velocity.z)), &body->velocity);
        }
        body->pos.x += prevCenter->x - center.x;
        body->pos.z += prevCenter->z - center.z;
        body->velocity.x *= -0.3f;
        body->velocity.z *= -0.3f;
        return;
    }
    sVehicle.floorY = floorY;
    sVehicle.floorPoly = poly;
    sVehicle.floorBgId = bgId;
}

// There's nothing below the edge of the level, so it would fall forever, with everyone in it.
static void StayInLevel(PlayState* play, Actor* actor) {
    CollisionPoly* poly = NULL;
    s32 bgId;
    s32 isRiderless = sVehicle.body.riderless;

    if (GetFloor(play, actor, sVehicle.pos.x, sVehicle.pos.y + 30.0f, sVehicle.pos.z, &poly, &bgId) > BGCHECK_Y_MIN) {
        if (sVehicle.onGround) {
            sVehicle.safePos = sVehicle.pos;
        }
        return;
    }
    if (sVehicle.pos.y > (sVehicle.safePos.y - 400.0f)) {
        return;
    }
    sVehicle.pos = sVehicle.safePos;
    sVehicle.floorY = sVehicle.safePos.y;
    sVehicle.onGround = true;
    VehiclePhysics_Place(&sVehicle.body, &sVehicle.pos, BINANG_TO_RAD(sVehicle.yaw));
    sVehicle.body.riderless = isRiderless;
}

#define NEAR_RANGE 300.0f // More than it can reach in one update

static void DriveNear(PlayState* play, Actor* actor, DriveInput* input) {
    const VehiclePhysicsSpec* physics = &gVehiclePhysics[sVehicle.type];
    VehicleBody* body = &sVehicle.body;
    GroundArg arg;
    Vec3f center;
    s32 half;
    s32 i;

    arg.play = play;
    arg.actor = actor;
    DECR(sCrashTimer);

    VehiclePhysics_BeginFrame(body, physics, input);
    for (half = 0; half < 2; half++) {
        center = VehiclePhysics_GetCenter(body, physics);
        for (i = 0; i < 4; i++) {
            VehiclePhysics_Step(body, physics, input, GetGround, &arg, 0.125f);
        }
        CollideWithWalls(play, actor, &center);
    }
    VehiclePhysics_EndFrame(body, physics);

    center = VehiclePhysics_GetCenter(body, physics);
    sVehicle.pos = center;
    sVehicle.pos.y -= physics->centerY;
    sVehicle.onGround = (body->frontTouches != 0) || (body->rearTouches != 0) || (body->bodyTouches != 0);
    StayInLevel(play, actor);
    sVehicle.braking = input->brake && (body->speed > 0.5f);
    if ((SQ(body->forward.x) + SQ(body->forward.z)) > 0.05f) {
        s16 yaw = Math_Atan2S_XY(body->forward.z, body->forward.x);

        // Halfway through a flip, the front points backwards.
        sVehicle.yaw = (body->up.y < 0.0f) ? (s16)(yaw + 0x8000) : yaw;
    }
    sVehicle.frontSpin = GetSpinAngle(sVehicle.frontSpin, body->speed, physics->wheelRadius);
    if (!input->handbrake) {
        sVehicle.rearSpin = GetSpinAngle(sVehicle.rearSpin, body->speed, physics->wheelRadius);
    }

    // Riders fall off when their head hits the ground, or when the bike lies down.
    if ((sVehicle.type == VEHICLE_BIKE) && !body->riderless &&
        ((body->bodyTouches & (1 << (physics->pointCount - 1))) || ((body->bodyTouches != 0) && (body->up.y < 0.35f)))) {
        if (!sVehicle.crashed) {
            sCrashVelocity = body->velocity;
        }
        sVehicle.crashed = true;
    }

    if (body->landing > 9.0f) {
        Vec3f dust = sVehicle.pos;

        dust.y = sVehicle.floorY + 3.0f;
        Actor_PlaySfx(actor, NA_SE_EV_IRON_DOOR_CLOSE);
        Actor_SpawnFloorDustRing(play, actor, &dust, 20.0f, 6, 3.0f, 160, 15, true);
    }

    // Tire smoke
    if ((body->rearTouches != 0) && ((fabsf(body->slip) > 4.0f) || (input->handbrake && (fabsf(body->speed) > 8.0f)))) {
        Vec3f pos = body->pos;
        Vec3f velocity = { 0.0f, 0.8f, 0.0f };
        Vec3f accel = { 0.0f, 0.1f, 0.0f };
        f32 wheelX = (play->gameplayFrames & 1) ? physics->wheelX : -physics->wheelX;

        pos.x += (body->forward.x * physics->rearAxle) + (body->left.x * wheelX);
        pos.y += (body->forward.y * physics->rearAxle) + (body->left.y * wheelX) + 4.0f;
        pos.z += (body->forward.z * physics->rearAxle) + (body->left.z * wheelX);
        func_800B1210(play, &pos, &velocity, &accel, (sVehicle.type == VEHICLE_BIKE) ? 120 : 220, 25);
    }
}

// The front wheels only leave a track of their own in a corner. Otherwise the rear ones go over it.
s32 Vehicle_GetWheel(PlayState* play, s32 index, Vec3f* pos, s32* isBike, s32* isLaid) {
    const VehiclePhysicsSpec* physics;
    VehicleBody* body = &sVehicle.body;
    s32 isFront;
    f32 along;
    f32 across;

    if (!sVehicle.exists || (sVehicle.sceneId != play->sceneId) || (sVehicle.type == VEHICLE_HELI)) {
        return false;
    }
    physics = &gVehiclePhysics[sVehicle.type];
    if ((index >= physics->wheelCount) || !body->wheelTouches[index]) {
        return false;
    }
    isFront = index < (physics->wheelCount / 2);
    *isBike = physics->wheelCount == 2;
    along = isFront ? physics->frontAxle : physics->rearAxle;
    across = *isBike ? 0.0f : ((index & 1) ? physics->wheelX : -physics->wheelX);
    pos->x = body->pos.x + (body->forward.x * along) + (body->left.x * across);
    pos->y = body->wheelGround[index];
    pos->z = body->pos.z + (body->forward.z * along) + (body->left.z * across);
    *isLaid = !isFront || (fabsf(body->steer) > 0.1f);
    return true;
}

static void Drive(PlayState* play, Actor* actor, DriveInput* input) {
    Carve_BeginNear(play, &sVehicle.pos, NEAR_RANGE);
    DriveNear(play, actor, input);
    Carve_EndNear(play);
}

typedef struct {
    f32 x; // -1 to 1, positive is right
    f32 y; // Positive is forwards
    f32 up;   // 0 to 1
    f32 down; // 0 to 1
    s32 strafe;
    s32 isManned;
} FlyInput;

static void HurtHeli(s32 damage) {
    sHeliHealth -= damage;
    if ((sHeliHealth <= 0) && !sVehicle.crashed) {
        sVehicle.crashed = true;
        sCrashVelocity = sVehicle.body.velocity;
    }
}

// The hull hits something. The faster, the worse.
static void HitHeli(Actor* actor, f32 into) {
    if (into > 6.0f) {
        HurtHeli(1 + (s32)(into * 0.1f));
        if (sCrashTimer == 0) {
            sCrashTimer = 8;
            Actor_PlaySfx(actor, NA_SE_EV_IRON_DOOR_CLOSE);
        }
    }
    if ((into > 23.0f) && !sVehicle.crashed) {
        sVehicle.crashed = true;
        sCrashVelocity = sVehicle.body.velocity;
    }
}

static void HeliVsWalls(PlayState* play, Actor* actor, Vec3f* prev) {
    static const f32 sOffsets[4] = { 58.0f, 0.0f, -58.0f, -125.0f };
    static const f32 sRadii[4] = { 32.0f, 38.0f, 30.0f, 14.0f };
    Vec3f* pos = &sVehicle.pos;
    Vec3f* velocity = &sVehicle.body.velocity;
    f32 sin = Math_SinS(sVehicle.yaw);
    f32 cos = Math_CosS(sVehicle.yaw);
    CollisionPoly* poly;
    s32 bgId;
    s32 i;

    for (i = 0; i < 4; i++) {
        Vec3f from;
        Vec3f to;
        Vec3f result;
        f32 dx;
        f32 dz;
        f32 length;
        f32 into;

        to.x = pos->x + (sin * sOffsets[i]);
        to.y = pos->y;
        to.z = pos->z + (cos * sOffsets[i]);
        from.x = prev->x + (sin * sOffsets[i]);
        from.y = to.y;
        from.z = prev->z + (cos * sOffsets[i]);
        result = to;
        if (!BgCheck_EntitySphVsWall3(&play->colCtx, &result, &to, &from, sRadii[i], &poly, &bgId, actor,
                                      sSpecs[VEHICLE_HELI].wallHeight)) {
            continue;
        }
        dx = result.x - to.x;
        dz = result.z - to.z;
        length = sqrtf(SQ(dx) + SQ(dz));
        if (length < 0.01f) {
            continue;
        }
        pos->x += dx;
        pos->z += dz;
        dx /= length;
        dz /= length;
        into = -((velocity->x * dx) + (velocity->z * dz));
        if (into > 0.0f) {
            HitHeli(actor, into);
            velocity->x += dx * into * 1.3f;
            velocity->z += dz * into * 1.3f;
        }
    }
}

// Like in San Andreas: the rotor only pulls straight up, so it has to lean over to go anywhere, and keeps drifting.
static void FlyNear(PlayState* play, Actor* actor, FlyInput* input) {
    VehicleBody* body = &sVehicle.body;
    Vec3f* pos = &sVehicle.pos;
    Vec3f* velocity = &body->velocity;
    Vec3f prev = *pos;
    CollisionPoly* poly = NULL;
    f32 sin = Math_SinS(sVehicle.yaw);
    f32 cos = Math_CosS(sVehicle.yaw);
    f32 ahead = (velocity->x * sin) + (velocity->z * cos);
    f32 side = (velocity->x * cos) - (velocity->z * sin); // To the left
    f32 x = input->x;
    f32 y = input->y;
    f32 power;
    f32 target;
    f32 limit;
    f32 floorY;
    f32 waterY;
    s16 pitch;
    s16 roll;
    s32 bgId = BGCHECK_SCENE;

    DECR(sCrashTimer);
    Math_StepToF(&sVehicle.rotor, input->isManned ? 1.0f : 0.0f, input->isManned ? (1.0f / 40.0f) : (1.0f / 70.0f));
    power = CLAMP((sVehicle.rotor - 0.55f) * 2.5f, 0.0f, 1.0f);
    sVehicle.rotorAngle += sVehicle.rotor * 0x2B00;
    if (sVehicle.rotorAngle >= 65536.0f) {
        sVehicle.rotorAngle -= 65536.0f;
    }

    if (sVehicle.onGround) {
        // The skids hold it.
        x = y = 0.0f;
        ahead *= 0.7f;
        side *= 0.7f;
        pitch = roll = 0;
        target = 0.0f;
    } else {
        // Without the stick it levels out, and leans back a little against its own speed.
        pitch = (fabsf(y) > 0.1f) ? (s16)(y * 0x1300) : (s16)-CLAMP(ahead * 0x38, -0x900, 0x900);
        roll = (fabsf(x) > 0.1f) ? (s16)(x * (input->strafe ? 0x1300 : 0xF00))
                                 : (s16)CLAMP(side * 0x38, -0x900, 0x900);
        target = input->strafe ? 0.0f : (x * -0x2B0);
    }
    sVehicle.pitch += (s16)((s16)(pitch - sVehicle.pitch) * 0.11f);
    sVehicle.roll += (s16)((s16)(roll - sVehicle.roll) * 0.11f);
    sVehicle.yawSpeed += (target - sVehicle.yawSpeed) * 0.14f;
    sVehicle.yaw += (s16)sVehicle.yawSpeed;

    ahead += Math_SinS(sVehicle.pitch) * 2.0f * power;
    side -= Math_SinS(sVehicle.roll) * 2.0f * power;
    ahead *= 0.975f;
    side *= input->strafe ? 0.965f : 0.93f; // The nose follows where it goes.
    sin = Math_SinS(sVehicle.yaw);
    cos = Math_CosS(sVehicle.yaw);
    velocity->x = (ahead * sin) + (side * cos);
    velocity->z = (ahead * cos) - (side * sin);

    // Up and down
    target = (input->up * 10.0f) - (input->down * 9.0f);
    if (target < 0.0f) {
        target = MAX(target, -2.5f - (MAX(GetHeight(), 0.0f) * 0.06f)); // Slower near the ground
    }
    limit = MAX(sVehicle.floorY + 700.0f, play->colCtx.maxBounds.y + 250.0f);
    if (pos->y > limit) {
        target = MIN(target, (limit - pos->y) * 0.05f);
    }
    velocity->y += CLAMP(target - velocity->y, -0.75f, 0.75f) * power;
    velocity->y = MAX(velocity->y - (1.4f * (1.0f - power)), -24.0f);

    pos->x += velocity->x;
    pos->y += velocity->y;
    pos->z += velocity->z;
    HeliVsWalls(play, actor, &prev);

    floorY = GetFloor(play, actor, pos->x, MAX(prev.y, pos->y) + 45.0f, pos->z, &poly, &bgId);
    if ((floorY <= BGCHECK_Y_MIN) || (poly == NULL) || (floorY > (pos->y + 32.0f - MIN(velocity->y, 0.0f)))) {
        // The edge of the level, or something that sticks out higher than its skids
        if (floorY > BGCHECK_Y_MIN) {
            HitHeli(actor, sqrtf(SQ(velocity->x) + SQ(velocity->z)));
        }
        pos->x = prev.x;
        pos->z = prev.z;
        velocity->x *= -0.3f;
        velocity->z *= -0.3f;
        floorY = GetFloor(play, actor, pos->x, MAX(prev.y, pos->y) + 45.0f, pos->z, &poly, &bgId);
    }
    if ((floorY > BGCHECK_Y_MIN) && (poly != NULL)) {
        sVehicle.floorY = floorY;
        sVehicle.floorPoly = poly;
        sVehicle.floorBgId = bgId;
    }

    // Roofs
    {
        CollisionPoly* ceiling;
        s32 ceilingBgId;
        f32 ceilingY;

        if (BgCheck_EntityCheckCeiling(&play->colCtx, &ceilingY, pos, HELI_HEIGHT, &ceiling, &ceilingBgId, actor)) {
            if (velocity->y > 0.0f) {
                HitHeli(actor, velocity->y);
                velocity->y *= -0.3f;
            }
            pos->y = MAX(ceilingY, sVehicle.floorY);
        }
    }

    sVehicle.onGround = false;
    if ((pos->y <= (sVehicle.floorY + 0.5f)) && (velocity->y <= 0.0f)) {
        f32 speed = -velocity->y;

        pos->y = sVehicle.floorY;
        velocity->y = 0.0f;
        sVehicle.onGround = true;
        if (speed > 3.0f) {
            Actor_PlaySfx(actor, NA_SE_EV_IRON_DOOR_CLOSE);
        }
        if (speed > 13.0f) {
            HurtHeli((s32)(speed - 12.0f) * 2);
        }
        if (sqrtf(SQ(velocity->x) + SQ(velocity->z)) > 26.0f) {
            HurtHeli(4); // Sliding over the ground
        }
    }

    // The wind pushes water away, or blows up dust.
    if (sVehicle.rotor > 0.4f) {
        Water_Downwash(play, pos, sVehicle.rotor);
    }
    if ((sVehicle.rotor > 0.5f) && (GetHeight() < 110.0f) && ((play->gameplayFrames % 5) == 0) &&
        !(Water_GetSurface(play, pos->x, pos->z, &waterY) && (waterY > sVehicle.floorY))) {
        Vec3f dust = *pos;

        dust.y = sVehicle.floorY + 3.0f;
        Actor_SpawnFloorDustRing(play, actor, &dust, 60.0f, 5, 7.0f, 150, 20, true);
    }
    // It doesn't have long.
    if ((sHeliHealth <= 5) && ((play->gameplayFrames % 3) == 0)) {
        Vec3f smoke = *pos;
        Vec3f up = { 0.0f, 2.0f, 0.0f };
        Vec3f accel = { 0.0f, 0.1f, 0.0f };

        smoke.y += 65.0f;
        func_800B1210(play, &smoke, &up, &accel, 260, 30);
    }

    PlaceHeliBody();
    body->speed = ahead;
    body->steer = CLAMP(sVehicle.yawSpeed * (0.35f / 0x2B0), -0.35f, 0.35f);
    body->airTime = 0;
    sVehicle.braking = false;
}

static void Fly(PlayState* play, Actor* actor, FlyInput* input) {
    Carve_BeginNear(play, &sVehicle.pos, NEAR_RANGE);
    FlyNear(play, actor, input);
    Carve_EndNear(play);
}

// One at a time from both sides, as long as the button is held. They come back slowly.
static void UpdateRockets(PlayState* play, Player* player, s32 isFiring) {
    static s32 sSide = 1;

    DECR(sRocketWait);
    if (sRockets < MAX_ROCKETS) {
        if (++sRocketRefill >= ROCKET_REFILL_FRAMES) {
            sRocketRefill = 0;
            sRockets++;
        }
    }
    if (!isFiring || !sHeliIsArmy || (sRocketWait > 0) || (sRockets == 0)) {
        return;
    }
    sRockets--;
    sRocketWait = ROCKET_FRAMES;
    sSide = -sSide;
    Matrix_Push();
    Army_SetHelicopterMatrix(&sVehicle.pos, sVehicle.yaw, sVehicle.pitch, sVehicle.roll);
    Army_FireRocket(play, player, &sVehicle.body.velocity, sVehicle.yaw, sVehicle.pitch, sSide);
    Matrix_Pop();
    Rumble_Request(0.0f, 120, 6, 40);
}

// Whether it fits where the player comes out in a new area
static s32 HasRoomToFly(PlayState* play, Vec3f* pos, s16 yaw) {
    Vec3f from = *pos;
    Vec3f hit;
    CollisionPoly* poly;
    s32 bgId;
    s32 i;

    if (!Army_HasSky(play)) {
        return false;
    }
    from.y += 40.0f;
    for (i = 0; i < 3; i++) {
        Vec3f to = from;

        if (i == 2) {
            to.y += 130.0f;
        } else {
            to.x += Math_CosS(yaw) * ((i == 0) ? 42.0f : -42.0f);
            to.z -= Math_SinS(yaw) * ((i == 0) ? 42.0f : -42.0f);
        }
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, true, true, true, &bgId)) {
            return false;
        }
    }
    return true;
}

// The seat is somewhere else than in the car, which the pose is made for.
static void GetPoseOffset(Vec3f* offset) {
    Math_Vec3f_Diff(&sSpecs[VEHICLE_HELI].seat, &sSpecs[VEHICLE_CAR].seat, offset);
}

static void SetBodyMatrix(void) {
    VehicleBody* body = &sVehicle.body;
    f32 squat = sDriving ? sSquat : 0.0f;
    MtxF mtx;

    mtx.xx = body->left.x;
    mtx.yx = body->left.y;
    mtx.zx = body->left.z;
    mtx.xy = body->up.x;
    mtx.yy = body->up.y;
    mtx.zy = body->up.z;
    mtx.xz = body->forward.x;
    mtx.yz = body->forward.y;
    mtx.zz = body->forward.z;
    mtx.xw = body->pos.x - (body->up.x * squat);
    mtx.yw = body->pos.y - (body->up.y * squat);
    mtx.zw = body->pos.z - (body->up.z * squat);
    mtx.wx = mtx.wy = mtx.wz = 0.0f;
    mtx.ww = 1.0f;
    Matrix_Put(&mtx);
}

// The same for a seat. Those in the doors of a helicopter face outwards.
static void SetSeatMatrix(s32 door) {
    SetBodyMatrix();
    if (door != 0) {
        Matrix_RotateYS(DOOR_SIDE(door) * 0x4000, MTXMODE_APPLY);
    }
}

// Where the player's position is when he sits in it. The riding animations are made for a saddle 27 units above that.
static void GetSeat(s32 isPassenger, s32 door, Vec3f* seat) {
    *seat = sSpecs[sVehicle.type].seat;
    if (isPassenger && (door != 0)) {
        seat->x = 0.0f;
        seat->y = 18.5f;
        seat->z = 20.5f;
    } else if (isPassenger) {
        if (sVehicle.type == VEHICLE_BIKE) {
            seat->y += 3.0f;
            seat->z -= 11.0f;
        } else {
            seat->x = -seat->x;
        }
    }
    seat->y -= 27.0f;
}

static void PlacePlayer(PlayState* play, Player* player) {
    Actor* actor = &player->actor;
    Vec3f seat;
    Vec3f pos;
    MtxF mtx;

    s32 door = (sRide != 0) ? sDoor : 0;
    s16 yaw = sVehicle.yaw + ((door != 0) ? (DOOR_SIDE(door) * 0x4000) : 0);

    GetSeat(sRide != 0, door, &seat);
    sFeet += ((sVehicle.body.feetDown ? 1.0f : 0.0f) - sFeet) * 0.3f;
    sSquat = sFeet * VehiclePose_GetShortness(player->transformation) * 2.5f;
    if (sRide != 0) {
        sFeet = 0.0f; // Only the driver holds the bike up.
        sSquat = sHasDriver ? sAllTheirs[sRide - 1].squat : 0.0f;
    }

    Matrix_Push();
    SetSeatMatrix(door);
    Matrix_MultVec3f(&seat, &pos);
    Matrix_Get(&mtx);
    Matrix_Pop();

    actor->prevPos = actor->world.pos;
    actor->world.pos.x = pos.x;
    actor->world.pos.y = sVehicle.pos.y;
    actor->world.pos.z = pos.z;
    actor->shape.yOffset = (pos.y - sVehicle.pos.y) / actor->scale.y;
    Matrix_MtxFToYXZRot(&mtx, &actor->shape.rot, false);
    // The player's own update starts from here, and checks for walls on the way to the current position. If this stayed
    // where the ride began, getting off would pull the player back there.
    actor->home.pos = actor->world.pos;
    actor->world.rot.y = yaw;
    player->yaw = yaw;
    player->fallStartHeight = sVehicle.pos.y;
    actor->floorPoly = sVehicle.floorPoly;
    actor->floorBgId = sVehicle.floorBgId;
    actor->floorHeight = sVehicle.floorY;
    if (sVehicle.onGround) {
        actor->bgCheckFlags |= BGCHECKFLAG_GROUND;
        if (sVehicle.floorPoly != NULL) {
            player->floorSfxOffset =
                SurfaceType_GetSfxOffset(&play->colCtx, sVehicle.floorPoly, sVehicle.floorBgId);
            player->floorProperty =
                SurfaceType_GetFloorProperty(&play->colCtx, sVehicle.floorPoly, sVehicle.floorBgId);
        }
    } else {
        actor->bgCheckFlags &= ~BGCHECKFLAG_GROUND;
        if (IsHeli()) {
            player->floorProperty = 0; // Pits only count once it's down there.
        }
    }
    Actor_SetFocus(actor, 45.0f);
    PlayerAnimation_Update(play, &player->skelAnime);
}

// Thrown off the bike, which tumbles on alone
static s32 GetWall(void* arg, Vec3f* from, Vec3f* to, Vec3f* hit, Vec3f* normal) {
    GroundArg* groundArg = arg;
    CollisionPoly* poly;
    s32 bgId;

    if (!BgCheck_EntityLineTest1(&groundArg->play->colCtx, from, to, hit, &poly, true, false, true, true, &bgId)) {
        return false;
    }
    normal->x = COLPOLY_GET_NORMAL(poly->normal.x);
    normal->y = COLPOLY_GET_NORMAL(poly->normal.y);
    normal->z = COLPOLY_GET_NORMAL(poly->normal.z);
    return true;
}

static void SetGunnerPose(RiderPose* pose, const DoorGun* gun) {
    pose->isGunner = true;
    pose->aimYaw = BINANG_TO_RAD(gun->yaw);
    pose->aimPitch = BINANG_TO_RAD(gun->pitch);
}

// Throws the rider out, with the speed from just before the crash.
static void FallOff(PlayState* play, Player* player) {
    s32 door = (sRide != 0) ? sDoor : 0;
    VehicleBody* body = &sVehicle.body;
    VehicleBody seatBody;
    Vec3s joints[POSE_JOINT_COUNT];
    RiderPose pose;
    Vec3f velocity = sCrashVelocity;
    Vec3f spin;
    f32 speed = sqrtf(SQ(velocity.x) + SQ(velocity.z));
    f32 tumble = CLAMP(speed * 0.008f, 0.0f, 0.22f);

    bzero(&pose, sizeof(pose));
    pose.isBike = sVehicle.type == VEHICLE_BIKE;
    pose.isPassenger = sRide != 0;
    pose.form = player->transformation;
    pose.steer = body->steer;
    pose.lean = body->lean;
    if (door != 0) {
        SetGunnerPose(&pose, &sDoorGun);
    }
    VehiclePose_Get(&pose, joints, NULL);

    seatBody = *body;
    if (door != 0) {
        f32 side = DOOR_SIDE(door);

        seatBody.forward.x = body->left.x * side;
        seatBody.forward.y = body->left.y * side;
        seatBody.forward.z = body->left.z * side;
        seatBody.left.x = body->forward.x * -side;
        seatBody.left.y = body->forward.y * -side;
        seatBody.left.z = body->forward.z * -side;
    } else if (IsHeli()) {
        Vec3f offset;

        GetPoseOffset(&offset);
        seatBody.pos.x += (body->left.x * offset.x) + (body->up.x * offset.y) + (body->forward.x * offset.z);
        seatBody.pos.y += (body->left.y * offset.x) + (body->up.y * offset.y) + (body->forward.y * offset.z);
        seatBody.pos.z += (body->left.z * offset.x) + (body->up.z * offset.y) + (body->forward.z * offset.z);
    }

    if (IsHeli() && sIsBailingOut) {
        // Out of the door on the left, or the one he sits in
        f32 push = (door == DOOR_RIGHT) ? -9.0f : 9.0f;

        velocity.x += body->left.x * push;
        velocity.y += 2.0f;
        velocity.z += body->left.z * push;
        tumble = 0.05f;
    } else if ((sVehicle.type == VEHICLE_BIKE) && (body->forward.y > 0.5f)) {
        // Off the back after a wheelie that went too far
        velocity.x *= 0.75f;
        velocity.y = 1.5f;
        velocity.z *= 0.75f;
        tumble *= -0.7f;
    } else {
        // Up and over the handlebars or the windshield
        velocity.y = CLAMP(velocity.y, -5.0f, 8.0f) + ((sVehicle.type == VEHICLE_BIKE) ? (2.0f + (speed * 0.2f)) : 11.0f);
    }
    spin.x = (body->left.x * tumble) + (body->forward.x * (Rand_ZeroOne() - 0.5f) * tumble);
    spin.y = (Rand_ZeroOne() - 0.5f) * tumble;
    spin.z = (body->left.z * tumble) + (body->forward.z * (Rand_ZeroOne() - 0.5f) * tumble);
    Ragdoll_Start(&sRagdoll, player->transformation, joints, &seatBody, &velocity, &spin);

    sVehicle.crashed = false;
    sDriving = false;
    sIsRagdoll = true;
    VehicleSound_StopEngine();
    sRagdollHitTimer = 0;
    player->actor.update = Ragdoll_PlayerUpdate;
    body->riderless = true;
    body->stuckTime = 0;
    Player_AnimSfx_PlayVoice(player, NA_SE_VO_LI_FALL_L);
    PlaceRagdoll(player);
    if (IsHeli() && (sRide == 0)) {
        // Nobody flies it anymore.
        sVehicle.exists = false;
        Army_DropHelicopter(play, &sVehicle.pos, &body->velocity, sVehicle.yaw, sHeliIsArmy);
    }
    sIsBailingOut = false;
}

// The player's position stays below the waist, so everything else in the game knows where he is.
static void PlaceRagdoll(Player* player) {
    Actor* actor = &player->actor;
    Vec3f* waist = &sRagdoll.pos[0];
    f32 drop = 25.0f;

    if (sRagdoll.hasFloor && ((waist->y - sRagdoll.floorY) < drop)) {
        drop = waist->y - sRagdoll.floorY;
    }
    actor->prevPos = actor->world.pos;
    actor->world.pos = *waist;
    actor->world.pos.y -= drop;
    actor->home.pos = actor->world.pos;
    actor->shape.rot.x = actor->shape.rot.y = actor->shape.rot.z = 0;
    actor->shape.yOffset = 0.0f;
    actor->floorHeight = sRagdoll.hasFloor ? sRagdoll.floorY : BGCHECK_Y_MIN;
    player->fallStartHeight = actor->world.pos.y;
}

// He gets up right where he ended up.
static void StopRagdoll(PlayState* play, Player* player, s32 getUp) {
    Actor* actor = &player->actor;
    PlayerAnimationHeader* anim;
    CollisionPoly* poly;
    Vec3f from = sRagdoll.pos[0];
    Vec3f to = from;
    Vec3f hit;
    Vec3f normal;
    GroundArg arg;
    f32 dist;
    f32 floorY;
    s32 bgId;
    s16 yaw;
    s32 onBack = Ragdoll_GetRest(&sRagdoll, &yaw);

    PlaceRagdoll(player);
    sIsRagdoll = false;
    actor->update = sPlayerUpdate;
    actor->speed = player->speedXZ = 0.0f;
    actor->velocity.x = actor->velocity.y = actor->velocity.z = 0.0f;
    actor->shape.rot.y = actor->world.rot.y = player->yaw = yaw;
    player->skelAnime.movementFlags = 0;
    ModCamera_End(play);

    if (!getUp) {
        func_8085B384(player, play); // Stand idle, and let the game do the rest
        return;
    }

    // In these animations he lies a little behind or in front of his position.
    arg.play = play;
    arg.actor = actor;
    dist = (onBack ? 15.0f : -20.0f) * player->ageProperties->unk_08;
    from.y += 6.0f;
    to.x += Math_SinS(yaw) * dist * 1.6f;
    to.y = from.y;
    to.z += Math_CosS(yaw) * dist * 1.6f;
    if (!GetWall(&arg, &from, &to, &hit, &normal)) {
        to.x = from.x + (Math_SinS(yaw) * dist);
        to.z = from.z + (Math_CosS(yaw) * dist);
        floorY = GetFloor(play, actor, to.x, to.y, to.z, &poly, &bgId);
        if (fabsf(floorY - actor->world.pos.y) < 12.0f) {
            actor->world.pos = to;
            actor->world.pos.y = floorY;
            actor->prevPos = actor->home.pos = actor->world.pos;
            player->fallStartHeight = floorY;
        }
    }

    Ragdoll_GetJoints(&sRagdoll, &actor->world.pos, yaw, player->skelAnime.jointTable);
    Player_SetAction(play, player, Player_Action_23, 0);
    player->stateFlags1 |= PLAYER_STATE1_4000000;
    anim = onBack ? &gPlayerAnim_link_normal_front_down_wake : &gPlayerAnim_link_normal_back_down_wake;
    PlayerAnimation_Change(play, &player->skelAnime, anim, 2.0f / 3.0f, 0.0f, Animation_GetLastFrame(anim),
                           ANIMMODE_ONCE, -8.0f);
    // It hurts a little, but never kills.
    if (gSaveContext.save.saveInfo.playerData.health > 4) {
        Health_ChangeBy(play, -4);
    }
}

static void Ragdoll_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    GroundArg arg;
    WaterBox* waterBox;
    f32 surface;
    Vec3f at;
    Vec3f eye;
    s16 yaw;
    s16 pitch;

    arg.play = play;
    arg.actor = thisx;
    if ((play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
        (player->csAction != PLAYER_CSACTION_NONE) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        StopRagdoll(play, player, false);
        return;
    }

    Ragdoll_Update(&sRagdoll, GetGround, GetWall, &arg);
    PlaceRagdoll(player);
    DECR(sRagdollHitTimer);
    if ((sRagdoll.impact > 5.0f) && (sRagdollHitTimer == 0)) {
        sRagdollHitTimer = 5;
        Actor_PlaySfx(thisx, NA_SE_PL_BODY_HIT);
        if (sRagdoll.impact > 12.0f) {
            Player_AnimSfx_PlayVoice(player, NA_SE_VO_LI_DAMAGE_S);
        }
    }

    // The game takes over in deep water and bottomless pits.
    surface = sRagdoll.pos[0].y;
    if (WaterBox_GetSurface1(play, &play->colCtx, sRagdoll.pos[0].x, sRagdoll.pos[0].z, &surface, &waterBox) &&
        (surface > (sRagdoll.pos[0].y + 15.0f)) && (surface > (sRagdoll.floorY + 30.0f))) {
        StopRagdoll(play, player, false);
        return;
    }
    if (!sRagdoll.hasFloor && (sRagdoll.time > 10)) {
        StopRagdoll(play, player, false);
        return;
    }
    if (((sRagdoll.time > 30) && (sRagdoll.stillTime > 8)) || (sRagdoll.time > 140)) {
        // Not in the middle of a fall
        StopRagdoll(play, player, (sRagdoll.pos[0].y - sRagdoll.floorY) < 25.0f);
        return;
    }

    // Watch from behind where he was going.
    UpdateLook(0x0E00);
    yaw = (s16)(s32)sCameraYaw + (s16)(s32)sLook.yaw;
    pitch = 0x0E00 + (s16)(s32)sLook.pitch;
    at = sRagdoll.pos[0];
    sCameraY += ((at.y + 12.0f) - sCameraY) * 0.35f;
    at.y = sCameraY;
    eye.x = at.x - (Math_SinS(yaw) * Math_CosS(pitch) * 135.0f);
    eye.y = at.y + (Math_SinS(pitch) * 135.0f);
    eye.z = at.z - (Math_CosS(yaw) * Math_CosS(pitch) * 135.0f);
    ModCamera_Set(play, &at, &eye, 60.0f);
}

static void UpdateSounds(PlayState* play, Player* player, DriveInput* input) {
    if (IsHeli()) {
        // Stops well before the area is unloaded, like the engines.
        if ((sLeaveTime < 12) && (sSoundFade > 0) && (sVehicle.rotor > 0.05f)) {
            // Works harder when it has to climb
            Army_PlayRotor(play, &sVehicle.pos, NULL, &player->actor.projectedPos,
                           (0.25f + (sVehicle.rotor * 0.72f) + CLAMP(sVehicle.body.velocity.y * 0.01f, -0.05f, 0.09f)) *
                               (((sRide != 0) ? sAllTheirs[sRide - 1].isArmy : sHeliIsArmy) ? 0.92f : 1.0f),
                           0.5f * MIN(sVehicle.rotor * 1.5f, 1.0f) * (1.0f - (sLeaveTime * 0.08f)));
        }
        return;
    }
    VehicleBody* body = &sVehicle.body;
    s32 isBike = sVehicle.type == VEHICLE_BIKE;
    f32 speed = body->speed / gVehiclePhysics[sVehicle.type].maxSpeed;

    if (isBike) {
        speed = MAX(speed, 0.0f); // No reverse gear
    }
    VehicleEngine_Update(&sEngine, isBike, speed, input->gas, body->rearTouches != 0);
    // Fades out together with the picture, and stops well before the area is unloaded.
    // In a new area it waits until the game has loaded its own sounds.
    if ((sLeaveTime < 12) && (sSoundFade > 0)) {
        VehicleSound_PlayEngine(&player->actor.projectedPos, isBike, sEngine.revs,
                                sEngine.volume * (1.0f - (sLeaveTime * 0.08f)) * (0.4f + (sSoundFade * 0.06f)));
    }

    if (body->feetDown) {
        s32 foot = (body->walk < 0.5f) ? 0 : 1;

        if (foot != sFootDown) {
            sFootDown = foot;
            Actor_PlaySfx(&player->actor, NA_SE_PL_WALK_GROUND + player->floorSfxOffset);
        }
    } else {
        sFootDown = 1;
    }

    if ((sVehicle.body.rearTouches != 0) && ((fabsf(sVehicle.body.slip) > 4.0f) || (input->handbrake && (fabsf(sVehicle.body.speed) > 8.0f)))) {
        Actor_PlaySfx_Flagged2(&player->actor, NA_SE_PL_SLIP_CONCRETE_LEVEL - SFX_FLAG);
    }
}

// The mouse, which only the add-on with keys of your own gives. In sixteenths.
static f32 sMouseLook[2];

RECOMP_EXPORT void AttackNpcs_SetMouseLook(s32 x, s32 y) {
    if (!Vehicle_IsDriving()) {
        GunWheel_SetMouse(x / 16.0f, y / 16.0f);
        return;
    }
    sMouseLook[0] = CLAMP(x / 640.0f, -1.0f, 1.0f);
    sMouseLook[1] = CLAMP(y / 640.0f, -1.0f, 1.0f);
}

static void UpdateLook(f32 basePitch) {
    f32 x = 0.0f;
    f32 y = 0.0f;
    s32 invertX;
    s32 invertY;

    // Without the analog camera setting, the right stick can be bound to the C buttons.
    if (recomp_get_analog_cam_enabled()) {
        ReadCameraStick(&x, &y);
        recomp_get_analog_inverted_axes(&invertX, &invertY);
        x = invertX ? -x : x;
        y = invertY ? -y : y;
    }
    x = CLAMP(x + sMouseLook[0], -1.0f, 1.0f);
    y = CLAMP(y + sMouseLook[1], -1.0f, 1.0f);
    if (IsMenuOpen() || Guns_AreAimed()) {
        x = y = 0.0f;
    }
    sMouseLook[0] = sMouseLook[1] = 0.0f;
    VehicleLook_Update(&sLook, x, y, basePitch, Vehicle_GetSpeed());
}

static void UpdateChaseCamera(PlayState* play, s32 lookBack) {
    VehicleSpec* spec = &sSpecs[sVehicle.type];
    f32 speed = Vehicle_GetSpeed();
    s16 target = sVehicle.yaw;
    s16 yaw;
    f32 dist = spec->cameraDist + (speed * 1.2f);
    f32 height;
    s16 basePitch;
    s16 pitch;
    Vec3f at;
    Vec3f eye;

    // Look where the vehicle is going, so the nose points into the corner during a slide.
    // During a jump it keeps looking ahead, whichever way the vehicle turns.
    if (sVehicle.body.airTime > 2) {
        target = (speed > 3.0f) ? Vehicle_GetMoveYaw() : (s16)(s32)sCameraYaw;
    } else if (sVehicle.body.speed > 5.0f) {
        target += (s16)((s16)(Vehicle_GetMoveYaw() - sVehicle.yaw) * 0.6f);
    }
    sCameraYaw += (s16)(target - (s16)(s32)sCameraYaw) * (((speed > 2.0f) || IsHeli()) ? 0.16f : 0.06f);
    if (sCameraYaw > 65536.0f) {
        sCameraYaw -= 65536.0f;
    } else if (sCameraYaw < -65536.0f) {
        sCameraYaw += 65536.0f;
    }

    height = spec->cameraHeight - spec->lookHeight;
    basePitch = Math_Atan2S(height, dist);
    UpdateLook(basePitch);
    yaw = (s16)(s32)sCameraYaw + (lookBack ? 0x8000 : (s16)(s32)sLook.yaw);
    pitch = basePitch + (lookBack ? 0 : (s16)(s32)sLook.pitch);
    dist = sqrtf(SQ(dist) + SQ(height));
    at.x = sVehicle.pos.x;
    // Let the vehicle move in the picture over bumps and jumps.
    sCameraY += (sVehicle.pos.y - sCameraY) * 0.45f;
    sCameraY = CLAMP(sCameraY, sVehicle.pos.y - 45.0f, sVehicle.pos.y + 45.0f);
    at.y = sCameraY + spec->lookHeight;
    at.z = sVehicle.pos.z;
    eye.x = at.x - (Math_SinS(yaw) * Math_CosS(pitch) * dist);
    eye.y = at.y + (Math_SinS(pitch) * dist);
    eye.z = at.z - (Math_CosS(yaw) * Math_CosS(pitch) * dist);
    ModCamera_Set(play, &at, &eye, 60.0f + (speed * 0.45f));
}

// Runs into everything in front of the car, or behind it when reversing.
static void UpdateAttack(PlayState* play) {
    VehicleSpec* spec = &sSpecs[sVehicle.type];
    f32 speed = Vehicle_GetSpeed();
    f32 offset;

    if (speed < 5.0f) {
        return;
    }
    offset = (sVehicle.body.speed >= 0.0f) ? (spec->bodyFront * 0.8f) : (spec->bodyRear * 0.8f);
    sAttack.dim.radius = spec->bodyRadius + 12.0f;
    sAttack.dim.height = 50;
    sAttack.dim.pos.x = sVehicle.pos.x + (Math_SinS(sVehicle.yaw) * offset);
    sAttack.dim.pos.y = sVehicle.pos.y;
    sAttack.dim.pos.z = sVehicle.pos.z + (Math_CosS(sVehicle.yaw) * offset);
    sAttack.elem.atDmgInfo.damage = CLAMP((s32)(speed / 4.0f), 1, 8);
    CollisionCheck_SetAT(play, &play->colChkCtx, &sAttack.base);
}

static s32 IsInDeepWater(PlayState* play) {
    WaterBox* waterBox;
    f32 surface = sVehicle.pos.y;

    return WaterBox_GetSurface1(play, &play->colCtx, sVehicle.pos.x, sVehicle.pos.z, &surface, &waterBox) &&
           (surface > (sVehicle.pos.y + 30.0f));
}

// Short legs take short steps.
static f32 GetStride(Player* player) {
    return CLAMP(12.0f - (VehiclePose_GetLegGap(player->transformation) * 0.6f), 5.0f, 12.0f);
}

// The game's own shot of an entrance, without a scripted cutscene
static s32 IsEntranceShot(PlayState* play) {
    s16 csId = CutsceneManager_GetCurrentCsId();

    return (csId != CS_ID_NONE) && (play->csCtx.state == CS_STATE_IDLE) &&
           (CutsceneManager_GetCutsceneScriptIndex(csId) == CS_SCRIPT_ID_NONE) &&
           ((csId == CS_ID_GLOBAL_RETURN_TO_CAM) || (csId == CutsceneManager_FindEntranceCsId()));
}

static s32 IsOnExit(PlayState* play) {
    return (sVehicle.floorPoly != NULL) &&
           (SurfaceType_GetSceneExitIndex(&play->colCtx, sVehicle.floorPoly, sVehicle.floorBgId) != 0);
}

// Many entrances start with a shot of someone walking in, and those with a fixed length can't be ended early. So when
// arriving in a vehicle they don't start at all. The list is part of the level, so it's back to normal on the next visit.
RECOMP_HOOK("Cutscene_HandleEntranceTriggers") void Vehicle_BeforeEntranceShot(PlayState* play) {
    s32 i;

    if (!sContinueDriving && (sContinueRide == 0)) {
        return;
    }
    for (i = 0; i < 16; i++) {
        s16 csId = CutsceneManager_FindEntranceCsId();

        if ((csId == CS_ID_NONE) || (CutsceneManager_GetCutsceneScriptIndex(csId) != CS_SCRIPT_ID_NONE)) {
            break;
        }
        CutsceneManager_GetCutsceneEntryImpl(csId)->customValue = 0xFF;
    }
}

static void SkipWalkingIn(PlayState* play) {
    Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

    if ((camera->setting == CAM_SET_START0) || (camera->setting == CAM_SET_START1) ||
        (camera->setting == CAM_SET_START2)) {
        func_800E0348(camera);
    }
    Camera_SetFinishedFlag(camera);
}

// Puts the player in the vehicle before the first picture of a new area. Not for arrivals that aren't on the ground,
// like out of a hole.
static s32 TryArrive(PlayState* play, Player* player) {
    s32 mode = PLAYER_GET_START_MODE(&player->actor);
    s32 type = sVehicle.type;
    s32 isWalking = (player->stateFlags1 & (PLAYER_STATE1_20000000 | PLAYER_STATE1_8000000)) == PLAYER_STATE1_20000000;
    Vec3f pos = player->actor.world.pos;
    CollisionPoly* poly;
    s32 bgId;
    s32 hasShot = IsEntranceShot(play);

    if ((player->actor.init != NULL) || (player->actor.draw == NULL) || (play->csCtx.state != CS_STATE_IDLE) ||
        (play->transitionTrigger == TRANS_TRIGGER_START) ||
        ((CutsceneManager_GetCurrentCsId() != CS_ID_NONE) && !hasShot) ||
        (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        return false;
    }
    // Back after a fall, or walking in
    if (!((mode == PLAYER_START_MODE_B) && (sContinueTimer < 3)) &&
        !(isWalking && ((mode == PLAYER_START_MODE_A) || (mode >= PLAYER_START_MODE_D)))) {
        return false;
    }
    // Some ground, like bridges, only appears a moment later.
    if (fabsf(GetFloor(play, &player->actor, pos.x, pos.y + 30.0f, pos.z, &poly, &bgId) - pos.y) > 30.0f) {
        return false;
    }
    if ((type == VEHICLE_HELI) && !HasRoomToFly(play, &pos, player->actor.shape.rot.y)) {
        sContinueDriving = false; // It stays outside.
        return false;
    }
    SpawnVehicle(play, player, type, &pos, player->actor.shape.rot.y);
    if (type == VEHICLE_HELI) {
        sVehicle.pos.y += 25.0f;
        sVehicle.onGround = false;
        PlaceHeliBody();
    }
    if (IsInDeepWater(play)) {
        sVehicle.exists = false;
        return false;
    }

    func_8085B384(player, play); // Don't walk
    player->csAction = PLAYER_CSACTION_NONE;
    StartDriving(play, player, true);
    SkipWalkingIn(play);
    sArriving = isWalking;
    sSaveArrival = isWalking;
    sArriveTime = 0;
    sArriveFrom = sVehicle.pos;
    sArriveYaw = sVehicle.yaw;
    sOnEntrance = true;
    sEntranceShot = hasShot ? 2 : 1;
    sSoundFade = 0;
    if (isWalking) {
        sContinueSpeed = MAX(sContinueSpeed, 8.0f);
        sVehicle.body.velocity.x = Math_SinS(sVehicle.yaw) * sContinueSpeed;
        sVehicle.body.velocity.z = Math_CosS(sVehicle.yaw) * sContinueSpeed;
    }
    return true;
}

// How far the triggers are pressed. The game only knows whether they are, so a small add-on measures it.
static f32 sTriggers[2];
static s16 sTriggerAge = 4;

RECOMP_EXPORT void AttackNpcs_SetTriggers(u32 triggers) {
    sTriggers[0] = (triggers & 0x7FFF) / 32767.0f;
    sTriggers[1] = ((triggers >> 15) & 0x7FFF) / 32767.0f;
    sTriggerAge = 0;
}

// Without that, or with a keyboard, it's all or nothing.
static f32 GetTrigger(s32 trigger, s32 isPressed) {
    if (IsMenuOpen()) {
        return 0.0f;
    }
    if ((sTriggerAge < 4) && (sTriggers[trigger] > 0.06f)) {
        return MIN((sTriggers[trigger] - 0.06f) / 0.84f, 1.0f);
    }
    return isPressed ? 1.0f : 0.0f;
}

// The first moments in a new area
static void UpdateArrival(PlayState* play, Player* player, s32 isSteering) {
    Input* pad = CONTROLLER1(&play->state);
    s32 isClear;

    sArriveTime = MIN(sArriveTime + 1, 1000);
    if ((sSoundFade < 10) && (sArriveTime > 20) && !func_8082DA90(play)) {
        sSoundFade++;
    }

    if (sEntranceShot > 0) {
        if (IsEntranceShot(play)) {
            // Those without a fixed length can be ended right away, while the picture is still dark.
            CutsceneManager_Stop(CutsceneManager_GetCurrentCsId());
            Interface_SetHudVisibility(HUD_VISIBILITY_ALL);
            player->csAction = PLAYER_CSACTION_NONE;
            sEntranceShot = 2;
        } else if (CutsceneManager_GetCurrentCsId() == CS_ID_NONE) {
            // It can be followed by another one that moves the camera back.
            sEntranceShot--;
            player->csAction = PLAYER_CSACTION_NONE;
            if (sEntranceShot == 0) {
                ModCamera_Start(play);
            }
        }
    }

    // The player can take over at any time.
    isClear = (Math_Vec3f_DistXZ(&sArriveFrom, &sVehicle.pos) > 100.0f) && !IsOnExit(play);
    if (isClear || (sArriveTime > 50) || isSteering || CHECK_BTN_ANY(pad->cur.button, BTN_A | BTN_CDOWN) ||
        (ABS_ALT(pad->rel.stick_x) > 10) || (ABS_ALT(pad->rel.stick_y) > 10)) {
        sArriving = false;
    }
    if (sSaveArrival && (sVehicle.onGround || IsHeli()) && (isClear || ((sArriveTime > 50) && !IsOnExit(play)))) {
        sSaveArrival = false;
        func_801226E0(play, gSaveContext.respawn[RESPAWN_MODE_DOWN].data);
    }
    // Turning around leads back to the last area as usual. The way in can still cross the exit until it's clear.
    if (sOnEntrance && !sArriving &&
        (isClear || (!sSaveArrival && !IsOnExit(play)) ||
         ((Vehicle_GetSpeed() > 2.0f) && (ABS_ALT((s16)(Vehicle_GetMoveYaw() - sArriveYaw)) > 0x4000)))) {
        sOnEntrance = false;
    }
}

// ---- Riding along ----

// Returns which seat is free: 0 next to or behind the driver, or one of a helicopter's doors. Below 0 there is none.
static s32 FindSeat(PlayState* play, s32 peer, s32 door) {
    VehicleState* driver = &sAllTheirs[peer];
    s32 isHeli = driver->vehicle.type == VEHICLE_HELI;
    s32 taken = 0;
    s32 i;

    if (!driver->vehicle.exists || !driver->driving || (driver->leaving != 0) ||
        (driver->vehicle.sceneId != play->sceneId)) {
        return -1;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        if (RIDE_DRIVER(sAllTheirs[i].riding) == (peer + 1)) {
            taken |= 1 << RIDE_DOOR(sAllTheirs[i].riding);
        }
    }
    if (!isHeli) {
        return (taken == 0) ? 0 : -1; // There is only one other seat.
    }
    if (taken & (1 << door)) {
        door = (door == DOOR_LEFT) ? DOOR_RIGHT : DOOR_LEFT;
    }
    return (taken & (1 << door)) ? -1 : door;
}

static void CopyDriver(PlayState* play, Player* player) {
    VehicleState* driver = &sAllTheirs[sRide - 1];

    sCrashVelocity = sVehicle.body.velocity;
    sVehicle = driver->vehicle;
    sVehicle.crashed = false;
    sVehicle.floorPoly = NULL;
    sVehicle.floorBgId = BGCHECK_SCENE;
    GetFloor(play, &player->actor, sVehicle.pos.x, sVehicle.pos.y + 30.0f, sVehicle.pos.z, &sVehicle.floorPoly,
             &sVehicle.floorBgId);
}

static void TakeNextRide(void) {
    if (sHasNextRide) {
        sAllTheirs[sRide - 1] = sNextRide;
        sHasNextRide = false;
    }
}

static void StartRiding(PlayState* play, Player* player, s32 peer, s32 door, s32 isArriving) {
    sParked = sVehicle;
    sRide = peer + 1;
    sDoor = door;
    sContinueRide = 0;
    sHasDriver = true;
    sRideAge = 0;
    CopyDriver(play, player);
    StartDriving(play, player, isArriving);
    if (door != 0) {
        sDoorYaw = (s16)(sVehicle.yaw + (DOOR_SIDE(door) * 0x4000));
        sDoorPitch = 0x600;
        sDoorGun.yaw = 0;
        sDoorGun.pitch = 0x600;
        sDoorWait = 6;
    }
}

static void EndRide(void) {
    TakeNextRide();
    sVehicle = sParked;
    sRide = 0;
    sDoor = 0;
}

static void StopRiding(PlayState* play, Player* player) {
    StopDriving(play, player);
    EndRide();
}

// Goes along to wherever the driver goes.
static void FollowOut(PlayState* play, Player* player, s32 entrance) {
    Player_HandleExitsAndVoids(play, player, sVehicle.floorPoly, sVehicle.floorBgId);
    if (play->transitionTrigger != TRANS_TRIGGER_START) {
        play->nextEntrance = entrance;
        play->transitionTrigger = TRANS_TRIGGER_START;
        play->transitionType = TRANS_TYPE_FADE_BLACK;
        gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK;
    }
    sLeaving = true;
    sContinueRide = sRide;
    sContinueDoor = sDoor;
}

// A point on the gun, from the pin it turns on, to where that is as seen from the door
static void GetOnDoorGun(f32 y, f32 z, Vec3f* pos) {
    f32 out = (y * Math_SinS(sDoorGun.pitch)) + (z * Math_CosS(sDoorGun.pitch));

    pos->x = out * Math_SinS(sDoorGun.yaw);
    pos->y = DOOR_GUN_HEIGHT + (y * Math_CosS(sDoorGun.pitch)) - (z * Math_SinS(sDoorGun.pitch));
    pos->z = DOOR_GUN_OUT + (out * Math_CosS(sDoorGun.yaw));
}

static void GetDoorDir(Vec3f* dir) {
    s16 yaw = (s16)(s32)sDoorYaw;
    s16 pitch = (s16)(s32)sDoorPitch;

    dir->x = Math_SinS(yaw) * Math_CosS(pitch);
    dir->y = -Math_SinS(pitch);
    dir->z = Math_CosS(yaw) * Math_CosS(pitch);
}

// He sees it with his own eyes, because from any further back the helicopter itself would be in the way.
static void UpdateGunner(PlayState* play, Player* player) {
    static s32 sShakeSide = 1;
    Input* pad = CONTROLLER1(&play->state);
    VehicleBody* body = &sVehicle.body;
    f32 side = DOOR_SIDE(sDoor);
    f32 yaw;
    f32 pitch;
    f32 stickX;
    f32 stickY;
    f32 out;
    f32 left;
    s32 isHeld;
    s32 isStopped;
    DoorGun gun;
    Vec3f dir;
    Vec3f local;
    Vec3f eye;
    Vec3f at;
    Vec3f muzzle;

    sMouseLook[0] = sMouseLook[1] = 0.0f;
    Guns_ReadAim(&yaw, &pitch);
    sDoorYaw += yaw;
    if (sDoorYaw > 32767.0f) {
        sDoorYaw -= 65536.0f;
    } else if (sDoorYaw < -32768.0f) {
        sDoorYaw += 65536.0f;
    }
    sDoorPitch = CLAMP(sDoorPitch + pitch, -14000.0f, 14000.0f);

    // Only as far as the gun can turn in the door
    GetDoorDir(&dir);
    out = ((dir.x * body->left.x) + (dir.y * body->left.y) + (dir.z * body->left.z)) * side;
    left = ((dir.x * body->forward.x) + (dir.y * body->forward.y) + (dir.z * body->forward.z)) * -side;
    gun.yaw = Math_Atan2S(left, out);
    gun.pitch = -Math_Atan2S((dir.x * body->up.x) + (dir.y * body->up.y) + (dir.z * body->up.z), sqrtf(SQ(out) + SQ(left)));
    sDoorGun.yaw = CLAMP(gun.yaw, -DOOR_YAW_MAX, DOOR_YAW_MAX);
    sDoorGun.pitch = CLAMP(gun.pitch, DOOR_PITCH_UP, DOOR_PITCH_DOWN);
    isStopped = (sDoorGun.yaw != gun.yaw) || (sDoorGun.pitch != gun.pitch);

    Matrix_Push();
    SetSeatMatrix(sDoor);
    GetOnDoorGun(9.0f, -10.0f, &local);
    local.z = MAX(local.z, 25.5f); // Not inside
    Matrix_MultVec3f(&local, &eye);
    GetOnDoorGun(1.6f, 10.5f, &local);
    Matrix_MultVec3f(&local, &muzzle);
    if (isStopped) {
        GetOnDoorGun(0.0f, 0.0f, &local);
        Matrix_MultVec3f(&local, &at);
        GetOnDoorGun(0.0f, 1.0f, &local);
        Matrix_MultVec3f(&local, &dir);
        Math_Vec3f_Diff(&dir, &at, &dir);
        sDoorYaw = Math_Atan2S(dir.x, dir.z);
        sDoorPitch = -Math_Atan2S(dir.y, sqrtf(SQ(dir.x) + SQ(dir.z)));
        GetDoorDir(&dir);
    }
    Matrix_Pop();

    // Without the analog camera setting, the right stick also presses the C buttons.
    sTriggerAge = MIN(sTriggerAge + 1, 4);
    ReadCameraStick(&stickX, &stickY);
    isHeld = (GetTrigger(1, CHECK_BTN_ALL(pad->cur.button, BTN_R)) > 0.3f) ||
             (CHECK_BTN_ALL(pad->cur.button, BTN_CRIGHT) && (fabsf(stickX) < 0.3f) && (fabsf(stickY) < 0.3f));
    DECR(sDoorWait);
    if (isHeld && (sDoorWait == 0) && !IsMenuOpen() && IsSafeToAttack(play, player)) {
        sDoorWait = 2; // Ten a second, like those of the guards
        sShakeSide = -sShakeSide;
        Guns_FireDoorGun(play, player, &eye, &dir, &muzzle);
        eye.y += sShakeSide * 0.35f;
    }
    at.x = eye.x + (dir.x * 40.0f);
    at.y = eye.y + (dir.y * 40.0f);
    at.z = eye.z + (dir.z * 40.0f);
    ModCamera_Set(play, &at, &eye, 62.0f);
}

static void Passenger_Update(PlayState* play, Player* player) {
    Input* pad = CONTROLLER1(&play->state);
    VehicleState* driver = &sAllTheirs[sRide - 1];
    s32 isHere;
    s32 isBroken;
    DriveInput input;
    s32 i;

    TakeNextRide();
    isHere = driver->vehicle.exists && (driver->vehicle.sceneId == play->sceneId);
    bzero(&input, sizeof(input));
    input.gas = driver->gas;
    if (sLeaving) {
        sLeaveTime++;
        if (isHere && driver->driving) {
            CopyDriver(play, player);
        }
        PlacePlayer(play, player);
        UpdateSounds(play, player, &input);
        return;
    }
    if ((play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
        (player->csAction != PLAYER_CSACTION_NONE)) {
        StopRiding(play, player);
        return;
    }
    if (IsHeli() && !isHere && (sHasDriver || (GetHeight() > HELI_JUMP)) && (driver->isRagdoll || (GetHeight() > HELI_JUMP))) {
        // The pilot jumped out or crashed, or is gone.
        sCrashVelocity = sVehicle.body.velocity;
        sIsBailingOut = true;
        PlacePlayer(play, player);
        FallOff(play, player);
        EndRide();
        return;
    }
    // Together with the driver, when an explosion throws it over, or when his own health runs out
    isBroken = isHere && ((sHasDriver && driver->isRagdoll) || (!driver->driving && driver->vehicle.body.riderless));
    if (sVehicle.crashed || isBroken) {
        if (!sVehicle.crashed) {
            sCrashVelocity = sVehicle.body.velocity;
        }
        if (!sHasDriver && isBroken) {
            sCrashVelocity = driver->vehicle.body.velocity;
        }
        PlacePlayer(play, player);
        FallOff(play, player);
        EndRide();
        return;
    }
    for (i = 0; i < Link_GetUs(); i++) {
        isHere = isHere && (sAllTheirs[i].riding != (sRide | (sDoor << 4))); // Someone else was just before him.
    }
    // When the owner is somewhere else, it stays where he left it.
    sRideAge = (Link_GetFriend(sRide - 1) != NULL) ? (sRideAge + 1) : 0;
    if (!isHere || (sRideAge > 20) || (driver->vehicle.type != sVehicle.type)) {
        StopRiding(play, player); // It's gone, or he called another one.
        return;
    }
    if (sHasDriver != driver->driving) {
        sHasDriver = driver->driving;
        VehicleSound_StopEngine();
        VehicleEngine_Reset(&sEngine);
    }
    CopyDriver(play, player);
    if ((driver->leaving != 0) && (play->transitionTrigger == TRANS_TRIGGER_OFF)) {
        FollowOut(play, player, driver->leaving - 1);
    } else if (CHECK_BTN_ALL(pad->press.button, BTN_CLEFT) && !IsTextOpen(play) && !func_8082DA90(play)) {
        Actor_PlaySfx(&player->actor, NA_SE_EV_IRON_DOOR_OPEN);
        if (IsHeli() && (GetHeight() > HELI_JUMP)) {
            sIsBailingOut = true;
            sCrashVelocity = sVehicle.body.velocity;
            PlacePlayer(play, player);
            FallOff(play, player);
            EndRide();
            return;
        }
        StopRiding(play, player);
        return;
    }
    PlacePlayer(play, player);
    if (sHasDriver) {
        UpdateSounds(play, player, &input);
    }
    if (sDoor != 0) {
        UpdateGunner(play, player);
        return;
    }
    UpdateChaseCamera(play, CHECK_BTN_ALL(pad->cur.button, BTN_B));
}

// Gets in with someone who is driving. Returns whether he did.
static s32 TryRide(PlayState* play, Player* player) {
    Input* pad = CONTROLLER1(&play->state);
    s32 door;
    s32 i;

    if (sContinueRide != 0) {
        s32 isWalking = (player->stateFlags1 & (PLAYER_STATE1_20000000 | PLAYER_STATE1_8000000)) == PLAYER_STATE1_20000000;
        s32 isIdle = (play->csCtx.state == CS_STATE_IDLE) && (play->transitionTrigger != TRANS_TRIGGER_START) &&
                     ((CutsceneManager_GetCurrentCsId() == CS_ID_NONE) || IsEntranceShot(play)) &&
                     (player->actor.init == NULL) && (player->actor.draw != NULL) &&
                     (gSaveContext.save.saveInfo.playerData.health > 0);

        if (++sRideTimer > 300) {
            sContinueRide = 0;
        } else if (((door = FindSeat(play, sContinueRide - 1, sContinueDoor)) >= 0) && ((isWalking && isIdle) || IsPlayerReady(play, player))) {
            func_8085B384(player, play); // Don't walk
            player->csAction = PLAYER_CSACTION_NONE;
            StartRiding(play, player, sContinueRide - 1, door, true);
            SkipWalkingIn(play);
            ModCamera_Start(play);
            return true;
        }
    }
    if (!CHECK_BTN_ALL(pad->press.button, BTN_A) || (player->interactRangeActor != NULL) || (player->focusActor != NULL) ||
        !IsPlayerReady(play, player)) {
        return false;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        Vehicle* vehicle = &sAllTheirs[i].vehicle;
        f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &vehicle->pos);

        // The door on his side
        door = (((player->actor.world.pos.x - vehicle->pos.x) * vehicle->body.left.x) +
                ((player->actor.world.pos.z - vehicle->pos.z) * vehicle->body.left.z)) > 0.0f ? DOOR_LEFT : DOOR_RIGHT;
        door = FindSeat(play, i, door);
        // A little further than for one that is parked, because it moves.
        if ((door >= 0) && (fabsf(player->actor.world.pos.y - vehicle->pos.y) < 40.0f) &&
            (dist < (sSpecs[vehicle->type].sideDist + 40.0f)) &&
            // In a busy town there is always someone to talk to as well.
            ((player->talkActor == NULL) || (dist < player->talkActor->xzDistToPlayer) || (dist < sSpecs[vehicle->type].sideDist))) {
            player->talkActor = NULL;
            StartRiding(play, player, i, door, false);
            return true;
        }
    }
    return false;
}

static void Vehicle_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    Input* pad = CONTROLLER1(&play->state);
    DriveInput input;
    FlyInput fly;
    f32 gas;
    f32 brake;
    s32 isFiring = false;

    if (sRide != 0) {
        Passenger_Update(play, player);
        return;
    }
    sTriggerAge = MIN(sTriggerAge + 1, 4);
    brake = GetTrigger(0, CHECK_BTN_ALL(pad->cur.button, BTN_Z));
    gas = GetTrigger(1, CHECK_BTN_ALL(pad->cur.button, BTN_R));
    sGas = gas;
    bzero(&input, sizeof(input));

    input.stride = GetStride(player);
    input.rock = CLAMP(0.05f + (VehiclePose_GetLegGap(player->transformation) * 0.03f), 0.05f, 0.25f);

    bzero(&fly, sizeof(fly));
    fly.isManned = true;

    if (sLeaving) {
        sLeaveTime++;
        input.gas = Vehicle_GetSpeed() < 12.0f;
        if (IsHeli()) {
            fly.y = input.gas ? 0.6f : 0.0f;
            Fly(play, thisx, &fly);
        } else {
            Drive(play, thisx, &input);
        }
        PlacePlayer(play, player);
        UpdateSounds(play, player, &input);
        return;
    }

    UpdateArrival(play, player, (gas > 0.0f) || (brake > 0.0f));
    if (!sVehicle.exists || (play->csCtx.state != CS_STATE_IDLE) ||
        ((CutsceneManager_GetCurrentCsId() != CS_ID_NONE) && ((sEntranceShot == 0) || !IsEntranceShot(play))) ||
        (player->csAction != PLAYER_CSACTION_NONE)) {
        if (sVehicle.exists && (sArriveTime < 100)) {
            // A cutscene right after arriving: get back in when it's over.
            sContinueDriving = true;
            sContinueTimer = 3;
            sContinueSpeed = 0.0f;
        }
        StopDriving(play, player);
        return;
    }

    if (sArriving) {
        input.gas = sVehicle.body.speed < sContinueSpeed;
        fly.y = input.gas ? 0.5f : 0.0f;
        fly.up = GetHeight() < 55.0f;
    } else if (!IsTextOpen(play) && (play->transitionTrigger != TRANS_TRIGGER_START)) {
        if (CHECK_BTN_ALL(pad->press.button, BTN_CLEFT) && !func_8082DA90(play) && (sEntranceShot == 0)) {
            Actor_PlaySfx(thisx, NA_SE_EV_IRON_DOOR_OPEN);
            if (IsHeli() && (GetHeight() > HELI_JUMP)) {
                sIsBailingOut = true;
                sCrashVelocity = sVehicle.body.velocity;
                FallOff(play, player);
                return;
            }
            StopDriving(play, player);
            return;
        }
        fly.x = CLAMP(pad->rel.stick_x / 60.0f, -1.0f, 1.0f);
        fly.y = CLAMP(pad->rel.stick_y / 60.0f, -1.0f, 1.0f);
        fly.up = gas;
        fly.down = brake;
        isFiring = CHECK_BTN_ALL(pad->cur.button, BTN_CRIGHT) != 0;
        fly.strafe = CHECK_BTN_ANY(pad->cur.button, BTN_A | BTN_CDOWN) != 0;
        VehiclePhysics_ReadStick(&sVehicle.body, pad->rel.stick_x / -60.0f, pad->rel.stick_y / -60.0f, &input);
        input.gas = gas;
        input.brake = brake;
        input.handbrake = CHECK_BTN_ANY(pad->cur.button, BTN_A | BTN_CDOWN) != 0;
    } else {
        input.brake = sVehicle.body.speed > 2.0f;
    }

    if (IsHeli()) {
        Fly(play, thisx, &fly);
    } else {
        Drive(play, thisx, &input);
    }

    if (sVehicle.crashed && (sHeliHealth > 0 || !IsHeli()) && (sArriving || func_8082DA90(play))) {
        // Nobody was steering, or could see where.
        sVehicle.crashed = false;
        sArriving = false;
    }
    if (sVehicle.crashed) {
        PlacePlayer(play, player);
        FallOff(play, player);
        return;
    }

    if (IsInDeepWater(play)) {
        Vec3f splash = sVehicle.pos;

        splash.y += 30.0f;
        EffectSsGSplash_Spawn(play, &splash, NULL, NULL, 1, 1200);
        Actor_PlaySfx(thisx, NA_SE_EV_BOMB_DROP_WATER);
        StopDriving(play, player);
        sVehicle.exists = false;
        return;
    }

    PlacePlayer(play, player);
    if (IsHeli()) {
        UpdateRockets(play, player, isFiring);
    }
    if (!sArriving) {
        UpdateAttack(play);
    }
    UpdateSounds(play, player, &input);
    UpdateChaseCamera(play, CHECK_BTN_ALL(pad->cur.button, BTN_B));

    // Loading zones and bottomless pits work like on foot.
    if ((!sOnEntrance || !IsOnExit(play)) && (!IsHeli() || (GetHeight() < HELI_LOW))) {
        Player_HandleExitsAndVoids(play, player, sVehicle.floorPoly, sVehicle.floorBgId);
    }
    if (play->transitionTrigger == TRANS_TRIGGER_START) {
        sArriving = false;
        sLeaving = true;
        sContinueDriving = true;
        sContinueSpeed = CLAMP(sVehicle.body.speed, 0.0f, 14.0f);
    }
}

// The knee and the ankle, as numbered in the skeleton
static const u8 sLegLimbs[4] = { 7, 8, 4, 5 };

typedef struct {
    Vec3s* pos[4];
    s16 length[4];
} SavedLegs;

// Makes the left and right leg longer until RestoreLegs.
static void StretchLegs(Player* player, f32* stretch, SavedLegs* saved) {
    s32 i;

    for (i = 0; i < 4; i++) {
        LodLimb* limb = Lib_SegmentedToVirtual(player->skelAnime.skeleton[sLegLimbs[i]]);

        saved->pos[i] = &limb->jointPos;
        saved->length[i] = limb->jointPos.x;
        limb->jointPos.x = (s16)(s32)(limb->jointPos.x * stretch[i / 2]);
    }
}

static void RestoreLegs(SavedLegs* saved) {
    s32 i;

    for (i = 0; i < 4; i++) {
        saved->pos[i]->x = saved->length[i];
    }
}

// Draws the player with the joints as they are.
static void DrawPosed(Player* player, PlayState* play) {
    u32 flags = player->stateFlags3;

    // The game would still turn these limbs towards where he looked before getting in.
    bzero(&player->headLimbRot, sizeof(player->headLimbRot));
    bzero(&player->upperLimbRot, sizeof(player->upperLimbRot));
    player->upperLimbYawSecondary = 0;
    player->unk_AAA = 0;
    player->unk_AB8 = 0.0f;
    player->stateFlags3 |= PLAYER_STATE3_1; // Don't put the feet on the ground
    sPlayerDraw(&player->actor, play);
    player->stateFlags3 = flags;
}

// His arms and legs, for when the camera is where his eyes are
static void DrawOnlyLimbs(Player* player, PlayState* play) {
    static const u8 sHiddenLimbs[] = { PLAYER_LIMB_WAIST - 1, PLAYER_LIMB_HEAD - 1,   PLAYER_LIMB_HAT - 1,
                                       PLAYER_LIMB_COLLAR - 1, PLAYER_LIMB_SHEATH - 1, PLAYER_LIMB_TORSO - 1,
                                       // These would fill half of the view.
                                       PLAYER_LIMB_LEFT_SHOULDER - 1, PLAYER_LIMB_RIGHT_SHOULDER - 1 };
    static Gfx sNothing[] = { gsSPEndDisplayList() };
    LodLimb* limbs[ARRAY_COUNT(sHiddenLimbs)]; // Drawing him leaves another object selected, so they can't be looked up again.
    Gfx* models[ARRAY_COUNT(sHiddenLimbs)][2];
    u8 mask = player->currentMask;
    s32 i;
    s32 k;

    for (i = 0; i < ARRAY_COUNT(sHiddenLimbs); i++) {
        LodLimb* limb = Lib_SegmentedToVirtual(player->skelAnime.skeleton[sHiddenLimbs[i]]);

        limbs[i] = limb;
        models[i][0] = limb->dLists[0];
        models[i][1] = limb->dLists[1];
        // Those without a model have to stay that way, and the others have to keep one: that's how the game counts the matrices.
        for (k = 0; k < 2; k++) {
            if (limb->dLists[k] != NULL) {
                limb->dLists[k] = sNothing;
            }
        }
    }
    player->currentMask = PLAYER_MASK_NONE;
    DrawPosed(player, play);
    player->currentMask = mask;
    for (i = 0; i < ARRAY_COUNT(sHiddenLimbs); i++) {
        limbs[i]->dLists[0] = models[i][0];
        limbs[i]->dLists[1] = models[i][1];
    }
}

// Both hands are around the grips, so whatever he held before isn't there.
static void DrawGunner(Player* player, PlayState* play, s32 isOwn) {
    static Gfx* sNothing[4]; // For both levels of detail
    u8 leftType = player->leftHandType;
    u8 rightType = player->rightHandType;
    Gfx** left = player->leftHandDLists;
    Gfx** right = player->rightHandDLists;
    Gfx** sheath = player->sheathDLists;

    player->leftHandType = PLAYER_MODELTYPE_LH_CLOSED;
    player->rightHandType = PLAYER_MODELTYPE_RH_CLOSED;
    player->leftHandDLists = &gPlayerLeftHandClosedDLs[2 * player->transformation];
    player->rightHandDLists = &gPlayerRightHandClosedDLs[2 * player->transformation];
    if (isOwn) {
        player->sheathDLists = sNothing;
        DrawOnlyLimbs(player, play);
    } else {
        DrawPosed(player, play);
    }
    player->leftHandType = leftType;
    player->rightHandType = rightType;
    player->leftHandDLists = left;
    player->rightHandDLists = right;
    player->sheathDLists = sheath;
}

// Draws Link sitting in the seat, whatever his current animation is.
static void Rider_Draw(Actor* thisx, PlayState* play) {
    s32 isOwn = (sRide != 0) && !sIsTheirs && !sIsPassenger; // Our own Link, as a passenger
    s32 door = sIsPassenger ? sDrawnDoor : (isOwn ? sDoor : 0);
    Player* player = (Player*)thisx;
    f32 speed = thisx->speed;
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f axes[4] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Vec3f points[4];
    f32 origin[3];
    Vec3f pos;
    RiderPose pose;
    f32 stretch[2];
    SavedLegs legs;
    s32 i;

    if (sIsRagdoll) {
        Ragdoll_GetJoints(&sRagdoll, &thisx->world.pos, 0, player->skelAnime.jointTable);
        DrawPosed(player, play);
        return;
    }

    // Where the player is on the vehicle
    Matrix_MultVec3f(&zero, &pos);
    Matrix_Push();
    SetSeatMatrix(door);
    if (IsHeli() && (door == 0)) {
        Vec3f offset;

        GetPoseOffset(&offset);
        Matrix_Translate(offset.x, offset.y, offset.z, MTXMODE_APPLY);
    }
    for (i = 0; i < 4; i++) {
        Matrix_MultVec3f(&axes[i], &points[i]);
    }
    Matrix_Pop();
    for (i = 0; i < 3; i++) {
        origin[i] = ((pos.x - points[0].x) * (points[i + 1].x - points[0].x)) +
                    ((pos.y - points[0].y) * (points[i + 1].y - points[0].y)) +
                    ((pos.z - points[0].z) * (points[i + 1].z - points[0].z));
    }

    // Standing on the pegs during jumps
    pose.isGunner = false;
    if (door != 0) {
        SetGunnerPose(&pose, isOwn ? &sDoorGun : &sDrawnGun);
    }
    pose.isPassenger = sIsPassenger || ((sRide != 0) && !sIsTheirs);
    pose.isAlone = pose.isPassenger && (sIsPassenger ? !sDriving : !sHasDriver);
    if (!sIsPassenger) {
        sPegStand += (((sDriving && (sVehicle.body.airTime > 2)) ? 1.0f : 0.0f) - sPegStand) * 0.3f;
    }
    pose.isBike = sVehicle.type == VEHICLE_BIKE;
    pose.form = player->transformation;
    pose.steer = sDriving ? sVehicle.body.steer : 0.0f;
    pose.lean = sDriving ? sVehicle.body.lean : 0.0f;
    pose.stand = sPegStand;
    pose.feet = (sDriving && !pose.isPassenger && (sFeet > 0.02f)) ? sFeet : 0.0f;
    pose.walk = sVehicle.body.walk;
    pose.stride = GetStride(player);
    pose.groundNormal.x = sVehicle.body.left.y;
    pose.groundNormal.y = MAX(sVehicle.body.up.y, 0.3f);
    pose.groundNormal.z = sVehicle.body.forward.y;
    pose.groundHeight = sVehicle.body.pos.y - sVehicle.floorY - sSquat;
    pose.origin.x = origin[0];
    pose.origin.y = origin[1];
    pose.origin.z = origin[2];
    VehiclePose_Get(&pose, player->skelAnime.jointTable, stretch);

    thisx->speed = 3.0f; // Closes the hands
    StretchLegs(player, stretch, &legs);
    if (sDriving && (IsOurs() || ((sRide != 0) && !sIsTheirs))) {
        FocusView_Begin(play);
    }
    if (door != 0) {
        DrawGunner(player, play, isOwn);
    } else {
        sIsDrawingShooter = pose.isPassenger;
        DrawPosed(player, play);
        sIsDrawingShooter = false;
    }
    FocusView_End(play);
    RestoreLegs(&legs);
    thisx->speed = speed;
}

static void UpdateRiderDraw(Player* player) {
    s32 isRiding = sDriving || sIsRagdoll;

    if (isRiding && (player->actor.draw != NULL) && (player->actor.draw != Rider_Draw)) {
        sPlayerDraw = player->actor.draw;
        player->actor.draw = Rider_Draw;
    } else if (!isRiding && (player->actor.draw == Rider_Draw)) {
        player->actor.draw = sPlayerDraw;
    }
}

// Don't let the player walk through a parked vehicle.
static void PushPlayerOut(Player* player, VehicleSpec* spec) {
    f32 dist = spec->bodyRadius + 8.0f;
    s32 i;

    if (fabsf(player->actor.world.pos.y - sVehicle.pos.y) > 30.0f) {
        return;
    }
    for (i = -1; i <= 1; i++) {
        f32 offset = (i < 0) ? spec->bodyRear : ((i > 0) ? spec->bodyFront : 0.0f);
        f32 dx = player->actor.world.pos.x - (sVehicle.pos.x + (Math_SinS(sVehicle.yaw) * offset));
        f32 dz = player->actor.world.pos.z - (sVehicle.pos.z + (Math_CosS(sVehicle.yaw) * offset));
        f32 length = sqrtf(SQ(dx) + SQ(dz));

        if ((length < dist) && (length > 0.1f)) {
            f32 push = MIN(dist - length, 6.0f) / length;

            player->actor.world.pos.x += dx * push;
            player->actor.world.pos.z += dz * push;
        }
    }
}

static s32 IsMoving(void) {
    VehicleBody* body = &sVehicle.body;

    if (IsHeli()) {
        return !sVehicle.onGround || (sVehicle.rotor > 0.0f) || (Vehicle_GetSpeed() > 0.3f);
    }
    return !sVehicle.onGround || (Vehicle_GetSpeed() > 0.3f) || (fabsf(body->velocity.y) > 0.5f) ||
           ((SQ(body->spin.x) + SQ(body->spin.y) + SQ(body->spin.z)) > SQ(0.02f)) ||
           ((body->frontTouches == 0) && (body->bodyTouches == 0));
}

// Bombs of the game itself. Those of the army and the grenade launcher have already said so.
static void FindBlasts(PlayState* play) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_EXPLOSIVES].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_EN_BOM) && (actor->update != NULL) && (actor->params == BOMB_TYPE_EXPLOSION)) {
            Vehicle_Blast(play, &actor->world.pos, ((EnBom*)actor)->isPowderKeg ? 130.0f : 85.0f,
                          !Army_IsBlast(play, actor));
        }
    }
}

// Whoever is in the way of a car that flies through the air gets hurt.
static void UpdateThrown(PlayState* play, Player* player) {
    VehicleSpec* spec = &sSpecs[sVehicle.type];
    f32 speed = Vehicle_GetSpeed();

    if (!sIsThrown || IsHeli()) {
        return;
    }
    if (!IsMoving()) {
        sIsThrown = false;
        return;
    }
    if (sIsThrown == 2) {
        UpdateAttack(play); // Like running into them, so it's the player's fault.
    }
    if ((speed > 6.0f) && !sIsRagdoll && (player->invincibilityTimer == 0) && !Vest_IsActive() &&
        (gSaveContext.save.saveInfo.playerData.health > 0) &&
        (fabsf(player->actor.world.pos.y - sVehicle.pos.y) < 45.0f) &&
        (Math_Vec3f_DistXZ(&player->actor.world.pos, &sVehicle.pos) < (spec->bodyRadius + 20.0f)) &&
        (((player->actor.world.pos.x - sVehicle.pos.x) * sVehicle.body.velocity.x) +
             ((player->actor.world.pos.z - sVehicle.pos.z) * sVehicle.body.velocity.z) >
         0.0f)) {
        func_800B8D50(play, NULL, 7.0f, Vehicle_GetMoveYaw(), 6.0f, 8);
    }
}

// The D-Pad belongs to the mod that puts masks and the ocarina on it, so a quick call is L and C-Down instead.
s32 Vehicle_IsCallHeld(Input* input) {
    return !sDriving && IsEnabled() && CHECK_BTN_ALL(input->cur.button, BTN_L);
}

static s32 CheckCall(Input* input) {
    static s16 sMapWasOff;
    s32 isCalled;

    if (!Vehicle_IsCallHeld(input)) {
        return false;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_L)) {
        sMapWasOff = R_MINIMAP_DISABLED;
    }
    isCalled = CHECK_BTN_ALL(input->press.button, BTN_CDOWN);
    // Whatever is on C-Down stays in his pocket meanwhile.
    input->press.button &= ~BTN_CDOWN;
    input->cur.button &= ~BTN_CDOWN;
    if (isCalled) {
        R_MINIMAP_DISABLED = sMapWasOff; // L alone turns the map on or off.
    }
    return isCalled;
}

// It is there right after the last note, while Link still puts the ocarina away.
void Vehicle_OnSong(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if ((player == NULL) || sDriving || sIsRagdoll || sContinueDriving || (player->rideActor != NULL)) {
        return;
    }
    if (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) {
        Summon(play, player);
    }
}

void Vehicle_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Input* pad = CONTROLLER1(&play->state);
    s32 isCalled;

    if ((player == NULL) || sDriving) {
        return;
    }
    isCalled = CheckCall(pad);
    if (!IsEnabled()) {
        sVehicle.exists = false;
        sContinueDriving = false;
        return;
    }

    if (IsHere(play)) {
        FindBlasts(play);
    }
    // Roll on after getting out of a moving vehicle.
    if (IsHere(play) && IsMoving()) {
        DriveInput input;

        bzero(&input, sizeof(input));
        input.handbrake = Vehicle_GetSpeed() < 4.0f;
        if (IsHeli()) {
            FlyInput fly;

            bzero(&fly, sizeof(fly));
            Fly(play, &player->actor, &fly);
            if (sVehicle.crashed) {
                sVehicle.exists = false;
                Army_DropHelicopter(play, &sVehicle.pos, &sVehicle.body.velocity, sVehicle.yaw, sHeliIsArmy);
            }
        } else {
            Drive(play, &player->actor, &input);
        }
        sVehicle.crashed = false;
        // Into the water, or over an edge without anything below
        if (IsInDeepWater(play) || (sVehicle.pos.y < (player->actor.world.pos.y - 4000.0f))) {
            sVehicle.exists = false;
        }
    }
    UpdateThrown(play, player);

    if (sIsRagdoll) {
        return;
    }
    if (!sContinueDriving && TryRide(play, player)) {
        return;
    }
    if (sContinueDriving) {
        if (TryArrive(play, player)) {
            sContinueDriving = false;
        } else if (IsPlayerReady(play, player)) {
            s32 type = sVehicle.type;

            sContinueDriving = false;
            if ((type == VEHICLE_HELI) &&
                !HasRoomToFly(play, &player->actor.world.pos, player->actor.shape.rot.y)) {
                return;
            }
            SpawnVehicle(play, player, type, &player->actor.world.pos, player->actor.shape.rot.y);
            sVehicle.body.velocity.x = Math_SinS(sVehicle.yaw) * sContinueSpeed;
            sVehicle.body.velocity.z = Math_CosS(sVehicle.yaw) * sContinueSpeed;
            StartDriving(play, player, false);
        } else if (++sContinueTimer > 600) {
            sContinueDriving = false;
        }
        return;
    }

    if (isCalled && IsPlayerReady(play, player)) {
        sPendingCall = 1;
    }
    if (sPendingCall > 0) {
        sPendingCall--;
        if (IsPlayerReady(play, player)) {
            sPendingCall = 0;
            Summon(play, player);
            return;
        }
    }

    if (!IsHere(play)) {
        return;
    }
    if (CHECK_BTN_ALL(pad->press.button, BTN_A) && (player->talkActor == NULL) && (player->interactRangeActor == NULL) &&
        (player->focusActor == NULL) && (fabsf(player->actor.world.pos.y - sVehicle.pos.y) < 40.0f) &&
        (Math_Vec3f_DistXZ(&player->actor.world.pos, &sVehicle.pos) < (sSpecs[sVehicle.type].sideDist + 25.0f)) &&
        IsPlayerReady(play, player)) {
        StartDriving(play, player, false);
        return;
    }
    PushPlayerOut(player, &sSpecs[sVehicle.type]);
}

void Vehicle_OnPlayDestroy(PlayState* play) {
    if (sRide != 0) {
        sContinueRide = sLeaving ? sRide : 0;
        EndRide();
    } else {
        sContinueRide = 0;
    }
    sRideTimer = 0;
    sDriving = false;
    sIsRagdoll = false;
    sLeaving = false;
    sArriving = false;
    sPendingCall = 0;
    sContinueTimer = 0;
    VehicleSound_OnPlayDestroy();
    VehicleLights_OnPlayDestroy();
    // The level's data is about to be unloaded.
    sVehicle.floorPoly = NULL;
}

static void LoadScaledMatrix(GraphicsContext* gfxCtx, Gfx* parts) {
    OPEN_DISPS(gfxCtx);
    Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, parts);
    CLOSE_DISPS(gfxCtx);
}

// The reflections depend on how each surface is turned towards the camera.
void Vehicle_SetReflections(PlayState* play) {
    LookAt* lookAt = GRAPH_ALLOC(play->state.gfxCtx, sizeof(LookAt));
    Vec3f ahead;
    Vec3f right;
    Vec3f up;
    f32 length;

    ahead.x = play->view.at.x - play->view.eye.x;
    ahead.y = play->view.at.y - play->view.eye.y;
    ahead.z = play->view.at.z - play->view.eye.z;
    length = sqrtf(SQ(ahead.x) + SQ(ahead.y) + SQ(ahead.z));
    if (length < 0.01f) {
        length = 0.01f;
    }
    ahead.x /= length;
    ahead.y /= length;
    ahead.z /= length;
    length = sqrtf(SQ(ahead.x) + SQ(ahead.z));
    if (length < 0.01f) {
        length = 0.01f;
    }
    right.x = -ahead.z / length;
    right.y = 0.0f;
    right.z = ahead.x / length;
    up.x = (right.y * ahead.z) - (right.z * ahead.y);
    up.y = (right.z * ahead.x) - (right.x * ahead.z);
    up.z = (right.x * ahead.y) - (right.y * ahead.x);

    bzero(lookAt, sizeof(LookAt));
    lookAt->l[0].l.dir[0] = right.x * 120.0f;
    lookAt->l[0].l.dir[1] = right.y * 120.0f;
    lookAt->l[0].l.dir[2] = right.z * 120.0f;
    // The sky is at the top of the picture.
    lookAt->l[1].l.dir[0] = up.x * -120.0f;
    lookAt->l[1].l.dir[1] = up.y * -120.0f;
    lookAt->l[1].l.dir[2] = up.z * -120.0f;

    OPEN_DISPS(play->state.gfxCtx);
    gSPLookAt(POLY_OPA_DISP++, lookAt);
    CLOSE_DISPS(play->state.gfxCtx);
}

#define FORK_ANGLE DEG_TO_BINANG(22.0f)
#define STAND_ANGLE DEG_TO_BINANG(110.7f)

static Vec3f sStandHinge = { 0.898f, 0.437f, 0.059f };

// From further away, versions with the smallest details joined together look the same. The thin lines between the panels of
// the car can be seen for longer, so that one only has a version for far away.
#define FAR_DIST 500.0f
#define TINY_DIST 1500.0f
#define CAR_TINY_DIST 1800.0f
#define PART(name) ((dist > TINY_DIST) ? name##_tiny_dl : (dist > FAR_DIST) ? name##_far_dl : name##_dl)
#define CAR_PART(name) ((dist > CAR_TINY_DIST) ? name##_tiny_dl : name##_dl)

static void DrawParts(PlayState* play, s32 type, f32 steer, s16 frontSpin, s16 rearSpin, const f32* rise,
                      s32 braking) {
    const VehiclePhysicsSpec* physics = &gVehiclePhysics[type];
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    MtxF body;
    Vec3f pos;
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Lights* lights;
    s16 steerAngle = RAD_TO_BINANG(steer);
    f32 dist;
    s32 i;

    Matrix_Get(&body);
    Matrix_MultVec3f(&zero, &pos);
    if (!sDriving && !Camera_CanSee(play, &pos, 150.0f, 12000.0f)) {
        return;
    }
    dist = Math_Vec3f_DistXYZ(&play->view.eye, &pos);
    lights = LightContext_NewLights(&play->lightCtx, gfxCtx);
    Lights_BindAll(lights, play->lightCtx.listHead, &pos, play);
    Lights_Draw(lights, gfxCtx);

    OPEN_DISPS(gfxCtx);

    Gfx_SetupDL25_Opa(gfxCtx);
    Vehicle_SetReflections(play);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);

    LoadScaledMatrix(gfxCtx, (type == VEHICLE_CAR) ? CAR_PART(body_car) : PART(body_bike));
    if (type == VEHICLE_CAR) {
        gSPDisplayList(POLY_OPA_DISP++, glow_car_dl);
    }

    // The brake light shines in the dark.
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, braking ? 255 : 120, braking ? 40 : 0, braking ? 30 : 0, 255);
    gSPDisplayList(POLY_OPA_DISP++, (type == VEHICLE_CAR) ? brake_car_dl : brake_bike_dl);

    if (type == VEHICLE_BIKE) {
        // The fork, headlight, front wheel and handlebars turn together around the slanted steering head.
        Matrix_Put(&body);
        Matrix_Translate(0.0f, 27.4f, 9.5f, MTXMODE_APPLY);
        Matrix_RotateXS(-FORK_ANGLE, MTXMODE_APPLY);
        Matrix_Translate(0.0f, rise[0], 0.0f, MTXMODE_APPLY);
        Matrix_RotateYS(steerAngle, MTXMODE_APPLY);
        Matrix_RotateXS(FORK_ANGLE, MTXMODE_APPLY);
        Matrix_Translate(0.0f, -27.4f, -9.5f, MTXMODE_APPLY);
        Matrix_Push();
        LoadScaledMatrix(gfxCtx, PART(fork_bike));
        gSPDisplayList(POLY_OPA_DISP++, glow_bike_dl);
        Matrix_Pop();
        Matrix_Translate(0.0f, 7.8f, physics->frontAxle, MTXMODE_APPLY);
        Matrix_RotateXS(frontSpin, MTXMODE_APPLY);
        LoadScaledMatrix(gfxCtx, PART(wheelF_bike));

        Matrix_Put(&body);
        Matrix_Translate(0.0f, physics->wheelRadius + rise[1], physics->rearAxle, MTXMODE_APPLY);
        Matrix_RotateXS(rearSpin, MTXMODE_APPLY);
        LoadScaledMatrix(gfxCtx, PART(wheelR_bike));

        // The side stand swings back and in against the swingarm.
        Matrix_Put(&body);
        Matrix_Translate(4.4f, 7.8f, -5.2f, MTXMODE_APPLY);
        Matrix_RotateAxisS((s16)(sStand * STAND_ANGLE), &sStandHinge, MTXMODE_APPLY);
        Matrix_Translate(-4.4f, -7.8f, 5.2f, MTXMODE_APPLY);
        LoadScaledMatrix(gfxCtx, stand_bike_dl);
    } else {
        for (i = 0; i < 4; i++) {
            s32 isFront = i < 2;

            Matrix_Put(&body);
            Matrix_Translate((i & 1) ? physics->wheelX : -physics->wheelX, physics->wheelRadius + rise[i],
                             isFront ? physics->frontAxle : physics->rearAxle, MTXMODE_APPLY);
            if (isFront) {
                Matrix_RotateYS(steerAngle, MTXMODE_APPLY);
            }
            Matrix_RotateXS(isFront ? frontSpin : rearSpin, MTXMODE_APPLY);
            LoadScaledMatrix(gfxCtx, CAR_PART(wheel_car));
        }
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);

    if (type == VEHICLE_CAR) {
        Gfx_SetupDL25_Xlu(gfxCtx);
        gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK);
        gDPSetCombineLERP(POLY_XLU_DISP++, PRIMITIVE, 0, SHADE, 0, 0, 0, 0, PRIMITIVE, 0, 0, 0, COMBINED, 0, 0, 0,
                          COMBINED);
        gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 70, 100, 130, 110);
        Matrix_Put(&body);
        Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
        gSPDisplayList(POLY_XLU_DISP++, glass_car_dl);
        gDPPipeSync(POLY_XLU_DISP++);
        gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK);
    }

    CLOSE_DISPS(gfxCtx);
}

static void DrawShadow(PlayState* play) {
    f32 height = sVehicle.pos.y - sVehicle.floorY;
    MtxF mtx;

    if ((sVehicle.floorPoly == NULL) || (height > (IsHeli() ? 900.0f : 200.0f))) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0,
                      COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, (u8)(170.0f * (1.0f - (CLAMP(height, 0.0f, 150.0f) / 200.0f))));
    func_800C0094(sVehicle.floorPoly, sVehicle.pos.x, sVehicle.floorY, sVehicle.pos.z, &mtx);
    Matrix_Put(&mtx);
    Matrix_RotateYS(sVehicle.yaw, MTXMODE_APPLY);
    if (sVehicle.type == VEHICLE_CAR) {
        Matrix_Scale(0.5f, 1.0f, 1.0f, MTXMODE_APPLY);
    } else if (IsHeli()) {
        Matrix_Scale(0.8f, 1.0f, 1.35f, MTXMODE_APPLY);
    } else {
        Matrix_Scale(0.13f, 1.0f, 0.4f, MTXMODE_APPLY);
    }
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, gCircleShadowDL);
    CLOSE_DISPS(play->state.gfxCtx);
}

// Where the guns in the doors of the one being drawn point, if anyone sits there
static void GetDoorGuns(DoorGun* guns) {
    s32 owner = (sIsTheirs ? gLinkPeer : Link_GetUs()) + 1;
    s32 i;

    bzero(guns, 2 * sizeof(DoorGun));
    for (i = 0; i < LINK_PEERS; i++) {
        s32 door = RIDE_DOOR(sAllTheirs[i].riding);

        if ((RIDE_DRIVER(sAllTheirs[i].riding) == owner) && (door != 0) && (door <= DOOR_RIGHT)) {
            guns[door - 1].yaw = (s16)(s32)sAllTheirs[i].feet;
            guns[door - 1].pitch = (s16)(s32)sAllTheirs[i].pegStand;
        }
    }
    if ((sRide == owner) && (sDoor != 0)) {
        guns[sDoor - 1] = sDoorGun;
    }
}

static void DrawVehicle(PlayState* play) {
    f32 wheelRise[VEHICLE_MAX_WHEELS];
    s32 i;

    if (!IsHere(play)) {
        if (IsOurs()) {
            VehicleLights_Stop(play);
        }
        return;
    }
    // Coming back to an area where it was left behind
    if ((sVehicle.floorPoly == NULL) && (GET_PLAYER(play) != NULL)) {
        CollisionPoly* poly = NULL;
        s32 bgId = BGCHECK_SCENE;
        f32 floorY = GetFloor(play, &GET_PLAYER(play)->actor, sVehicle.pos.x, sVehicle.pos.y + 30.0f, sVehicle.pos.z,
                              &poly, &bgId);

        if (floorY > BGCHECK_Y_MIN) {
            sVehicle.floorPoly = poly;
            sVehicle.floorBgId = bgId;
            sVehicle.floorY = floorY;
        }
    }

    for (i = 0; i < VEHICLE_MAX_WHEELS; i++) {
        wheelRise[i] = sVehicle.body.wheelRise[i] + (sDriving ? sSquat : 0.0f);
    }
    // Down only when the motorcycle is parked: not under a rider, and not while it is still rolling or falling.
    Math_StepToF(&sStand, (sDriving || (fabsf(sVehicle.body.speed) > 1.0f) || (fabsf(sVehicle.body.left.y) > 0.3f)) ? 1.0f : 0.0f,
                 0.25f);

    Matrix_Push();
    DrawShadow(play);
    SetBodyMatrix();
    if (sDriving && IsOurs()) {
        FocusView_Begin(play);
    }
    if (IsHeli()) {
        DoorGun guns[2];

        if (IsOurs()) {
            VehicleLights_Stop(play);
        }
        GetDoorGuns(guns);
        Army_DrawHelicopter(play, &sVehicle.pos, (s16)(s32)sVehicle.rotorAngle,
                            (s16)(s32)(sVehicle.rotorAngle * 3.0f), sHeliIsArmy, guns);
    } else {
        if (IsOurs()) {
            VehicleLights_Draw(play, sVehicle.type == VEHICLE_BIKE, sDriving, sVehicle.body.steer, sVehicle.braking);
        }
        DrawParts(play, sVehicle.type, sVehicle.body.steer, (s16)(s32)sVehicle.frontSpin,
                  (s16)(s32)sVehicle.rearSpin, wheelRise, sVehicle.braking);
    }
    FocusView_End(play);
    Matrix_Pop();
}

void Vehicle_Draw(PlayState* play) {
    if (sRide != 0) {
        // The one he sits in is drawn as the other player's, and this one is parked.
        Vehicle ride = sVehicle;
        f32 squat = sSquat;

        sVehicle = sParked;
        sDriving = false;
        sSquat = 0.0f;
        DrawVehicle(play);
        sParked = sVehicle;
        sVehicle = ride;
        sDriving = true;
        sSquat = squat;
        return;
    }
    DrawVehicle(play);
}

void Vehicle_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player != NULL) {
        UpdateRiderDraw(player);
    }
}

// For the army

static void PushParked(PlayState* play, f32 dx, f32 dz) {
    Vec3f from = sVehicle.body.pos;
    Vec3f to = from;
    Vec3f hit;
    CollisionPoly* poly = NULL;
    f32 floorY;
    s32 bgId;

    from.y += 25.0f;
    to.x += dx * 4.0f;
    to.y += 25.0f;
    to.z += dz * 4.0f;
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        return;
    }
    floorY = GetFloor(play, &GET_PLAYER(play)->actor, sVehicle.pos.x + dx, sVehicle.pos.y + 30.0f, sVehicle.pos.z + dz,
                      &poly, &bgId);
    if ((floorY <= BGCHECK_Y_MIN) || (fabsf(floorY - sVehicle.floorY) > 20.0f)) {
        return;
    }
    sVehicle.body.pos.x += dx;
    sVehicle.body.pos.y += floorY - sVehicle.floorY;
    sVehicle.body.pos.z += dz;
    sVehicle.pos.x += dx;
    sVehicle.pos.y += floorY - sVehicle.floorY;
    sVehicle.pos.z += dz;
    sVehicle.floorY = floorY;
    sVehicle.floorPoly = poly;
    sVehicle.floorBgId = bgId;
}

// Something heavy is in the way, or pushes the vehicle aside.
void Vehicle_Push(PlayState* play, Vec3f* pos, f32 radius, f32 speed) {
    VehicleBody* body = &sVehicle.body;
    f32 dx;
    f32 dz;
    f32 dist;
    f32 depth;

    if (!IsHere(play) || (sRide != 0) || (fabsf(body->pos.y - pos->y) > 60.0f)) {
        return;
    }
    dx = body->pos.x - pos->x;
    dz = body->pos.z - pos->z;
    dist = sqrtf(SQ(dx) + SQ(dz));
    depth = radius + ((sVehicle.type == VEHICLE_BIKE) ? 12.0f : 34.0f) - dist;
    if ((depth <= 0.0f) || (dist < 1.0f)) {
        return;
    }
    dx /= dist;
    dz /= dist;
    depth = MIN(depth, 12.0f);
    if (!sDriving) {
        PushParked(play, dx * depth, dz * depth);
        return;
    }
    body->pos.x += dx * depth;
    body->pos.z += dz * depth;
    if (IsHeli()) {
        sVehicle.pos.x += dx * depth;
        sVehicle.pos.z += dz * depth;
    }
    Bump(&GET_PLAYER(play)->actor, 0.0f, dx, dz);
    body->velocity.x += dx * fabsf(speed) * 0.5f;
    body->velocity.z += dz * fabsf(speed) * 0.5f;
}

// Every explosion only counts once, whoever finds it first.
static s32 IsKnownBlast(PlayState* play, Vec3f* pos) {
    s32 i;

    for (i = 0; i < MAX_BLASTS; i++) {
        if (((play->gameplayFrames - sBlasts[i].frame) < 14) && (Math_Vec3f_DistXYZ(&sBlasts[i].pos, pos) < 20.0f)) {
            return true;
        }
    }
    sBlasts[sNextBlast].pos = *pos;
    sBlasts[sNextBlast].frame = play->gameplayFrames;
    sNextBlast = (sNextBlast + 1) % MAX_BLASTS;
    return false;
}

// Nobody sits in it, so it goes tumbling through the air and stays the way it lands. Getting in puts it upright again.
static void ThrowParked(PlayState* play, f32 dx, f32 dz, f32 force, s32 isPlayers) {
    VehicleBody* body = &sVehicle.body;
    f32 dist = sqrtf(SQ(dx) + SQ(dz));
    f32 light = (sVehicle.type == VEHICLE_BIKE) ? 1.3f : 1.0f;

    if (dist < 8.0f) {
        // Right below it
        s16 angle = (s16)Rand_CenteredFloat(65535.0f);

        dx = Math_SinS(angle) * 0.4f;
        dz = Math_CosS(angle) * 0.4f;
    } else {
        dx /= dist;
        dz /= dist;
    }
    sVehicle.onGround = false;
    if (IsHeli()) {
        body->velocity.x += dx * 7.0f * force;
        body->velocity.y += 7.0f * force;
        body->velocity.z += dz * 7.0f * force;
        HurtHeli(1 + (s32)(force * 6.0f));
        return;
    }
    if (!sIsThrown) {
        Collider_InitAndSetCylinder(play, &sAttack, &GET_PLAYER(play)->actor, &sAttackInit);
    }
    sIsThrown = isPlayers ? 2 : 1;
    body->riderless = true;
    body->stuckTime = 0;
    body->velocity.x += dx * 11.0f * force;
    body->velocity.y = MAX(body->velocity.y, 0.0f) + (15.0f * force * ((light + 1.0f) * 0.5f));
    body->velocity.z += dz * 11.0f * force;
    // The top goes first.
    body->spin.x += ((dz * 0.17f) + Rand_CenteredFloat(0.1f)) * force * light;
    body->spin.y += Rand_CenteredFloat(0.16f) * force * light;
    body->spin.z += ((-dx * 0.17f) + Rand_CenteredFloat(0.1f)) * force * light;
}

// An explosion throws the car up, and the rider off the bike.
void Vehicle_Blast(PlayState* play, Vec3f* pos, f32 radius, s32 isPlayers) {
    VehicleBody* body = &sVehicle.body;
    f32 dx;
    f32 dy;
    f32 dz;
    f32 dist;
    f32 force;

    // What happens to someone else's is up to them.
    if (!IsHere(play) || (sRide != 0) || (sDriving && (sArriving || sLeaving)) || IsKnownBlast(play, pos)) {
        return;
    }
    dx = body->pos.x - pos->x;
    dy = body->pos.y - pos->y;
    dz = body->pos.z - pos->z;
    dist = sqrtf(SQ(dx) + SQ(dy) + SQ(dz));
    if (dist > (radius + 25.0f)) {
        return;
    }
    dist = MAX(dist, 1.0f);
    force = 1.0f - (0.5f * dist / (radius + 25.0f));
    if (!sDriving) {
        ThrowParked(play, dx, dz, force * ((radius > 100.0f) ? 1.15f : 1.0f), isPlayers);
        return;
    }
    body->velocity.x += (dx / dist) * 9.0f * force;
    body->velocity.y += 10.0f * force;
    body->velocity.z += (dz / dist) * 9.0f * force;
    body->spin.x += Rand_CenteredFloat(0.12f) * force;
    body->spin.z += Rand_CenteredFloat(0.16f) * force;
    if (IsHeli()) {
        sVehicle.roll += (s16)Rand_CenteredFloat(0x2000 * force);
        sVehicle.pitch += (s16)Rand_CenteredFloat(0x1800 * force);
        HurtHeli(1 + (s32)(force * 4.0f));
    }
    if ((sVehicle.type == VEHICLE_BIKE) && !sVehicle.crashed) {
        sVehicle.crashed = true;
        sCrashVelocity = body->velocity;
    }
}

// Out of health. He can only die on foot.
// A hard hit throws him off his motorcycle, also when he sits behind someone. yaw is where it pushes him.
s32 Vehicle_KnockOff(s16 yaw, f32 push) {
    if (!sDriving || sIsRagdoll || sArriving || sLeaving || sVehicle.crashed || (sVehicle.type != VEHICLE_BIKE)) {
        return false;
    }
    sVehicle.crashed = true;
    sCrashVelocity = sVehicle.body.velocity;
    sCrashVelocity.x = (sCrashVelocity.x * 0.7f) + (Math_SinS(yaw) * push);
    sCrashVelocity.y += 2.0f;
    sCrashVelocity.z = (sCrashVelocity.z * 0.7f) + (Math_CosS(yaw) * push);
    return true;
}

void Vehicle_Eject(void) {
    if (sDriving && !sVehicle.crashed) {
        gSaveContext.save.saveInfo.playerData.health = 1;
        sVehicle.crashed = true;
        sCrashVelocity = sVehicle.body.velocity;
        sCrashVelocity.y += 7.0f;
    }
}

s32 Vehicle_CanHijack(Player* player) {
    return IsEnabled() && !sDriving && !sIsRagdoll && (gSaveContext.save.saveInfo.playerData.health > 0) &&
           (player->actor.init == NULL);
}

// The player has climbed in. The helicopter hangs in the air and takes the place of the last vehicle.
void Vehicle_Hijack(PlayState* play, Player* player, Vec3f* pos, Vec3f* velocity, s16 yaw, s32 isArmy) {
    SpawnVehicle(play, player, VEHICLE_HELI, pos, yaw);
    sVehicle.pos = *pos;
    sVehicle.onGround = false;
    sVehicle.body.velocity = *velocity;
    PlaceHeliBody();
    sHeliHealth = HELI_HEALTH;
    sHeliIsArmy = isArmy;
    sRockets = MAX_ROCKETS;
    sRocketWait = 10;
    sPendingCall = 0;
    sContinueDriving = false;
    func_8085B384(player, play); // Let go of everything
    StartDriving(play, player, false);
    PlacePlayer(play, player);
}

void Vehicle_SetupModels(PlayState* play, Vec3f* pos) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Lights* lights = LightContext_NewLights(&play->lightCtx, gfxCtx);

    Lights_BindAll(lights, play->lightCtx.listHead, pos, play);
    Lights_Draw(lights, gfxCtx);
    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL25_Opa(gfxCtx);
    Vehicle_SetReflections(play);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(gfxCtx);
}

void Vehicle_DrawModel(GraphicsContext* gfxCtx, Gfx* model) {
    LoadScaledMatrix(gfxCtx, model);
}

// ---- Playing together ----

static void Swap(void) {
    static VehicleState sOwn;

    sOwn.vehicle = sVehicle;
    sOwn.driving = sDriving;
    sOwn.isRagdoll = sIsRagdoll;
    sOwn.isArmy = sHeliIsArmy;
    sOwn.feet = sFeet;
    sOwn.stand = sStand;
    sOwn.squat = sSquat;
    sOwn.pegStand = sPegStand;
    sOwn.gas = sTheirs.gas; // These stay where they are.
    sOwn.riding = sTheirs.riding;
    sOwn.leaving = sTheirs.leaving;
    sVehicle = sTheirs.vehicle;
    sDriving = sTheirs.driving;
    sIsRagdoll = sTheirs.isRagdoll;
    sHeliIsArmy = sTheirs.isArmy;
    sFeet = sTheirs.feet;
    sStand = sTheirs.stand;
    sSquat = sTheirs.squat;
    sPegStand = sTheirs.pegStand;
    sTheirs = sOwn;
    sIsTheirs = !sIsTheirs;
}

void Vehicle_Describe(PlayState* play) {
    static VehicleState sState;

    if (!IsHere(play) && !sIsRagdoll) {
        return;
    }
    sState.vehicle = (sRide != 0) ? sParked : sVehicle;
    sState.vehicle.floorPoly = NULL;
    sState.driving = sDriving && (sRide == 0);
    sState.riding = sRide | (sDoor << 4);
    sState.leaving = (sLeaving && (sRide == 0)) ? (play->nextEntrance + 1) : 0;
    sState.gas = sGas;
    sState.isRagdoll = sIsRagdoll;
    sState.isArmy = sHeliIsArmy;
    sState.feet = sFeet;
    sState.stand = sStand;
    sState.squat = sSquat;
    sState.pegStand = sPegStand;
    if (sDoor != 0) {
        sState.feet = sDoorGun.yaw;
        sState.pegStand = sDoorGun.pitch;
    }
    Link_AddShow(SHOW_VEHICLE, 0, &sState, sizeof(sState));
}

void Vehicle_Unsee(void) {
    VehicleState* state = &sTheirs;

    if ((sRide == (gLinkPeer + 1)) && !sHasDriver && !sLeaving) {
        return; // Someone still sits in it. Passenger_Update notices when it's really gone.
    }
    if (sRide == (gLinkPeer + 1)) {
        if (!sHasNextRide) {
            sNextRide = sTheirs;
            sHasNextRide = true;
        }
        state = &sNextRide;
    }
    state->vehicle.exists = false;
    state->driving = state->isRagdoll = false;
    state->riding = 0;
}

void Vehicle_See(u32* words, s32 size) {
    VehicleState* state = &sTheirs;

    if ((size != ((s32)sizeof(VehicleState) / 4)) || (((VehicleState*)words)->vehicle.type < 0) ||
        (((VehicleState*)words)->vehicle.type >= VEHICLE_TYPES)) {
        return;
    }
    if (sRide == (gLinkPeer + 1)) {
        state = &sNextRide;
        sHasNextRide = true;
        sRideAge = 0;
    }
    Link_Copy(state, words, size);
    state->vehicle.floorPoly = NULL; // Found again when it's drawn
}

void Vehicle_DrawFriend(PlayState* play) {
    for (gLinkPeer = 0; gLinkPeer < LINK_PEERS; gLinkPeer++) {
        if (sTheirs.vehicle.exists && (sTheirs.vehicle.sceneId == play->sceneId)) {
            Swap();
            DrawVehicle(play);
            Swap();
        }
    }
    gLinkPeer = 0;
}

// Right on the seat, wherever his own game says he is and which way he faces: that's from another moment.
static void DrawOnSeat(Actor* actor, PlayState* play, s32 isPassenger, s32 door) {
    Vec3f seat;
    Vec3f pos;
    MtxF mtx;

    GetSeat(isPassenger, door, &seat);
    Matrix_Push();
    SetSeatMatrix(door);
    Matrix_Get(&mtx);
    Matrix_Translate(seat.x, seat.y, seat.z, MTXMODE_APPLY);
    Matrix_MultZero(&pos);
    Matrix_Scale(actor->scale.x, actor->scale.y, actor->scale.z, MTXMODE_APPLY);
    actor->world.pos.x = pos.x;
    actor->world.pos.y = sVehicle.pos.y;
    actor->world.pos.z = pos.z;
    actor->shape.yOffset = (pos.y - sVehicle.pos.y) / actor->scale.y;
    Matrix_MtxFToYXZRot(&mtx, &actor->shape.rot, false);
    actor->world.rot.y = sVehicle.yaw + ((door != 0) ? (DOOR_SIDE(door) * 0x4000) : 0);
    sDrawnDoor = door;
    sIsPassenger = isPassenger;
    Rider_Draw(actor, play);
    sIsPassenger = false;
    Matrix_Pop();
}

static s32 DrawPassenger(Actor* actor, PlayState* play) {
    s32 driver = RIDE_DRIVER(sTheirs.riding) - 1;
    s32 door = RIDE_DOOR(sTheirs.riding);
    s32 passenger = gLinkPeer;

    if ((driver < 0) || (driver >= LINK_PEERS) || (door > DOOR_RIGHT)) {
        return false;
    }
    if (door != 0) {
        sDrawnGun.yaw = (s16)(s32)sTheirs.feet;
        sDrawnGun.pitch = (s16)(s32)sTheirs.pegStand;
    }
    if (driver == Link_GetUs()) {
        if (!IsHere(play) || (sRide != 0)) {
            return false;
        }
        DrawOnSeat(actor, play, true, door);
        return true;
    }
    gLinkPeer = driver;
    if (sTheirs.vehicle.exists && (sTheirs.vehicle.sceneId == play->sceneId)) {
        Swap();
        DrawOnSeat(actor, play, true, door);
        Swap();
    } else {
        driver = -1;
    }
    gLinkPeer = passenger;
    return driver >= 0;
}

// Our own Link may be sitting in something right now, which has nothing to do with the other one.
void Vehicle_DrawFriendPlayer(Actor* actor, PlayState* play) {
    ActorFunc draw = GET_PLAYER(play)->actor.draw;
    ActorFunc saved = sPlayerDraw;

    if (draw == Rider_Draw) {
        draw = sPlayerDraw;
    }
    draw = Vest_GetPlayerDraw(GET_PLAYER(play), draw);
    if (draw == NULL) {
        return;
    }
    if (Vest_DrawFriend(actor, play, draw)) {
        return;
    }
    sPlayerDraw = draw;
    if (sTheirs.isRagdoll) {
        DrawPosed((Player*)actor, play);
    } else if (sTheirs.driving) {
        Swap();
        DrawOnSeat(actor, play, false, 0);
        Swap();
    } else if (!DrawPassenger(actor, play)) {
        draw(actor, play);
    }
    sPlayerDraw = saved;
}

s32 Vehicle_GetPose(Player* player) {
    if (!sIsRagdoll) {
        return false;
    }
    Ragdoll_GetJoints(&sRagdoll, &player->actor.world.pos, 0, player->skelAnime.jointTable);
    return true;
}
