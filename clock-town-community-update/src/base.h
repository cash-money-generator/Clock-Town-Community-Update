#ifndef BASE_H
#define BASE_H

#include "modding.h"
#include "global.h"

#define MAX_PIECES 10
#define FALL_AWAY 500.0f // How far something falls when there is no ground, before it is gone

typedef enum {
    NPC_STATE_NORMAL, // Behaves like in the original game
    NPC_STATE_PANIC,
    NPC_STATE_RETURNING,
    NPC_STATE_DYING,
    NPC_STATE_DOWNED,   // On their knees, waiting to be finished off
    NPC_STATE_EXECUTED, // Posed by executions.c
    NPC_STATE_FIGHT,    // Moved by guards.c
} NpcState;

typedef enum {
    DEATH_FALL_BACK,
    DEATH_FALL_FORWARD,
    DEATH_FALL_SIDEWAYS,
    DEATH_SPIN,
    DEATH_RANDOM_COUNT,
    DEATH_BLOWN_AWAY = DEATH_RANDOM_COUNT,
} DeathType;

typedef enum {
    SEVER_NONE,
    SEVER_ARM, // Something the NPC can survive
    SEVER_ANY,
    SEVER_HEAD,
    SEVER_HEAD_BURST, // Nothing is left of it
    SEVER_HALF, // Everything above the waist
    SEVER_CLEAVE, // From top to bottom
    SEVER_ALL, // Blown to pieces
    SEVER_NEAR, // What a bullet hit, see severPos. Only for players.
    SEVER_NEAR_BURST, // The same, and a head bursts
} SeverRequest;

#define KNEEL_DEPTH 0.24f // How far someone on their knees is down, compared to the height

// Which way a body is turned: it faces twist, and leans over towards yaw by spin.
typedef struct {
    s16 yaw;
    s16 spin;
    s16 twist;
} BodyTurn;

typedef struct {
    MtxF mtx; // Rotation and scale at the moment of the hit
    Vec3f pos;
    Vec3f velocity;
    Vec3f stumpPos; // Follows the body
    s16 yaw;
    s16 spin;
    s16 spinSpeed;
    s16 bleedTimer;
    u8 limb; // In the order in which the limbs are drawn
    u8 isHead;
    u8 isKicked;
    u8 isHalf;
    u8 isGone; // Only the stump is left
    u8 hasLanded;
    u8 isHeld; // By a Goron, who moves it
    s16 twist; // Only halves turn around themselves
    s16 twistSpeed;
    f32 limp; // 0 to 1
    f32 radius; // Of the wound
    Vec3f dir;  // From the body to the piece, when it came off
    f32 damage; // From bullets. At 1 nothing is left of it.
    u8 isToppling; // Came down, and still has to end up flat on the ground
} SeveredPiece;

// What to put back when an NPC has calmed down.
typedef struct {
    SkelAnime skelAnime;
    ActorFunc update;
    Vec3f pos;
    Vec3f velocity;
    Vec3s worldRot;
    Vec3s shapeRot;
    f32 yOffset;
    f32 gravity;
    f32 terminalVelocity;
    f32 speed;
    u32 flags;
    s16 animObjectId;
    u16 curl; // Which flags said that this Goron was curled up
    f32 curlOffset;
} SavedNpcState;

// Extra data attached to every actor. Zeroed by the runtime whenever an actor spawns.
typedef struct {
    s32 damageTaken;
    u32 lastHitFrame;
    u32 lastBloodFrame;
    u8 wasHit;
    u8 hasBled;
    u8 defeated;
    s16 timer;

    // Reactions
    u8 state;
    u8 deathType;
    u8 canAnimate;
    u8 hasRunAnimation;
    u8 isFloating;
    u8 canBleed;
    u8 burnIsFatal;
    u8 hasLanded;
    u8 bounces; // How often he still comes off the ground, after a kick down to it
    u8 hasPool;
    u8 isCounted; // As a death, before the body falls
    f32 kneel; // 0 to 1
    f32 lift;
    s16 tilt;
    s16 sway;
    s16 dimRadius;
    s16 dimHeight;
    s16 dimYShift;
    s16 cryTimer;
    s16 burnTimer;
    s16 runYaw;
    s16 hopPhase;
    s16 animObjectId;
    s32 fallAngle;
    s32 fallSpeed;
    Vec3s baseRot;
    f32 runSpeed;
    f32 fire;    // 0 to 1
    f32 charred; // 0 to 1
    f32 voicePitch;
    SkelAnime* skelAnime;
    ActorFunc originalDraw;
    SavedNpcState saved;

    u8 startle; // Frames until a bystander runs

    // Guards
    u8 isPosed; // The joints are set by guards.c instead of an animation
    u8 isSent;  // Only here because the player is wanted
    u8 guardMove;
    u8 guardFoot;
    u8 guardDodgeWait;
    s8 guardSide;
    s16 guardTimer;
    s16 guardWalk;
    f32 guardStride; // 1 when the legs only follow the steps
    f32 guardAside;  // How fast he steps
    f32 guardAhead;
    s16 guardLost;
    s16 guardTime;
    s16 jointSpeed[17 * 3];
    u8 wasWanted;
    u8 isRagdoll;
    f32 ragdollImpact; // Speed of the hardest hit during the last update
    Vec3f guardShaft;
    Vec3f guardPoint;

    // Dismemberment
    u8 severRequest;
    Vec3f severPos; // Where the bullet hit, seen from the actor's position
    u8 pieceCount;
    u8 isHalved;
    u8 bites;
    u8 isEaten; // Only the loose pieces are left
    u8 headIsKicked;
    u32 lastPieceFrame;
    u32 drawnPieces;
    u8 isSkeletonKnown;
    u8 headLimb; // 0 if not known yet
    u32 headFrame; // When headPos was last updated, or 0
    Vec3f headPos;
    s16 headRoll;
    f32 limp; // 0 to 1
    u16 lastCry;

    // Bodies, see corpses.c
    u8 gibTimer; // Until nothing but the loose pieces is left
    u8 isPushed;
    f32 corpseDamage; // In bullets
    f32 twitch; // 0 to 1
    u32 bodyFrame; // When the ends were last updated, or 0
    Vec3f bodyEnds[2];
    Vec3f bodyPos; // Of the actor, at that moment
    SeveredPiece pieces[MAX_PIECES];

    // Cut in two from top to bottom, see flesh.c. The first half falls to the right of the cut, the second one to the left.
    u8 isCut;
    u8 cutTimer;
    u8 cutHasLanded[2];
    s16 cutYaw; // The way the blade went
    s16 cutAngle[2];
    s16 cutSpeed[2];
    f32 cutFall[2];
    Vec3f cutPos[2];
    Vec3s cutRot; // How they stood
    f32 cutYOffset;

    // Whoever ate a magic bean, see sprout.c
    u8 hasEatenBean;
    u8 isOnSprout; // A guard who fights one of these plants instead of the player
    u8 swellLimb;  // The chest, or 0 if not known yet. One more than its number.
    u8 holeState;
    s16 holeYaw;
    Vec3f holePos; // These three move along with the chest.
    Vec3f holeDir;
    Vec3f holeUp;

    // Who this is and where the body is kept, see respawn.c
    Vec3f spawnPos;
    Vec3s spawnRot;
    s16 spawnParams;
    s16 bodyIndex; // 0 if there is none
    u8 isSeen;
    u8 isRemembered;
    u8 isDoomed; // Died before

    u32 awayTime; // When nothing at all was drawn for them. See IsAway

    // Playing together, see link.c
    u8 linkPhase; // What the other game knows
    u8 linkBurns;
    u8 linkSever;
    u8 isTheirs; // The other one did this.
    s16 linkAge;
    s32 linkDamage;
    u32 linkSeed;

    // Where he lies, see corpse_link.c
    u8 lieOwner; // The player who decides, plus 1. 0 if nobody does yet
    u8 lieTouch; // How often someone moved him
    u8 lieStill;
    u8 lieIsSent;
    u8 lieArePiecesSent; // And how long ago, until they have been sent again
    u8 lieAsked;
    u8 lieWait; // For where the pieces lie in the game of the owner, after they moved here
    u32 lieSever[2]; // Limbs that came off in another game, and still have to here
    u8 lieIsGone;    // Everyone knows that there is nothing left of him.
    u8 lieIsWatched; // The next two are known.
    Vec3f liePos;
    Vec3s lieRot;

    // Only used by decapitated Bombers.
    u8 isHeadGone;
    f32 headDamage;
    u8 headReady; // Set once the body has been drawn, which is when the position of the neck is known.
    s16 headYaw;
    s16 headSpin;
    s16 headSpinSpeed;
    s16 headTwist; // Turned on the neck
    ActorFunc bomberDraw;
    MtxF severedMtx; // The Bomber's model matrix at the moment of the hit
    Vec3f severedNeckPos;
    Vec3f neckPos; // Follows the body as it falls
    Vec3f headOffset;
    Vec3f headVelocity;
} NpcData;

// Asking for a setting is slow, so every place that uses one only does it once per update.
s32 Setting_IsFresh(u32* time);
u32 Setting_Get_u32(const char* name); // Of the host, when playing together
double Setting_Get_double(const char* name);
#define GET_SETTING(type, name)                        \
    ({                                                 \
        static u32 sReadTime;                          \
        static __typeof__(Setting_Get_##type(name)) sValue;       \
                                                       \
        if (!Setting_IsFresh(&sReadTime)) {            \
            sValue = Setting_Get_##type(name);         \
        }                                              \
        sValue;                                        \
    })

NpcData* GetNpcData(Actor* actor);
void DrawWithOwnModel(Actor* actor, PlayState* play, ActorFunc draw);
void DetachNpcFromPlayer(Player* player, Actor* actor);
s32 Npc_Silence(Player* player, Actor* actor);
void Npc_UpdateSilenced(PlayState* play, Player* player);
void HideNpc(PlayState* play, Player* player, Actor* actor);
s32 IsPerson(Actor* actor);
// For someone who has just been moved to where there is no ground at all, which may be because a wall pushed him there. He
// goes back, but still falls down to whatever he was above.
void Npc_StayInLevel(PlayState* play, Actor* actor, const Vec3f* prevPos);
void DefeatNpc(PlayState* play, Player* player, Actor* actor);
s32 IsAttackable(Actor* actor, Player* player);
CutsceneEntry* CutsceneManager_GetCutsceneEntryImpl(s16 csId); // Of the game itself
s32 IsTextOpen(PlayState* play);
s32 IsSafeToAttack(PlayState* play, Player* player);

s32 Blood_IsEnabled(void);
void Blood_SpawnHit(PlayState* play, Vec3f* pos);
void Blood_SplashPlayer(PlayState* play, Vec3f* pos, f32 reach, s32 count, f32 size);
void Blood_SpawnDroplets(PlayState* play, Vec3f* pos, s32 count, f32 speedXZ, f32 speedY);
void Blood_ProcessHits(PlayState* play, CollisionCheckContext* colChkCtx);

void Splatter_Reset(void);
void Splatter_Forget(u32 time);
void Splatter_ForgetAll(void);
void Surface_Forget(void);
s32 Surface_LineTest(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit, CollisionPoly** poly, s32* bgId, s32 isShot,
                     s32* isDrawn);
s32 Surface_FitStain(PlayState* play, Vec3f* pos, Vec3f* normal, Vec3f* down, f32* size, f32* stretch);
f32 Surface_CropStain(PlayState* play, const Vec3f corners[4], f32 left[2][2]);
s32 Surface_IsSeenBetween(PlayState* play, const Vec3f* from, const Vec3f* to);
s32 Surface_IsInAir(PlayState* play, Vec3f* from, Vec3f* to, f32* dist, Vec3f* normal);
void Splatter_RemoveInside(Vec3f* min, Vec3f* max);
void Splatter_CheckStains(Vec3f* pos, f32 radius);
void Splatter_OnHole(Vec3f* pos, f32 radius); // There's a new hole, so nothing can be left hanging over it.
void Splatter_Spray(Vec3f* pos, s32 count, f32 speed, f32 up, f32 size);
void Splatter_Jet(Vec3f* pos, s16 yaw, s32 count, f32 speed, f32 up, f32 size);
void Splatter_Chunks(Vec3f* pos, s32 count, f32 speed);
void Splatter_WoodChunks(Vec3f* pos, s32 count, f32 speed);
void Splatter_ChunksOf(Actor* actor, Vec3f* pos, s32 count, f32 speed); // Meat or wood
void Splatter_Pool(PlayState* play, Vec3f* pos, f32 size);
void Splatter_Fine(Vec3f* pos, s32 count, f32 speed, f32 up); // Gone before they land
void Splatter_Exit(PlayState* play, Vec3f* pos, Vec3f* dir, f32 power, s32 isWood); // Behind someone who is shot
s32 Splatter_ScaleCount(s32 count);

// Holes, craters and things that break
s32 Destruction_IsEnabled(void);
void Juggling_PostUpdate(PlayState* play);
void Juggling_Draw(PlayState* play);
void Destruction_Reset(void);
void Destruction_Forget(u32 time);
void Destruction_ForgetAll(void);
s32 Destruction_GetTreeLength(Actor* actor); // 0 if it isn't a tree
void Destruction_BulletHit(PlayState* play, Vec3f* pos, Vec3f* dir, CollisionPoly* poly, s32 bgId, s32 isShotgun, s32 isHeavy,
                           s32 isTheirs);
void Destruction_ClearSoot(PlayState* play, Vec3f* pos, f32 radius);
void Destruction_DropSoot(s32 scene, Vec3f* pos, f32 radius);
void Destruction_Scorch(PlayState* play, Vec3f* pos, CollisionPoly* poly, f32 radius);
s32 Destruction_Trace(PlayState* play, Vec3f* from, Vec3f* dir, f32* dist, s32 isWall);
s32 Destruction_Slam(PlayState* play, Vec3f* pos, f32 radius);
void Destruction_ShootActor(PlayState* play, Actor* actor, Vec3f* from);
void Destruction_Update(PlayState* play);
void Destruction_Draw(PlayState* play);
void Destruction_DrawOverBlood(PlayState* play);

s32 Splatter_GetMaxPieces(void);
void Splatter_Update(PlayState* play);
void Splatter_Draw(PlayState* play);

s32 Decapitate_IsBomber(Actor* actor);
s32 Decapitate_ShouldTrigger(Player* player, Actor* actor, Collider* attack);
void Decapitate_TakeOver(Actor* actor);
void Decapitate_Start(PlayState* play, Player* player, Actor* actor);

s32 Dismember_IsEnabled(void);
void Dismember_Draw(Actor* actor, PlayState* play, NpcData* data);
s32 Dismember_UpdateCut(PlayState* play, Actor* actor, NpcData* data);
void Dismember_IgnoreLimbs(s32 isIgnored);
void Dismember_StartGrip(Actor* actor, s16 side);
void Dismember_SetGrip(f32 stretch, f32 struggle);
void Dismember_TurnGrip(const BodyTurn* turn);
// Someone who isn't held by a limb: all of them hang in this direction, and shake. Ends with Dismember_EndGrip.
void Dismember_SetLoose(Actor* actor, f32 limp, f32 struggle, const Vec3f* direction);
s32 Dismember_GetGrip(Vec3f* pos);
s32 Dismember_CanTearGrip(void);
s32 Dismember_IsUpperDrawn(void);
void Dismember_EndGrip(void);
void BodyTurn_Apply(const BodyTurn* turn, Vec3f* v);
void BodyTurn_Undo(const BodyTurn* turn, Vec3f* v);
void BodyTurn_ToRot(const BodyTurn* turn, Vec3s* rot);

// Pulling people apart, and the blood that is left in the bottle
#define LEGS_STAND_FRAMES 20
#define BOMBER_NECK 22.0f
#define BOMBER_HEAD 14.0f
s32 Burrow_IsActive(void);
s32 Burrow_IsVictim(Actor* actor);
void Burrow_PreUpdate(PlayState* play);
void Burrow_Reset(void);

// A belly that something is growing in: how much further it goes, compared to how thick it is
typedef struct {
    f32 forward;
    f32 side;
    f32 up;
    f32 shift;
    f32 grown; // Of the round belly in front of it, 0 to 1
    f32 force;
    s16 yaw;
    s16 time;
} Swell;

enum {
    HOLE_NONE,
    HOLE_REQUESTED,
    HOLE_OPEN,
};

s32 Sprout_IsFeeding(void);
s32 Sprout_IsHost(Actor* actor);
s32 Sprout_IsChewing(Actor* actor);
s32 Sprout_IsSprout(Actor* actor);
s32 Sprout_IsKilling(void);
s32 Sprout_Distract(Actor* actor);
s32 Sprout_GetSwell(Actor* actor, Swell* swell);
s32 Sprout_Feed(PlayState* play, Player* player, Actor* actor);
void Sprout_PreUpdate(PlayState* play);
void Sprout_Update(PlayState* play);
void Sprout_Draw(PlayState* play);
void Sprout_DrawBelly(PlayState* play, Actor* actor, const Vec3f* pos, const Swell* swell, f32 size);
void Sprout_DrawRibs(PlayState* play, const Vec3f* pos, const Vec3f* dir, const Vec3f* up, f32 size);
void Sprout_Reset(void);
Actor* Sprout_FindTarget(PlayState* play, Player* player, f32* distSq);
void Reactions_Scare(PlayState* play, Player* player, Vec3f* pos);
void Dismember_AfterLimbDrawn(void);
void LimbSkip_Begin(void);
void LimbSkip_Mark(Gfx* gfx, s32 limb);
void LimbSkip_Finish(PlayState* play, Gfx* start, Gfx* end, const u32* isHidden);

s32 Grab_IsActive(void);
s32 Grab_IsVictim(Actor* actor);
void Grab_PreUpdate(PlayState* play);
void Grab_BeforePlayerDraw(Player* player);
void Grab_AfterPlayerDraw(Player* player);
void Grab_Reset(void);

void BloodBottle_BeforePlayerDraw(Player* player);
void BloodBottle_AfterPlayerDraw(void);

// Blood on the player
void Bloody_Splash(Vec3f* from, s32 count, f32 size);
void Bloody_Mouth(s32 count);
void Bloody_PreUpdate(PlayState* play);
void Bloody_BeforePlayerDraw(PlayState* play, Player* player);
void Bloody_AfterLimb(s32 limbIndex, Gfx* drawn, Gfx* own);
void Bloody_AfterPlayerDraw(PlayState* play, Player* player);
void Bloody_Reset(void);
void Bloody_AfterFriendDraw(PlayState* play, Player* player);
void Bloody_Meet(s32 peer);
void Bloody_TellFriend(s32 peer);
void Bloody_OnFriend(s32 peer, u32* words, s32 size);

f32 Corpse_GetTwitch(NpcData* data);
void Corpse_UpdateBomber(PlayState* play, Actor* actor, NpcData* data);

// Whether the dead come back
s32 Respawn_KeepsBodies(void);
s32 Respawn_BodiesVanish(void);
u32 Respawn_GetTime(void);
void Respawn_OnDeath(PlayState* play, Actor* actor);
void Respawn_Check(PlayState* play);
void Respawn_PreUpdate(PlayState* play);
void Respawn_PostUpdate(PlayState* play);
void Respawn_RemoveBody(Actor* actor);
void Respawn_OnPlayDestroy(void);
s32 Respawn_HasBody(PlayState* play, s16 id, s16 params, Vec3f* home);

// More people in town
s32 Townsfolk_IsMan(Actor* actor);
void Townsfolk_OnTakeOver(PlayState* play, Actor* actor);
void Townsfolk_PostUpdate(PlayState* play);
void Townsfolk_Reset(void);

void FreezeFrames_OnKill(PlayState* play, Actor* actor);
void FreezeFrames_OnBigHit(PlayState* play, Actor* actor, s32 frames); // At least this long, unless they are off

s32 Reactions_IsLiving(Actor* actor);
s32 Reactions_HasHands(Actor* actor);
s32 Reactions_TakeOver(PlayState* play, Actor* actor, Collider* hurtbox);
void Reactions_Panic(PlayState* play, Actor* actor);
void Reactions_Ignite(PlayState* play, Actor* actor, s32 isFatal);
void Reactions_Die(PlayState* play, Player* player, Actor* actor, u32 dmgFlags);
void Reactions_DieAs(PlayState* play, Player* player, Actor* actor, DeathType deathType);
void Reactions_CountDeath(PlayState* play, Player* player, Actor* actor);
void Reactions_Gib(PlayState* play, Player* player, Actor* actor);
s32 Reactions_CanBeDowned(NpcData* data);
void Reactions_Down(PlayState* play, Actor* actor);
void Reactions_GetChestPos(Actor* actor, Vec3f* pos);
void Reactions_Alarm(PlayState* play, Player* player, Actor* victim);
void Reactions_AlarmLater(Actor* victim);
s32 Reactions_HasAlarm(void);
s32 Execution_IsPublic(void); // One that scares everyone who sees it, from start to end
void Reactions_UpdateAlarm(PlayState* play, Player* player);
void Reactions_HearShot(PlayState* play, Player* player, Vec3f* pos);
void Reactions_SeeGun(PlayState* play, Player* player, Vec3f* from, Vec3f* dir); // Every frame while he aims
void Reactions_Return(Actor* actor);
void Reactions_Shout(Actor* actor);
void Reactions_Animate(PlayState* play, Actor* actor, f32 playSpeed);
void Reactions_CryHurt(Actor* actor);

// Guards who fight back
s32 Guard_IsEnabled(void);
s32 Guard_IsGuard(Actor* actor);
s32 Guard_Fight(PlayState* play, Actor* actor, s32 wasHit);
void Guard_UpdateFight(PlayState* play, Player* player, Actor* actor, NpcData* data);
s32 Guard_PoseRunning(Actor* actor, NpcData* data);
s32 Guard_PoseDowned(Actor* actor, NpcData* data);
s32 Guard_StartRagdoll(PlayState* play, Actor* actor, NpcData* data);
s32 Guard_IsFalling(Actor* actor);
s32 Guard_UpdateRagdoll(PlayState* play, Actor* actor, NpcData* data);
s32 Guard_PushRagdoll(PlayState* play, Actor* actor, NpcData* data, Vec3f* point, Vec3f* move);
void Reactions_SetBounces(Actor* actor);
void Reactions_ThrowBody(PlayState* play, Actor* actor, s16 yaw, f32 speed, f32 up);
void Corpse_TellThrow(Actor* actor);
void FreezeFrames_OnImpact(PlayState* play, Actor* actor);
s32 FreezeFrames_OnStrike(PlayState* play, Actor* actor, s32 frames); // Exactly this long and at once, without a sound
s32 Corpse_Smash(PlayState* play, Actor* actor); // To pieces. False if there is no whole body.
void Guard_ThrowRagdoll(Actor* actor, const Vec3f* shift, const Vec3f* velocity);
void Guard_StopRagdoll(Actor* actor); // He stays as he is now.
void Guard_Reset(void);

// The wanted level
s32 Wanted_IsEnabled(void);
s32 Wanted_GetSwitch(void);
void Wanted_Switch(s32 isOn);
s32 Wanted_GetStars(void);
void Wanted_SetStars(s32 stars);
void DebugMenu_PreUpdate(PlayState* play);
void DebugMenu_Draw(PlayState* play);
void BeanShop_Update(PlayState* play); // How many Magic Beans to buy
void DogRace_PreUpdate(PlayState* play); // Races with fewer dogs
void Wanted_AddCrime(Actor* victim, s32 isDead);
void Wanted_PreUpdate(PlayState* play);
void Wanted_Update(PlayState* play);
void Wanted_Draw(PlayState* play);
void Wanted_Clear(void);
void Wanted_Provoke(void);
s32 LoadObject(PlayState* play, s16 objectId);
s32 Wanted_LoadGuardModel(PlayState* play);
Actor* Wanted_SpawnGuard(PlayState* play, Vec3f* pos, s16 yaw);
void Wanted_TellGuard(Actor* actor);
s32 Wanted_HasGuard(PlayState* play, const Vec3f* home);
void Wanted_SetPaused(s32 isPaused);

// Tanks and helicopters
void Army_Update(PlayState* play);
void Army_ScarePeople(PlayState* play, Player* player);
void Army_Draw(PlayState* play);
void Army_Reset(void);
s32 Army_IsBlast(PlayState* play, Actor* actor);
s32 Army_IsNear(void);
s32 Army_HasSky(PlayState* play);
void Army_ProcessHits(PlayState* play);
Actor* Army_FindTarget(PlayState* play, Player* player, f32* distSq);
void Army_PlayRotor(PlayState* play, Vec3f* pos, Vec3f* velocity, Vec3f* projectedPos, f32 pitch, f32 loudness);
void Army_DropHelicopter(PlayState* play, Vec3f* pos, Vec3f* velocity, s16 yaw, s32 isArmy);
void Army_FireRocket(PlayState* play, Player* player, Vec3f* velocity, s16 yaw, s16 pitch, s32 side);
void Army_SetHelicopterMatrix(Vec3f* pos, s16 yaw, s16 pitch, s16 roll);
typedef struct {
    s16 yaw;   // From straight out of the door, positive is left
    s16 pitch; // Positive is down
} DoorGun;

// The guns are those in the left and the right door.
void Army_DrawHelicopter(PlayState* play, Vec3f* pos, s16 rotor, s16 tailRotor, s32 isArmy, const DoorGun* guns);
s32 Vehicle_CanHijack(Player* player);
void Vehicle_Hijack(PlayState* play, Player* player, Vec3f* pos, Vec3f* velocity, s16 yaw, s32 isArmy);
s32 CanBeKilled(void);
void Vehicle_Push(PlayState* play, Vec3f* pos, f32 radius, f32 speed);
void Vehicle_Blast(PlayState* play, Vec3f* pos, f32 radius, s32 isPlayers);
void Vehicle_SetReflections(PlayState* play);
void Vehicle_Eject(void);
s32 Vehicle_KnockOff(s16 yaw, f32 push);
void Vehicle_SetupModels(PlayState* play, Vec3f* pos);
void Vehicle_DrawModel(GraphicsContext* gfxCtx, Gfx* model);

// What a Zora does instead of an execution
s32 Izuna_IsActive(void);
s32 Izuna_IsVictim(Actor* actor);
s32 Izuna_TryStart(PlayState* play, Player* player, Actor* actor, Collider* attack);
void Izuna_BeforePlayerDraw(Player* player);
void Izuna_AfterPlayerDraw(Player* player);
void Izuna_Reset(void);
void Izuna_Pose(Vec3s* joints);
void Dismember_ForgetPose(s32 slot); // Of someone who is posed by gun_executions.c
void Army_AddSlash(Vec3f* from, Vec3f* to, f32 width);
void Army_StartStreaks(PlayState* play); // Light that is only drawn once
void Army_DrawStreak(PlayState* play, Vec3f* from, Vec3f* to, f32 width, s32 alpha);
void Army_EndStreaks(PlayState* play);

s32 Execution_IsEnabled(void);
s32 Execution_IsActive(void);
void Execution_BeforePlayerDraw(Player* player);
void Execution_AfterPlayerDraw(Player* player);
void Execution_AfterHand(void);
s32 Execution_TryStart(PlayState* play, Player* player, Actor* actor, Collider* attack);
void Execution_Reset(void);

// Kicking heads, eating bodies and what comes after
s32 Feral_IsActive(void);
Gfx* FolkDress_Make(PlayState* play, s16 objectId, u8* object, s32 id, s16 step, f32 stride, f32 shift);
void FolkHands_Apply(s16 objectId, u8* object, f32 pictureScale);
void FolkTextures_Apply(s16 objectId, u8* object);
void* FolkTextures_GetEyes(s16 objectId, u16 offset);
void Feral_PoseKick(Vec3s* joints, s32 frame);
s32 Feral_CanBeEaten(Actor* actor);
void Feral_GetMeatPos(Actor* actor, Vec3f* pos);
void Feral_PreUpdate(PlayState* play);
void Feral_PreDraw(PlayState* play);
void Feral_Reset(void);
s32 Feral_BounceOffWalls(PlayState* play, Vec3f* prev, Vec3f* pos, Vec3f* velocity);

// A temporary camera, shared by executions and driving
Gfx* FocusView_Still(Gfx* gfx, u32 id);
void FocusView_Begin(PlayState* play);
void FocusView_End(PlayState* play);
void FocusView_BeforeMtx(void);
s32 Camera_CanSee(PlayState* play, Vec3f* pos, f32 radius, f32 maxDist);
s32 Vehicle_IsFlying(void);
s32 GunWheel_IsOpen(void);
s32 GunWheel_HoldsCamera(void);
s32 GunWheel_GetNext(s32 gun, s32 step);
void ModCamera_Start(PlayState* play);
void ModCamera_SkipEntrance(PlayState* play);
void ModCamera_Set(PlayState* play, Vec3f* at, Vec3f* eye, f32 fov);
void ModCamera_Shake(PlayState* play, s32 up, s32 side, s32 roll, s32 time);
void ModCamera_ShakeAny(PlayState* play, s32 up, s32 side, s32 roll, s32 time);
void ModCamera_End(PlayState* play);
void ModCamera_Reset(void);

s32 IsPlayerReady(PlayState* play, Player* player);
s32 Vehicle_IsEnabled(void);
s32 Vehicle_IsDriving(void);
s32 Vehicle_IsPassenger(void);
s32 Vehicle_IsGunner(void);
// Next to or behind the driver, with both hands free for a gun
s32 Vehicle_IsShooter(void);
Player* Vehicle_GetShootersDriver(void); // Or NULL
void Vehicle_GetShoulder(Player* player, Vec3f* pos);
void Vehicle_GetVelocity(Vec3f* velocity);
f32 Vehicle_GetCameraLift(void);
s32 Vehicle_IsDrawingShooter(void); // Whether the one being drawn sits like that // In the door of someone else's helicopter
s32 Vehicle_IsFriendGunner(s32 peer);
void Flinch_Hit(PlayState* play, Player* player, s32 peer, s16 yaw);
void Flinch_BeforePlayerDraw(PlayState* play, Player* player, s32 peer);
void Flinch_AfterPlayerDraw(Player* player);

void Pvp_AddColliders(PlayState* play);
void Pvp_ProcessHits(PlayState* play);
s32 Pvp_Burn(Actor* actor);
void Pvp_HitAgain(Actor* actor);
s32 Vehicle_IsCallHeld(Input* input); // L, while on foot
s32 Vehicle_IsAttack(Collider* attack);
f32 Vehicle_GetSpeed(void);
s16 Vehicle_GetMoveYaw(void);
void Vehicle_OnSong(PlayState* play);
void Vehicle_PreUpdate(PlayState* play);
void Vehicle_PostUpdate(PlayState* play);
void Vehicle_Draw(PlayState* play);
void Vehicle_OnPlayDestroy(PlayState* play);
u8* FindObjectContaining(PlayState* play, void* ptr);

void Softlocks_OnLost(PlayState* play, Actor* actor);
void Softlocks_PostUpdate(PlayState* play);

// Splashes, and the rings below a helicopter
s32 Water_GetSurface(PlayState* play, f32 x, f32 z, f32* y);
s32 Water_Shoot(PlayState* play, Vec3f* from, Vec3f* to, f32 size); // Returns whether something went into the water
void Water_Downwash(PlayState* play, Vec3f* pos, f32 power);
void Corpse_BleedInWater(PlayState* play);
s32 Water_Bleed(PlayState* play, Vec3f* pos, f32 amount, s32 isBody); // Returns whether it was in water
void Water_Update(PlayState* play);
void Water_Draw(PlayState* play);
void Water_Reset(void);

// Trees that burn
void TreeFire_IgniteAt(PlayState* play, Vec3f* pos, s32 isBurning);
s32 TreeFire_HasLeaves(Actor* actor); // False once they burnt
void TreeFire_Update(PlayState* play);
void TreeFire_Forget(u32 time);
void TreeFire_ForgetAll(void);
void TreeFire_Reset(void);

// The explosive vest
// While playing together, the world goes on behind the inventory. The buttons are for the inventory then, and these too.
void ReadCameraStick(f32* x, f32* y);
void ReadMouse(f32* x, f32* y);
s32 IsMenuOpen(void);

s32 Vest_IsActive(void);
s32 Vest_IsBlownUp(void);
s32 Vest_IsLit(PlayState* play);
void Vest_PreUpdate(PlayState* play);
void Vest_PostUpdate(PlayState* play);
void Vest_Reset(void);
ActorFunc Vest_GetPlayerDraw(Player* player, ActorFunc draw);

// What Link wears
void Townsfolk_Say(PlayState* play, Actor* actor, char* text); // Opens a text box with this in it
s32 Props_HasBat(Player* player);
s32 Props_GetVestPos(Vec3f* pos);
void Props_PlayThunk(Vec3f* projectedPos);
void Props_PreUpdate(PlayState* play);
void Props_Reset(void);

void Targeting_Enable(Actor* actor, NpcData* data, Cylinder16* dim);

void SkipDekuIntro_Update(PlayState* play);

ColliderElement* GetHitElement(Collider* col);

#endif
