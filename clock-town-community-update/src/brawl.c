#include "gun_executions.h"
#include "base.h"
#include "brawl.h"
#include "gun_sound.h"
#include "guns.h"
#include "link.h"
#include "vehicle_body.h"

// What fists do. A Goron hits so hard that everything flies away and the ground shakes. A Zora keeps moving while he
// attacks, goes from one attack into the next, and can jump whenever he wants to.

extern PlayerAnimationHeader gPlayerAnim_link_normal_jump;

// These belong to the player's own code.
void func_8082DC38(Player* player);                                                              // Ends the attack
void func_80833864(PlayState* play, Player* player, PlayerMeleeWeaponAnimation animation);       // Starts one
void func_80834D50(PlayState* play, Player* player, PlayerAnimationHeader* anim, f32 speed, u16 sfxId); // Jumps
void Player_Action_25(Player* player, PlayState* play);                                          // In the air
void Player_Action_29(Player* player, PlayState* play);                                          // Jump attack
void Player_Action_84(Player* player, PlayState* play);                                          // Attack
void Player_Action_96(Player* player, PlayState* play);                                          // Rolling Goron
void Player_SetCylinderForAttack(Player* player, u32 dmgFlags, s32 damage, s32 radius);
void Player_ResetCylinder(Player* player);
s32 Player_IsZTargeting(Player* player);

typedef enum {
    BLOW_NONE,
    BLOW_PUNCH,
    BLOW_KICK,
    BLOW_JUMP_KICK,
    BLOW_UPPERCUT,
    BLOW_GORON_PUNCH,
    BLOW_GORON_BUTT,
    BLOW_GORON_ROLL,
    BLOW_GORON_SPIKES,
    BLOW_GORON_POUND,
    BLOW_FLURRY,
    BLOW_FLURRY_END,
    BLOW_SPIN, // Keeps someone in the air
    BLOW_FLIP, // The backflip of the jump attack, which kicks them up
    BLOW_SLAM, // And the kick after it, which brings them down
    BLOW_MAX,
} BlowType;

typedef struct {
    u8 stop;     // Updates that both stand still for
    u8 quake;    // How far the screen shakes, and for how long
    u8 quakeTime;
    u8 rumble;
    u8 isHeavy;
    u8 wait;     // Before the same attack can hit the same one again
    s16 mark;    // The size of the flash
    f32 speed;   // Of an enemy that is pushed
    f32 up;
    f32 throwSpeed; // Of someone who dies from it
    f32 throwUp;
    u16 sfxId;
    u16 sfxId2;
} Blow;

static const Blow sBlows[BLOW_MAX] = {
    { 0 },
    { 1, 1, 4, 120, false, 5, 200, 3.0f, 0.0f, 4.0f, 4.0f, NA_SE_IT_SWORD_STRIKE, NA_SE_PL_BODY_HIT },
    { 2, 3, 6, 180, false, 6, 260, 9.0f, 0.0f, 9.0f, 8.0f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_PL_BODY_HIT },
    { 3, 4, 7, 200, true, 10, 280, 11.0f, 4.0f, 13.0f, 9.0f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_PL_BODY_HIT },
    { 3, 4, 8, 220, true, 14, 300, 2.0f, 15.0f, 2.5f, 15.5f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_IT_HAMMER_HIT },
    { 3, 7, 10, 255, true, 10, 340, 17.0f, 6.0f, 19.0f, 12.0f, NA_SE_IT_HAMMER_HIT, NA_SE_PL_GORON_PUNCH },
    { 5, 11, 14, 255, true, 12, 440, 22.0f, 9.0f, 22.0f, 14.0f, NA_SE_IT_HAMMER_HIT, NA_SE_PL_GORON_PUNCH },
    { 0, 5, 7, 200, true, 12, 300, 14.0f, 7.0f, 15.0f, 13.0f, NA_SE_IT_HAMMER_HIT, NA_SE_PL_BODY_HIT },
    { 0, 6, 8, 220, true, 12, 340, 16.0f, 9.0f, 18.0f, 15.0f, NA_SE_IT_HAMMER_HIT, NA_SE_PL_BODY_HIT },
    { 0, 6, 10, 255, true, 14, 320, 13.0f, 12.0f, 13.0f, 16.0f, NA_SE_IT_HAMMER_HIT, NA_SE_NONE },
    { 0, 1, 3, 130, false, 2, 200, 1.0f, 0.0f, 4.0f, 4.0f, NA_SE_IT_SWORD_STRIKE, NA_SE_PL_BODY_HIT },
    { 4, 5, 9, 230, true, 10, 320, 15.0f, 5.0f, 17.0f, 10.0f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_IT_HAMMER_HIT },
    { 1, 2, 4, 170, true, 4, 260, 6.0f, 6.0f, 6.0f, 6.5f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_PL_BODY_HIT },
    { 2, 3, 6, 200, true, 20, 280, 2.0f, 13.0f, 2.0f, 13.5f, NA_SE_IT_SWORD_STRIKE_HARD, NA_SE_PL_BODY_HIT },
    { 4, 6, 9, 255, true, 14, 360, 4.0f, -18.0f, 5.0f, -18.0f, NA_SE_IT_HAMMER_HIT, NA_SE_PL_BODY_HIT },
};

// ---- What was hit ----

#define MAX_HITS 16
#define MAX_PUSHES 12

typedef struct {
    Actor* actor;
    s16 wait;
    u8 blow;
    u8 isNew;
} Hit;

typedef struct {
    Actor* actor;
    ActorFunc update; // So that nothing else gets pushed that takes its place in memory
    f32 vx;
    f32 vy;
    f32 vz;
    s16 time;
    u8 isUp;
    u8 bounces; // After a kick down to the ground, which shakes from it
} Push;

static Hit sHits[MAX_HITS];
static Push sPushes[MAX_PUSHES];
static s32 sStop; // Updates that the player still stands still for
static u8 sHeldB; // Pressed while he did

// ---- The attack that is going on ----

#define UPPERCUT_SPEED 11.0f
#define UPPERCUT_TIME 11
#define JUMP_SPEED 9.0f
#define ATTACK_REACH 170.0f

static s32 sUppercut; // Updates since it started, or 0

// The end of his combo: many fast kicks, for as long as the button is pressed again and again, and then a hard one
#define FLURRY_LEAST 3
#define FLURRY_MOST 8

static s32 sFlurry; // How many there were
static s32 sFlurryIsOver;
static s32 sLastPress; // Updates since then

// After the uppercut he can stay in the air together with whoever he hit.
#define SPIN_TIME 6
#define SPINS 5
#define SPIN_REACH 150.0f
#define SPARED_HEALTH 20
#define CHASE_TIME 30

static s32 sSpin; // Updates since it started, or 0
static s32 sSpinsLeft;
static s32 sWantsSpin;
static s16 sSpinYaw;
static f32 sSpinSpeed;
static Actor* sJuggled;
static Actor* sSpared; // An enemy who would be dead already, but not before the last kick or the ground
static s32 sJuggledPeer = -1; // The same for another player, whose own game moves him
static s32 sJuggledPeerTime; // He doesn't go after them for longer than this without hitting them again.

// The jump attack starts with a backflip. His feet kick whoever is in front of him up with it, and the kick that comes after
// it brings them down again.
#define FLIP_START 1.0f // Frames of the animation
#define FLIP_END 8.0f
#define KICK_FULL 9.0f
#define FLIP_DEPTH 64 // How far below him it still hits
#define MAX_LIFTED 4

typedef struct {
    Actor* actor;
    s16 time;
    u8 isDown; // On the way to the ground
} Lifted;

// Whoever he kicked down bounces. When he starts his spinning uppercut in time, that takes them up again.
#define SLAM_TIME 45
#define SLAM_REACH 150.0f
#define BODY_REACH 60.0f // For the dead that lie around

static Actor* sSlammed;
static s32 sSlamTime;
static Actor* sPulled; // By the uppercut that is going on

static Lifted sLifted[MAX_LIFTED];

// Whoever dies from what he does in the air bursts when they hit the ground.
#define MAX_FALLING 8
#define FALL_TIME 90

typedef struct {
    Actor* actor;
    s16 time;
    u8 wasUp;
} Falling;

static Falling sFalling[MAX_FALLING];
static s32 sFallingPeer = -1; // The same for another player
static s32 sFallingPeerTime;
static s32 sComesDown; // After his last kick: updates that are left for him to reach the ground
static u32 sCraterFrame;
static Collider* sFlipCylinder; // While it hits
static s32 sHasFlipped; // Bodies don't notice the flip by themselves.
static s32 sHasKicked;

static s32 sWantsJump;
static s32 sCombo; // How far he is with his punches, and how long he can still go on with them
static s32 sComboTime;
static Actor* sTarget;
static s16 sTargetYaw;
static f32 sTargetDist;
static Player* sRunner; // The player whose attack is being updated right now, and the game
static PlayState* sRunnerPlay;
static Player* sStarter;
static s32 sStarted;
static Player* sRoller;
static PlayState* sRollerPlay;
static s32 sRollerState;
static Player* sCylinderOwner;
static u32 sCylinderFlags;

void Brawl_Reset(void) {
    bzero(sHits, sizeof(sHits));
    bzero(sPushes, sizeof(sPushes));
    sStop = 0;
    sHeldB = false;
    sUppercut = 0;
    sWantsJump = 0;
    sTarget = NULL;
    sFlurry = 0;
    sFlurryIsOver = false;
    sSpin = sSpinsLeft = sWantsSpin = 0;
    sJuggled = NULL;
    sSpared = NULL;
    sJuggledPeer = -1;
    bzero(sLifted, sizeof(sLifted));
    sSlammed = sPulled = NULL;
    sSlamTime = 0;
    sFlipCylinder = NULL;
    bzero(sFalling, sizeof(sFalling));
    sFallingPeer = -1;
    sComesDown = 0;
}

static s32 IsZoraAttack(Player* player) {
    return (player->transformation == PLAYER_FORM_ZORA) && (player->actionFunc == Player_Action_84) &&
           (((player->meleeWeaponAnimation >= PLAYER_MWA_ZORA_PUNCH_LEFT) &&
             (player->meleeWeaponAnimation <= PLAYER_MWA_ZORA_PUNCH_KICK)) ||
            (player->meleeWeaponAnimation == PLAYER_MWA_ZORA_JUMPKICK_FINISH));
}

static f32 GetLastHitFrame(Player* player) {
    switch (player->meleeWeaponAnimation) {
        case PLAYER_MWA_ZORA_PUNCH_LEFT:
            return 5.0f;
        case PLAYER_MWA_ZORA_PUNCH_COMBO:
            return 8.0f;
        case PLAYER_MWA_ZORA_PUNCH_KICK:
            return 10.0f;
        default:
            return 2.0f;
    }
}

static s32 IsInAir(Actor* actor) {
    // Another player is seen a little late, so whoever was just kicked up may still seem to stand there.
    if (((sJuggledPeer >= 0) && ((Player*)actor == Link_GetFriend(sJuggledPeer))) ||
        ((sSlammed == actor) && (sSlamTime >= (SLAM_TIME - 1)) && Link_IsFriend(actor))) {
        return true;
    }
    return (actor->world.pos.y - actor->floorHeight) > 20.0f;
}

static BlowType GetBlow(Player* player, Collider* attack, Actor* target) {
    if (attack == &player->cylinder.base) {
        u32 dmgFlags = player->cylinder.elem.atDmgInfo.dmgFlags;

        if (sUppercut > 0) {
            return BLOW_UPPERCUT;
        }
        if (sSpin > 0) {
            return BLOW_SPIN;
        }
        if ((player->transformation == PLAYER_FORM_ZORA) && (player->actionFunc == Player_Action_29)) {
            return (player->skelAnime.curFrame < KICK_FULL) ? BLOW_FLIP : IsInAir(target) ? BLOW_SLAM : BLOW_JUMP_KICK;
        }
        if (player->transformation != PLAYER_FORM_GORON) {
            return BLOW_NONE;
        }
        return (dmgFlags & DMG_GORON_POUND)    ? BLOW_GORON_POUND
               : (dmgFlags & DMG_GORON_SPIKES) ? BLOW_GORON_SPIKES
               : (dmgFlags & DMG_NORMAL_ROLL)  ? BLOW_GORON_ROLL
                                               : BLOW_NONE;
    }
    if ((attack != &player->meleeWeaponQuads[0].base) && (attack != &player->meleeWeaponQuads[1].base)) {
        return BLOW_NONE;
    }
    if (player->transformation == PLAYER_FORM_GORON) {
        return (player->meleeWeaponAnimation == PLAYER_MWA_GORON_PUNCH_BUTT) ? BLOW_GORON_BUTT : BLOW_GORON_PUNCH;
    }
    if (player->transformation != PLAYER_FORM_ZORA) {
        return BLOW_NONE;
    }
    if (sUppercut > 0) {
        return BLOW_UPPERCUT;
    }
    switch (player->meleeWeaponAnimation) {
        case PLAYER_MWA_ZORA_PUNCH_LEFT:
        case PLAYER_MWA_ZORA_PUNCH_COMBO:
            return BLOW_PUNCH;
        case PLAYER_MWA_ZORA_PUNCH_KICK:
            return sFlurryIsOver ? BLOW_FLURRY_END : BLOW_FLURRY;
        case PLAYER_MWA_ZORA_JUMPKICK_START:
        case PLAYER_MWA_ZORA_JUMPKICK_FINISH:
            return IsInAir(target) ? BLOW_SLAM : BLOW_JUMP_KICK;
        default:
            return BLOW_NONE;
    }
}

static Hit* FindHit(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_HITS; i++) {
        if (sHits[i].actor == actor) {
            return &sHits[i];
        }
    }
    return NULL;
}

s32 Brawl_IsNewHit(Actor* actor) {
    Hit* hit = FindHit(actor);

    return (hit != NULL) && hit->isNew;
}

s32 Brawl_IsHeavy(Actor* actor) {
    Hit* hit = FindHit(actor);

    return (hit != NULL) && hit->isNew && sBlows[hit->blow].isHeavy;
}

static s16 GetPushYaw(Player* player, Actor* actor, BlowType blow) {
    s16 away = Math_Vec3f_Yaw(&player->actor.world.pos, &actor->world.pos);

    if (blow == BLOW_GORON_POUND) {
        return away;
    }
    if (blow == BLOW_SPIN) {
        return sSpinYaw; // Along with him
    }
    // Mostly where he's looking, or rolling to
    return player->yaw + ((s16)(away - player->yaw) / 3);
}

void Brawl_Throw(Player* player, Actor* actor) {
    Hit* hit = FindHit(actor);
    const Blow* blow;

    if (hit == NULL) {
        return;
    }
    blow = &sBlows[hit->blow];
    actor->world.rot.y = GetPushYaw(player, actor, hit->blow);
    actor->speed = blow->throwSpeed * (0.9f + (Rand_ZeroOne() * 0.2f));
    actor->velocity.y = blow->throwUp * (0.9f + (Rand_ZeroOne() * 0.2f));
    if (hit->blow == BLOW_SPIN) {
        actor->speed = sSpinSpeed;
    } else if (hit->blow == BLOW_SLAM) {
        Reactions_SetBounces(actor);
    }
}

BrawlPvp Brawl_GetPvp(Player* player, Collider* attack, Actor* target, f32* damage, s32* push, s16* yaw, s32* wait) {
    switch (GetBlow(player, attack, target)) {
        case BLOW_FLIP:
            *damage = 12.0f;
            *push = 2;
            *wait = 4;
            return BRAWL_LAUNCH;
        case BLOW_SLAM:
            *damage = 24.0f;
            *push = 4;
            *wait = 14;
            return BRAWL_SLAM;
        case BLOW_FLURRY:
            *damage = 5.0f;
            *push = 1;
            *wait = 3;
            return BRAWL_BLADE;
        case BLOW_FLURRY_END:
            *damage = 20.0f;
            *push = 11;
            return BRAWL_SMASH;
        case BLOW_SPIN:
            *damage = 8.0f;
            *push = CLAMP((s32)sSpinSpeed, 1, 8);
            *yaw = sSpinYaw;
            *wait = 5;
            return BRAWL_LAUNCH;
        case BLOW_PUNCH:
            *damage = 8.0f;
            *push = 3;
            return BRAWL_BLADE;
        case BLOW_KICK:
            *damage = 14.0f;
            *push = 8;
            return BRAWL_BLADE;
        case BLOW_JUMP_KICK:
            *damage = 20.0f;
            *push = 9;
            return BRAWL_SMASH;
        case BLOW_UPPERCUT:
            *damage = 24.0f;
            *push = 3;
            *wait = 14;
            sSpinsLeft = SPINS;
            return BRAWL_LAUNCH;
        case BLOW_GORON_PUNCH:
            *damage = 28.0f;
            *push = 11;
            return BRAWL_SMASH;
        case BLOW_GORON_BUTT:
            *damage = 44.0f;
            *push = 12;
            return BRAWL_SMASH;
        case BLOW_GORON_ROLL:
            *damage = 16.0f;
            *push = 9;
            return BRAWL_SMASH;
        case BLOW_GORON_SPIKES:
            *damage = 28.0f;
            *push = 12;
            return BRAWL_SMASH;
        case BLOW_GORON_POUND:
            *damage = 40.0f;
            *push = 9;
            return BRAWL_LAUNCH;
        default:
            return BRAWL_NONE;
    }
}

static void StartPush(Actor* actor, s16 yaw, f32 speed, f32 up) {
    Push* push = NULL;
    s32 i;

    if ((speed < 0.5f) && (fabsf(up) < 0.5f)) {
        return;
    }
    for (i = 0; i < MAX_PUSHES; i++) {
        if (sPushes[i].actor == actor) {
            push = &sPushes[i];
            break;
        }
        if ((push == NULL) && (sPushes[i].actor == NULL)) {
            push = &sPushes[i];
        }
    }
    if (push == NULL) {
        return;
    }
    push->actor = actor;
    push->update = actor->update;
    // The game moves things one and a half times their speed.
    push->vx = Math_SinS(yaw) * speed * 1.5f;
    push->vz = Math_CosS(yaw) * speed * 1.5f;
    push->vy = up * 1.5f;
    push->isUp = fabsf(up) > 0.5f;
    push->bounces = (up < -10.0f) ? 2 : 0;
    push->time = (push->bounces > 0) ? 40 : 24;
}

static s32 IsInList(PlayState* play, Actor* actor, s32 category) {
    Actor* other;

    for (other = play->actorCtx.actorLists[category].first; other != NULL; other = other->next) {
        if (other == actor) {
            return true;
        }
    }
    return false;
}

static void Dust(PlayState* play, Vec3f* pos, s32 count);

void Brawl_ShowImpact(PlayState* play, Actor* actor, Vec3f* pos, s32 isHard) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f at = *pos;
    f32 near = CLAMP(1.15f - (Math_Vec3f_DistXYZ(&GET_PLAYER(play)->actor.world.pos, pos) / 900.0f), 0.0f, 1.0f);

    GunSound_PlaySlam(near, isHard);
    Actor_SpawnFloorDustRing(play, actor, &at, isHard ? 45.0f : 32.0f, isHard ? 14 : 10, isHard ? 10.0f : 7.5f,
                             isHard ? 480 : 380, isHard ? 85 : 65, true);
    at.y += 6.0f;
    EffectSsBlast_SpawnWhiteCustomScale(play, &at, &zero, &zero, isHard ? 90 : 60, isHard ? 170 : 110, 8);
    Dust(play, &at, isHard ? 8 : 5);
    if (near > 0.1f) {
        ModCamera_ShakeAny(play, (s32)((isHard ? 15.0f : 10.0f) * near), (s32)((isHard ? 7.0f : 4.0f) * near),
                           (s32)((isHard ? 420.0f : 240.0f) * near), isHard ? 18 : 12);
        Rumble_Request(0.0f, (s32)(255.0f * near), isHard ? 22 : 14, 80);
    }
}

// Someone was kicked down, and hits the ground.
static void Land(PlayState* play, Actor* actor) {
    Vec3f pos = actor->world.pos;

    pos.y = actor->floorHeight;
    Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);
    Brawl_ShowImpact(play, actor, &pos, false);
    if ((actor->category == ACTORCAT_NPC) && GetNpcData(actor)->canBleed) {
        pos.y += 8.0f;
        Blood_SpawnHit(play, &pos);
    }
}

// Enemies decide for themselves how they take a hit. This comes on top of that.
static void UpdatePushes(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_PUSHES; i++) {
        Push* push = &sPushes[i];
        Actor* actor = push->actor;
        CollisionPoly* poly;
        Vec3f from;
        Vec3f to;
        Vec3f hit;
        s32 bgId;

        if (actor == NULL) {
            continue;
        }
        if ((!IsInList(play, actor, ACTORCAT_ENEMY) && !IsInList(play, actor, ACTORCAT_NPC)) ||
            (actor->update == NULL) || (push->time <= 0) ||
            ((actor->category == ACTORCAT_NPC) && (GetNpcData(actor)->state >= NPC_STATE_DYING) &&
             (GetNpcData(actor)->state <= NPC_STATE_EXECUTED))) {
            push->actor = NULL;
            continue;
        }
        if (actor->freezeTimer > 1) {
            continue; // Still takes the blow
        }
        push->time--;
        from = actor->world.pos;
        from.y += 18.0f;
        to = from;
        to.x += push->vx * 2.0f;
        to.z += push->vz * 2.0f;
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
            if ((SQ(push->vx) + SQ(push->vz)) > SQ(8.0f)) {
                Actor_PlaySfx(actor, NA_SE_IT_HAMMER_HIT);
                func_800BBFB0(play, &hit, 12.0f, 3, 120, 40, true);
            }
            push->vx = push->vz = 0.0f;
        }
        actor->world.pos.x += push->vx;
        actor->world.pos.z += push->vz;
        if (push->isUp) {
            actor->world.pos.y += push->vy;
            push->vy -= 2.25f;
            actor->velocity.y = 0.0f;
            if ((push->vy < 0.0f) && (actor->world.pos.y <= (actor->floorHeight + 2.0f))) {
                actor->world.pos.y = actor->floorHeight;
                push->isUp = push->bounces > 0;
                if (push->bounces == 2) {
                    push->vy = 12.5f;
                    Land(play, actor);
                } else if (push->bounces == 1) {
                    push->vy = 6.0f;
                    Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);
                }
                DECR(push->bounces);
            }
        }
        if (!push->isUp) {
            push->vx *= 0.8f;
            push->vz *= 0.8f;
            if ((SQ(push->vx) + SQ(push->vz)) < SQ(0.8f)) {
                push->actor = NULL;
            }
        }
    }
}

static void Shake(Actor* actor, PlayState* play, s32 y, s32 time, s32 rumble) {
    if (y > 0) {
        Actor_RequestQuake(play, y, time);
    }
    Rumble_Request(0.0f, rumble, 14, 90);
}

static void Dust(PlayState* play, Vec3f* pos, s32 count) {
    Vec3f at = *pos;

    func_800BBFB0(play, &at, 24.0f, count, 220, 70, true);
}

static Lifted* FindLifted(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_LIFTED; i++) {
        if (sLifted[i].actor == actor) {
            return &sLifted[i];
        }
    }
    return NULL;
}

static void Lift(Actor* actor, s32 isDown) {
    Lifted* lifted = FindLifted(actor);

    if (lifted == NULL) {
        lifted = FindLifted(NULL);
    }
    if (lifted != NULL) {
        lifted->actor = actor;
        lifted->time = 40;
        lifted->isDown = isDown;
    }
}

static s32 GetPeer(Actor* actor) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if ((Player*)actor == Link_GetFriend(i)) {
            return i;
        }
    }
    return -1;
}

// From now on it counts when they hit the ground.
static void FollowDown(Actor* actor, s32 isUp) {
    Falling* falling = NULL;
    s32 i;

    if (Link_IsFriend(actor)) {
        sFallingPeer = GetPeer(actor);
        sFallingPeerTime = FALL_TIME;
        return;
    }
    if (actor->category != ACTORCAT_NPC) {
        return;
    }
    for (i = 0; i < MAX_FALLING; i++) {
        if (sFalling[i].actor == actor) {
            falling = &sFalling[i];
            break;
        }
        if ((falling == NULL) && (sFalling[i].actor == NULL)) {
            falling = &sFalling[i];
        }
    }
    if (falling == NULL) {
        return;
    }
    falling->wasUp = isUp || ((falling->actor == actor) && falling->wasUp);
    falling->actor = actor;
    falling->time = FALL_TIME;
}

static void OnHit(PlayState* play, Player* player, Actor* actor, ColliderElement* elem, BlowType type) {
    const Blow* blow = &sBlows[type];
    Hit* hit = FindHit(actor);
    Vec3f pos;
    s32 i;

    if ((hit != NULL) && (hit->wait > 0)) {
        return;
    }
    for (i = 0; (hit == NULL) && (i < MAX_HITS); i++) {
        if (sHits[i].actor == NULL) {
            hit = &sHits[i];
        }
    }
    if (hit == NULL) {
        return;
    }
    hit->actor = actor;
    hit->wait = blow->wait;
    hit->blow = type;
    hit->isNew = true;

    Math_Vec3s_ToVec3f(&pos, &elem->acDmgInfo.hitPos);
    EffectSsHitmark_SpawnCustomScale(play, 0, blow->mark, &pos);
    if (blow->isHeavy) {
        Vec3f zero = { 0.0f, 0.0f, 0.0f };

        EffectSsBlast_SpawnWhiteCustomScale(play, &pos, &zero, &zero, blow->mark / 8, blow->mark / 4, 6);
    }
    Actor_PlaySfx(&player->actor, blow->sfxId);
    if (blow->sfxId2 != NA_SE_NONE) {
        Actor_PlaySfx(actor, blow->sfxId2);
    }
    Shake(&player->actor, play, blow->quake, blow->quakeTime, blow->rumble);

    if (((type == BLOW_JUMP_KICK) || (type == BLOW_SLAM)) && (sSpared == actor)) {
        sSpared = NULL;
        actor->colChkInfo.health = 1;
    }
    if (type == BLOW_FLIP) {
        player->actor.velocity.y = MAX(player->actor.velocity.y, 5.5f); // Goes up with them
    } else if (type == BLOW_SLAM) {
        player->actor.velocity.y = MIN(player->actor.velocity.y, -7.0f); // And down
        sJuggledPeer = -1;
        if (sJuggled == actor) {
            sJuggled = NULL;
        }
        sSlammed = actor;
        sSlamTime = SLAM_TIME;
        sComesDown = 40;
    }
    if ((type == BLOW_UPPERCUT) || (type == BLOW_SPIN) || (type == BLOW_FLIP) || (type == BLOW_SLAM)) {
        FollowDown(actor, type == BLOW_SLAM);
    }
    if ((type == BLOW_UPPERCUT) || (type == BLOW_SPIN) || (type == BLOW_FLIP)) {
        if (type == BLOW_UPPERCUT) {
            sSpinsLeft = SPINS;
        }
        if (!Link_IsFriend(actor) && ((actor->category == ACTORCAT_NPC) || ((actor->category == ACTORCAT_ENEMY) && (actor->colChkInfo.mass < MASS_HEAVY)))) {
            sJuggled = actor;
            if (type == BLOW_FLIP) {
                Lift(actor, false);
            }
            if ((actor->category == ACTORCAT_ENEMY) && (actor->colChkInfo.health > 0) &&
                ((sSpared == actor) || (actor->colChkInfo.health < SPARED_HEALTH))) {
                sSpared = actor;
                actor->colChkInfo.health = SPARED_HEALTH;
            }
        }
        if (Link_IsFriend(actor)) {
            s32 peer;

            for (peer = 0; peer < LINK_PEERS; peer++) {
                if (Link_GetFriend(peer) == (Player*)actor) {
                    sJuggledPeer = peer;
                    sJuggledPeerTime = CHASE_TIME;
                }
            }
        }
    }

    // Both of them stop for a moment, which is what makes it feel hard.
    if (blow->stop > 0) {
        sStop = MAX(sStop, blow->stop);
        if ((actor->category == ACTORCAT_ENEMY) || (actor->category == ACTORCAT_NPC)) {
            actor->freezeTimer = MAX(actor->freezeTimer, blow->stop + 1);
        }
    }
    if (((actor->category == ACTORCAT_ENEMY) && (actor->colChkInfo.mass < MASS_HEAVY)) ||
        ((actor->category == ACTORCAT_NPC) && !Link_IsFriend(actor))) {
        StartPush(actor, GetPushYaw(player, actor, type), blow->speed, blow->up);
        if (type == BLOW_SLAM) {
            Lift(actor, true);
        }
    }
}

// Everything that a fist, a foot or a rolling Goron touches in this update
void Brawl_ProcessHits(PlayState* play, Player* player) {
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    for (i = 0; i < MAX_HITS; i++) {
        sHits[i].isNew = false;
    }
    if ((player->transformation != PLAYER_FORM_GORON) && (player->transformation != PLAYER_FORM_ZORA)) {
        return;
    }
    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        ColliderElement* elem;
        BlowType type;

        if ((col == NULL) || (col->actor == NULL) || (col->actor == &player->actor)) {
            continue;
        }
        elem = GetHitElement(col);
        if ((elem == NULL) || (elem->acHit == NULL) || (elem->acHitElem == NULL)) {
            continue;
        }
        type = GetBlow(player, elem->acHit, col->actor);
        if ((type == BLOW_NONE) || (elem->acHitElem->atDmgInfo.damage == 0)) {
            continue;
        }
        if ((col->actor->category != ACTORCAT_ENEMY) && (col->actor->category != ACTORCAT_BOSS) &&
            !Link_IsFriend(col->actor) && !IsAttackable(col->actor, player)) {
            continue;
        }
        OnHit(play, player, col->actor, elem, type);
    }
    if (sStop > 0) {
        player->actor.freezeTimer = MAX(player->actor.freezeTimer, sStop + 1);
    }
}

// ---- Goron ----

// The game counts how many attacks came right after each other, and picks the next punch with that. It only expects three
// punches, but every jump kick counts too, and they follow each other faster than it expects. After too many of them a Zora
// would punch like a Goron, and the game crashes when it draws the glow of that punch, because only a Goron's model has it.
static void KeepCountRight(Player* player, s32 most) {
    if (((player->transformation == PLAYER_FORM_ZORA) || (player->transformation == PLAYER_FORM_GORON)) &&
        ((player->unk_ADD < -1) || (player->unk_ADD > most))) {
        player->unk_ADD = 0;
    }
}

RECOMP_HOOK("func_808335F4") void Brawl_BeforePick(Player* this) {
    KeepCountRight(this, 2);
    if (this->unk_ADD < 0) {
        this->unk_ADD = 0;
    }
}

RECOMP_HOOK("func_80833864") void Brawl_BeforeStart(PlayState* play, Player* this, PlayerMeleeWeaponAnimation animation) {
    sStarter = this;
    sStarted = animation;
    if ((animation == PLAYER_MWA_ZORA_JUMPKICK_START) || (animation == PLAYER_MWA_ZORA_JUMPKICK_FINISH)) {
        this->unk_ADD = 0; // Those don't belong to the punches.
    }
    KeepCountRight(this, 1);
}

RECOMP_HOOK_RETURN("func_80833864") void Brawl_AfterStart(void) {
    Player* player = sStarter;
    s32 damage = 0;
    s32 i;

    sStarter = NULL;
    if ((player == NULL) || (player->actor.id != ACTOR_PLAYER)) {
        return;
    }
    if (player->transformation == PLAYER_FORM_GORON) {
        damage = (sStarted == PLAYER_MWA_GORON_PUNCH_BUTT) ? 14 : 8;
    } else if (player->transformation == PLAYER_FORM_ZORA) {
        // Whoever was hit by the last one can be hit by this one.
        for (i = 0; i < MAX_HITS; i++) {
            // Landing doesn't kick away whoever he just brought down.
            if ((sStarted != PLAYER_MWA_ZORA_JUMPKICK_FINISH) || (sHits[i].blow != BLOW_SLAM)) {
                sHits[i].wait = 0;
            }
        }
        sFlurry = 0;
        sFlurryIsOver = false;
        if (sStarted == PLAYER_MWA_ZORA_PUNCH_KICK) {
            damage = 1;
        } else if (sStarted == PLAYER_MWA_ZORA_JUMPKICK_START) {
            damage = 3;
        }
    }
    if (damage > 0) {
        player->meleeWeaponQuads[0].elem.atDmgInfo.damage = player->meleeWeaponQuads[1].elem.atDmgInfo.damage = damage;
    }
}

RECOMP_HOOK("Player_SetCylinderForAttack") void Brawl_BeforeCylinder(Player* this, u32 dmgFlags, s32 damage, s32 radius) {
    sCylinderOwner = this;
    sCylinderFlags = dmgFlags;
}

RECOMP_HOOK_RETURN("Player_SetCylinderForAttack") void Brawl_AfterCylinder(void) {
    Player* player = sCylinderOwner;

    sCylinderOwner = NULL;
    if ((player == NULL) || (player->transformation != PLAYER_FORM_GORON) || (player->actionFunc != Player_Action_96)) {
        return;
    }
    if (sCylinderFlags & DMG_GORON_POUND) {
        player->cylinder.elem.atDmgInfo.damage = 16;
        player->cylinder.dim.radius = 110;
    } else if (sCylinderFlags & DMG_GORON_SPIKES) {
        player->cylinder.elem.atDmgInfo.damage = 6;
    } else if (sCylinderFlags & DMG_NORMAL_ROLL) {
        player->cylinder.elem.atDmgInfo.damage = (player->speedXZ > 8.0f) ? 4 : 1;
    }
}

RECOMP_HOOK("Player_Action_96") void Brawl_BeforeRoll(Player* this, PlayState* play) {
    sRoller = this;
    sRollerPlay = play;
    sRollerState = this->av1.actionVar1;
}

// The ground shakes much more when he comes down on it.
RECOMP_HOOK_RETURN("Player_Action_96") void Brawl_AfterRoll(void) {
    Player* player = sRoller;

    sRoller = NULL;
    if ((player == NULL) || (player->actionFunc != Player_Action_96) || (sRollerState != 1) ||
        (player->av1.actionVar1 != 2)) {
        return;
    }
    Shake(&player->actor, sRollerPlay, 14, 18, 255);
    Actor_PlaySfx(&player->actor, NA_SE_IT_HAMMER_HIT);
    Actor_SpawnFloorDustRing(sRollerPlay, &player->actor, &player->actor.world.pos, 55.0f, 14, 9.0f, 500, 90, true);
}

// ---- Zora ----

static s32 GetStick(PlayState* play, s16* yaw, f32* magnitude) {
    s16 angle;

    Lib_GetControlStickData(magnitude, &angle, CONTROLLER1(&play->state));
    *yaw = Camera_GetInputDirYaw(GET_ACTIVE_CAM(play)) + angle;
    return *magnitude > 12.0f;
}

// How far the stick has gone around lately. The game wants a perfect circle for this, which is hard with keys.
#define TURN_SAMPLES 14

static s32 sTurns[TURN_SAMPLES];
static s16 sTurnAngle;
static u8 sTurnIsKnown;
static s32 sTurnPlace;

static void FollowStick(PlayState* play) {
    f32 magnitude;
    s16 angle;
    s32 turn = 0;

    Lib_GetControlStickData(&magnitude, &angle, CONTROLLER1(&play->state));
    if (magnitude < 30.0f) {
        sTurnIsKnown = false;
    } else {
        if (sTurnIsKnown) {
            turn = (s16)(angle - sTurnAngle);
            if (ABS_ALT(turn) > 0x6000) {
                turn = 0; // Straight to the other side
                bzero(sTurns, sizeof(sTurns));
            }
        }
        sTurnIsKnown = true;
        sTurnAngle = angle;
    }
    sTurns[sTurnPlace] = turn;
    sTurnPlace = (sTurnPlace + 1) % TURN_SAMPLES;
}

static s32 HasSpunStick(void) {
    s32 sum = 0;
    s32 i;

    for (i = 0; i < TURN_SAMPLES; i++) {
        sum += sTurns[i];
    }
    return ABS_ALT(sum) >= 0xC000; // Three quarters of a circle
}

static void Consider(Player* player, Actor* actor, s16 yaw, f32* best) {
    f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &actor->world.pos);
    s16 to = Math_Vec3f_Yaw(&player->actor.world.pos, &actor->world.pos);
    s32 off = ABS_ALT((s16)(to - yaw));
    f32 score = dist + (off * 0.012f);

    if ((dist > ATTACK_REACH) || (off > 0x3000) || (fabsf(actor->world.pos.y - player->actor.world.pos.y) > 90.0f) ||
        (score >= *best)) {
        return;
    }
    *best = score;
    sTarget = actor;
    sTargetYaw = to;
    sTargetDist = dist;
}

// Whoever is in front of him, or where the stick points
static void FindTarget(PlayState* play, Player* player, s16 yaw) {
    static const u8 sCategories[] = { ACTORCAT_ENEMY, ACTORCAT_BOSS, ACTORCAT_NPC };
    f32 best = 100000.0f;
    Actor* actor;
    s32 i;

    sTarget = NULL;
    if (player->focusActor != NULL) {
        Consider(player, player->focusActor, Math_Vec3f_Yaw(&player->actor.world.pos, &player->focusActor->world.pos), &best);
        if (sTarget != NULL) {
            return;
        }
    }
    for (i = 0; i < ARRAY_COUNT(sCategories); i++) {
        for (actor = play->actorCtx.actorLists[sCategories[i]].first; actor != NULL; actor = actor->next) {
            if ((actor->update == NULL) || (actor->draw == NULL)) {
                continue;
            }
            if (sCategories[i] == ACTORCAT_NPC) {
                NpcData* data = GetNpcData(actor);

                if (!IsAttackable(actor, player) || data->defeated || (data->state == NPC_STATE_DYING)) {
                    continue;
                }
            } else if (!(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
                continue;
            }
            Consider(player, actor, yaw, &best);
        }
    }
    if (Link_IsPvp()) {
        for (i = 0; i < LINK_PEERS; i++) {
            Player* friend = Link_GetFriend(i);

            if (friend != NULL) {
                Consider(player, &friend->actor, yaw, &best);
            }
        }
    }
}

static void Jump(PlayState* play, Player* player) {
    f32 magnitude;
    s16 yaw;
    f32 speed = MAX(player->speedXZ, 0.0f);

    func_8082DC38(player);
    if (GetStick(play, &yaw, &magnitude)) {
        speed = MAX(speed, magnitude * 0.1f);
        player->yaw = player->actor.shape.rot.y = yaw;
    }
    func_80834D50(play, player, &gPlayerAnim_link_normal_jump, JUMP_SPEED, NA_SE_VO_LI_SWORD_N);
    player->speedXZ = MIN(speed, 9.0f);
    player->av2.actionVar2 = 1;
}

static s32 IsBody(Actor* actor) {
    return (actor->category == ACTORCAT_NPC) && (GetNpcData(actor)->state == NPC_STATE_DYING);
}

static s32 IsHere(PlayState* play, Actor* actor) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        if ((Player*)actor == Link_GetFriend(i)) {
            return true;
        }
    }
    return (IsInList(play, actor, ACTORCAT_NPC) || IsInList(play, actor, ACTORCAT_ENEMY)) && (actor->update != NULL);
}

// Who the uppercut takes along: the one he just kicked down, or else a body at his feet when nobody else is close
static Actor* FindPulled(PlayState* play, Player* player) {
    Actor* best = NULL;
    f32 bestDist = BODY_REACH;
    Actor* actor;

    if ((sSlamTime > 0) && (sSlammed != NULL) && IsHere(play, sSlammed) &&
        (Math_Vec3f_DistXZ(&player->actor.world.pos, &sSlammed->world.pos) < SLAM_REACH) &&
        (fabsf(player->actor.world.pos.y - sSlammed->world.pos.y) < 70.0f)) {
        return sSlammed;
    }
    if ((sTarget != NULL) && (sTargetDist < BODY_REACH)) {
        return NULL;
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &actor->world.pos);
        NpcData* data;

        if ((dist >= bestDist) || (actor->update == NULL) || (actor->draw == NULL) || (actor->init != NULL) ||
            !IsBody(actor) || (fabsf(player->actor.world.pos.y - actor->world.pos.y) > 30.0f)) {
            continue;
        }
        data = GetNpcData(actor);
        if (!data->isCut && !data->isHalved && !data->isEaten && (data->gibTimer == 0)) {
            best = actor;
            bestDist = dist;
        }
    }
    return best;
}

static void StartUppercut(PlayState* play, Player* player) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f pos = player->actor.world.pos;
    s16 yaw = player->actor.shape.rot.y;
    s32 i;

    FindTarget(play, player, yaw);
    sPulled = FindPulled(play, player);
    sSlamTime = 0;
    if (sPulled != NULL) {
        sTarget = sPulled;
        sTargetDist = Math_Vec3f_DistXZ(&player->actor.world.pos, &sPulled->world.pos);
        sTargetYaw = Math_Vec3f_Yaw(&player->actor.world.pos, &sPulled->world.pos);
        Pvp_HitAgain(sPulled);
        for (i = 0; i < MAX_HITS; i++) {
            sHits[i].wait = 0;
        }
    }
    if (sTarget != NULL) {
        yaw = sTargetYaw;
    }
    player->yaw = player->actor.shape.rot.y = yaw;
    func_80833864(play, player, PLAYER_MWA_ZORA_PUNCH_COMBO);
    func_80834D50(play, player, NULL, UPPERCUT_SPEED, NA_SE_VO_LI_SWORD_L);
    player->yaw = player->actor.shape.rot.y = yaw;
    player->speedXZ = ((sTarget != NULL) && (sTargetDist > 40.0f)) ? ((sPulled != NULL) ? CLAMP(sTargetDist * 0.15f, 7.0f, 18.0f) : 7.0f) : 3.0f;
    player->av2.actionVar2 = 1;
    player->unk_ADD = 0;
    sUppercut = 1;
    sSpinsLeft = 0;
    sWantsSpin = 0;
    sJuggled = NULL;
    sJuggledPeer = -1;
    pos.y += 4.0f;
    EffectSsBlast_SpawnWhiteCustomScale(play, &pos, &zero, &zero, 60, 110, 7);
    Dust(play, &player->actor.world.pos, 6);
    Actor_PlaySfx(&player->actor, NA_SE_IT_GORON_PUNCH_SWING);
    Shake(&player->actor, play, 2, 5, 140);
}

static void EndUppercut(PlayState* play, Player* player) {
    sUppercut = 0;
    sPulled = NULL;
    if (player->actionFunc == Player_Action_25) {
        func_8082DC38(player);
        PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_link_normal_jump, 1.0f, 4.0f,
                               Animation_GetLastFrame(&gPlayerAnim_link_normal_jump), ANIMMODE_ONCE, -5.0f);
    }
    if (player->transformation == PLAYER_FORM_ZORA) {
        Player_ResetCylinder(player);
    }
}

static void UpdateUppercut(PlayState* play, Player* player) {
    if ((player->actionFunc != Player_Action_25) || (player->transformation != PLAYER_FORM_ZORA) ||
        (sUppercut > UPPERCUT_TIME)) {
        EndUppercut(play, player);
        return;
    }
    sUppercut++;
    player->meleeWeaponAnimation = PLAYER_MWA_ZORA_PUNCH_COMBO;
    player->meleeWeaponState = PLAYER_MELEE_WEAPON_STATE_1;
    player->meleeWeaponQuads[0].elem.atDmgInfo.damage = player->meleeWeaponQuads[1].elem.atDmgInfo.damage = 6;
    // His whole body, because he spins too fast for only a fist
    Player_SetCylinderForAttack(player, DMG_ZORA_PUNCH, 6, 42);
    if ((sUppercut % 3) == 0) {
        Actor_PlaySfx(&player->actor, NA_SE_IT_SWORD_SWING_HARD);
    }
}

// Whoever flies through the air with him, or NULL
static Actor* GetJuggled(PlayState* play, Player* player) {
    if ((sJuggled == NULL) || (!IsInList(play, sJuggled, ACTORCAT_ENEMY) && !IsInList(play, sJuggled, ACTORCAT_NPC)) ||
        (sJuggled->update == NULL) || (Math_Vec3f_DistXYZ(&player->actor.world.pos, &sJuggled->world.pos) > SPIN_REACH) ||
        (sJuggled->bgCheckFlags & BGCHECKFLAG_GROUND)) {
        return NULL;
    }
    return sJuggled;
}

// A body doesn't notice what hits it.
static void HitBody(PlayState* play, Player* player, Actor* actor, BlowType type) {
    const Blow* blow = &sBlows[type];
    Vec3f pos = actor->world.pos;

    pos.y += 20.0f;
    EffectSsHitmark_SpawnCustomScale(play, 0, blow->mark, &pos);
    Actor_PlaySfx(&player->actor, blow->sfxId);
    Actor_PlaySfx(actor, blow->sfxId2);
    Shake(&player->actor, play, blow->quake, blow->quakeTime, blow->rumble);
    if (GetNpcData(actor)->canBleed) {
        Blood_SpawnHit(play, &pos);
    }
    sStop = MAX(sStop, blow->stop);
    player->actor.freezeTimer = MAX(player->actor.freezeTimer, sStop + 1);
    actor->freezeTimer = MAX(actor->freezeTimer, blow->stop + 1);
}

// Another player can't be held in front of him, so he goes after them. The stick still says where the kick sends them.
static void FollowFriend(Player* player) {
    Player* friend = (sJuggledPeer >= 0) ? Link_GetFriend(sJuggledPeer) : NULL;
    f32 dist;
    f32 up;

    if (friend == NULL) {
        return;
    }
    dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &friend->actor.world.pos);
    up = friend->actor.world.pos.y - player->actor.world.pos.y;
    if ((dist > 260.0f) || (fabsf(up) > 160.0f)) {
        return;
    }
    player->yaw = Math_Vec3f_Yaw(&player->actor.world.pos, &friend->actor.world.pos);
    player->actor.shape.rot.y = player->yaw;
    player->speedXZ = CLAMP((dist - 22.0f) * 0.35f, 0.0f, 18.0f);
    player->actor.velocity.y = CLAMP(up * 0.3f, -5.0f, 9.0f) + 1.0f;
}

// Takes someone along through the air, unless there is a wall in between.
static void HoldInFront(PlayState* play, Player* player, Actor* actor, s16 yaw, f32 ahead, f32 side, f32 up) {
    Vec3f to = player->actor.world.pos;
    Vec3f from = actor->world.pos;
    CollisionPoly* poly;
    Vec3f hit;
    s32 bgId;

    to.x += (Math_SinS(yaw) * ahead) + (Math_CosS(yaw) * side);
    to.y += up;
    to.z += (Math_CosS(yaw) * ahead) - (Math_SinS(yaw) * side);
    from.y += 10.0f;
    if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        actor->world.pos.x += (to.x - actor->world.pos.x) * 0.5f;
        actor->world.pos.y += (to.y - actor->world.pos.y) * 0.5f;
        actor->world.pos.z += (to.z - actor->world.pos.z) * 0.5f;
    }
}

// The same for a body, which flies on from there
static void CarryBody(PlayState* play, Player* player, Actor* actor, s16 yaw, f32 side, f32 up, f32 speed, f32 rise) {
    Vec3f before = actor->world.pos;
    Vec3f shift;
    Vec3f velocity;

    HoldInFront(play, player, actor, yaw, 30.0f, side, up);
    actor->world.rot.y = yaw;
    actor->speed = speed;
    actor->velocity.y = rise;
    // A guard's body has a will of its own.
    Math_Vec3f_Diff(&actor->world.pos, &before, &shift);
    velocity.x = Math_SinS(yaw) * speed;
    velocity.y = rise;
    velocity.z = Math_CosS(yaw) * speed;
    Guard_ThrowRagdoll(actor, &shift, &velocity);
}

static void ThrowBody(PlayState* play, Player* player, Actor* actor, BlowType type, s16 yaw) {
    const Blow* blow = &sBlows[type];
    Lifted* lifted = FindLifted(actor);

    HitBody(play, player, actor, type);
    Reactions_ThrowBody(play, actor, yaw, blow->throwSpeed, blow->throwUp);
    if (type == BLOW_SLAM) {
        Reactions_SetBounces(actor);
        sSlammed = actor;
        sSlamTime = SLAM_TIME;
        sComesDown = 40;
    } else if (lifted != NULL) {
        lifted->actor = NULL;
    }
    FollowDown(actor, type == BLOW_SLAM);
    Corpse_TellThrow(actor);
}

// The living feel the uppercut by themselves once they are close enough. The dead need some help.
static void PullUp(PlayState* play, Player* player) {
    s16 yaw = player->actor.shape.rot.y;

    if (sPulled == NULL) {
        return;
    }
    if (!IsHere(play, sPulled)) {
        sPulled = NULL;
        return;
    }
    if (Link_IsFriend(sPulled)) {
        return; // His own game moves him.
    }
    if (!IsBody(sPulled)) {
        if (sJuggled == NULL) {
            HoldInFront(play, player, sPulled, yaw, 26.0f, 0.0f, 0.0f);
        }
        return;
    }
    if (sUppercut < 4) {
        CarryBody(play, player, sPulled, yaw, 0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }
    ThrowBody(play, player, sPulled, BLOW_UPPERCUT, yaw);
    sJuggled = sPulled;
    sSpinsLeft = SPINS;
    sPulled = NULL;
}

static void StartSpin(PlayState* play, Player* player) {
    f32 magnitude;
    s16 yaw;
    s32 i;

    sWantsSpin = 0;
    sSpin = 1;
    sSpinsLeft--;
    if (GetStick(play, &yaw, &magnitude)) {
        sSpinYaw = yaw;
        sSpinSpeed = MIN(magnitude * 0.14f, 8.0f);
    } else {
        sSpinYaw = player->actor.shape.rot.y;
        sSpinSpeed = 2.5f;
    }
    for (i = 0; i < MAX_HITS; i++) {
        sHits[i].wait = 0;
    }
    player->actor.velocity.y = 4.0f;
    Player_PlaySfx(player, NA_SE_IT_ZORA_KICK_SWING);
}

static void EndSpin(Player* player) {
    sSpin = 0;
    if (player->transformation == PLAYER_FORM_ZORA) {
        Player_ResetCylinder(player);
    }
}

static void UpdateSpin(PlayState* play, Player* player) {
    Actor* actor;
    f32 magnitude;
    s16 yaw;

    if ((player->actionFunc != Player_Action_25) || (player->transformation != PLAYER_FORM_ZORA) || (sSpin > SPIN_TIME)) {
        EndSpin(player);
        return;
    }
    // He can still steer.
    if (GetStick(play, &yaw, &magnitude)) {
        Math_ScaledStepToS(&sSpinYaw, yaw, 0x1000);
        Math_StepToF(&sSpinSpeed, MIN(magnitude * 0.14f, 8.0f), 1.5f);
    }
    player->yaw = player->actor.shape.rot.y = sSpinYaw;
    player->speedXZ = sSpinSpeed;
    Player_SetCylinderForAttack(player, DMG_ZORA_PUNCH, 3, 50);
    FollowFriend(player);

    actor = GetJuggled(play, player);
    if (actor != NULL) {
        // A little higher than him
        if (IsBody(actor)) {
            CarryBody(play, player, actor, sSpinYaw, 0.0f, 10.0f, sSpinSpeed, 5.0f);
            if (sSpin == 3) {
                HitBody(play, player, actor, BLOW_SPIN);
                FollowDown(actor, false);
                Corpse_TellThrow(actor);
            }
        } else {
            HoldInFront(play, player, actor, sSpinYaw, 30.0f, 0.0f, 10.0f);
            StartPush(actor, sSpinYaw, sSpinSpeed, 5.0f);
        }
    }
    sSpin++;
}

static u8 sIsRefused; // The button still says that he could talk.

static s32 IsFree(PlayState* play, Player* player) {
    return (player->transformation == PLAYER_FORM_ZORA) && Guns_IsFree(play, player) && IsSafeToAttack(play, player) &&
           (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && (player->currentBoots != PLAYER_BOOTS_ZORA_UNDERWATER) &&
           (player->csAction == PLAYER_CSACTION_NONE) && !(player->stateFlags1 & PLAYER_STATE1_400000);
}

static s32 CanJump(PlayState* play, Player* player) {
    if (player->actionFunc == Player_Action_84) {
        return IsZoraAttack(player) && (player->skelAnime.curFrame > GetLastHitFrame(player));
    }
    return (player->actionFunc != Player_Action_29) && (player->actionFunc != Player_Action_25);
}

// The game wants this button for something else.
static s32 IsAButtonFree(PlayState* play, Player* player) {
    u16 action = play->interfaceCtx.aButtonDoAction;

    return !Player_IsZTargeting(player) && !Guns_AreAimed() &&
           ((action == DO_ACTION_NONE) || (action == DO_ACTION_ATTACK) || (action == DO_ACTION_PUTAWAY) ||
            (action == DO_ACTION_JUMP) || ((action == DO_ACTION_SPEAK) && sIsRefused));
}

static void EndFlip(Player* player) {
    if (sFlipCylinder != NULL) {
        sFlipCylinder = NULL;
        if (player->transformation == PLAYER_FORM_ZORA) {
            Player_ResetCylinder(player);
        }
    }
}

static void UpdateLifted(PlayState* play, Player* player) {
    s32 i;

    if (player->actionFunc != Player_Action_29) {
        EndFlip(player);
    }
    for (i = 0; i < MAX_LIFTED; i++) {
        Lifted* lifted = &sLifted[i];
        Actor* actor = lifted->actor;

        if (actor == NULL) {
            continue;
        }
        if ((!IsInList(play, actor, ACTORCAT_ENEMY) && !IsInList(play, actor, ACTORCAT_NPC)) || (actor->update == NULL) ||
            (--lifted->time <= 0) || (!lifted->isDown && (player->actionFunc != Player_Action_29))) {
            lifted->actor = NULL;
        } else if (lifted->isDown && !IsBody(actor)) {
            lifted->actor = NULL; // The push does the rest.
        } else if (lifted->isDown && (actor->freezeTimer <= 1) &&
                   ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) || (actor->world.pos.y <= (actor->floorHeight + 3.0f)))) {
            lifted->actor = NULL; // See UpdateFalling
        }
    }
}

static void Burst(PlayState* play, Actor* actor) {
    Vec3f pos = actor->world.pos;
    s32 i;

    if (actor->floorHeight > BGCHECK_Y_MIN) {
        pos.y = actor->floorHeight;
    }
    if (!Corpse_Smash(play, actor)) {
        return;
    }
    if (sCraterFrame != play->gameplayFrames) { // One is enough for a whole group.
        sCraterFrame = play->gameplayFrames;
        Destruction_Slam(play, &pos, 50.0f);
    }
    Brawl_ShowImpact(play, actor, &pos, true);
    Blood_SplashPlayer(play, &pos, 170.0f, 6, 1.2f);
    FreezeFrames_OnImpact(play, actor);

    // There is nothing left to go on with.
    if (sSlammed == actor) {
        sSlammed = NULL;
        sSlamTime = 0;
    }
    if (sJuggled == actor) {
        sJuggled = NULL;
    }
    if (sPulled == actor) {
        sPulled = NULL;
    }
    for (i = 0; i < MAX_LIFTED; i++) {
        if (sLifted[i].actor == actor) {
            sLifted[i].actor = NULL;
        }
    }
}

static void UpdateFalling(PlayState* play, Player* player) {
    s32 i;

    for (i = 0; i < MAX_FALLING; i++) {
        Falling* falling = &sFalling[i];
        Actor* actor = falling->actor;
        Lifted* lifted;
        f32 up;
        s32 hasLanded;

        if (actor == NULL) {
            continue;
        }
        if (!IsInList(play, actor, ACTORCAT_NPC) || (actor->update == NULL) || (--falling->time <= 0)) {
            falling->actor = NULL;
            continue;
        }
        lifted = FindLifted(actor);
        if ((actor->freezeTimer > 1) || (actor == sPulled) || ((lifted != NULL) && !lifted->isDown) ||
            ((actor == sJuggled) && (sSpin > 0))) {
            continue; // Not on the way down yet
        }
        up = actor->world.pos.y - actor->floorHeight;
        hasLanded = IsBody(actor) && GetNpcData(actor)->hasLanded;
        if (!hasLanded && !(IsBody(actor) && GetNpcData(actor)->isRagdoll)) { // A limp one seems to be on the ground too early.
            hasLanded = (up <= 3.0f) || ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) && (up < 12.0f));
        }
        if (!hasLanded) {
            falling->wasUp |= up > 8.0f;
        } else if (falling->wasUp) {
            falling->actor = NULL;
            if (IsBody(actor)) {
                Burst(play, actor);
            }
        }
    }

    // What happens to another player is only known once his own game says that he is dead.
    if (sFallingPeer >= 0) {
        Player* friend = Link_GetFriend(sFallingPeer);

        if ((friend == NULL) || (--sFallingPeerTime <= 0)) {
            sFallingPeer = -1;
        } else if (Vest_GetBody(&friend->actor) != NULL) {
            Burst(play, &friend->actor);
            sFallingPeer = -1;
        }
    }

    if (sComesDown > 0) {
        sComesDown--;
        if (player->transformation != PLAYER_FORM_ZORA) {
            sComesDown = 0;
        } else if ((player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && (player->actor.freezeTimer <= 1)) {
            sComesDown = 0;
            Actor_PlaySfx(&player->actor, NA_SE_IT_HAMMER_HIT);
            Actor_SpawnFloorDustRing(play, &player->actor, &player->actor.world.pos, 26.0f, 9, 6.0f, 300, 50, true);
            ModCamera_ShakeAny(play, 8, 4, 200, 10);
            Rumble_Request(0.0f, 220, 12, 80);
        }
    }
}

// As a Zora he can jump right next to someone, so they only talk to him when he looks at them (Z).
static void RefuseTalk(PlayState* play, Player* player) {
    Actor* actor = player->talkActor;

    if ((actor != NULL) && (actor->category == ACTORCAT_NPC) && (player->focusActor == NULL) &&
        (actor->flags & ACTOR_FLAG_ATTENTION_ENABLED) && !(actor->flags & ACTOR_FLAG_TALK_OFFER_AUTO_ACCEPTED) &&
        !Player_IsZTargeting(player) && !Guns_AreAimed() && IsFree(play, player) &&
        !CHECK_BTN_ANY(CONTROLLER1(&play->state)->press.button, BTN_CLEFT | BTN_CDOWN | BTN_CRIGHT)) {
        player->talkActor = NULL;
        player->stateFlags2 &= ~PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER;
        if (play->interfaceCtx.aButtonDoAction == DO_ACTION_SPEAK) {
            sIsRefused = true;
        }
    }
}

void Brawl_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Input* input = CONTROLLER1(&play->state);
    s32 i;

    if (player == NULL) {
        return;
    }
    // The dead can't be hit anymore, so the kick that ends it would never come. He'd hang in the air above them until they
    // are back.
    if ((sJuggledPeer >= 0) && ((--sJuggledPeerTime <= 0) || (Link_GetFriend(sJuggledPeer) == NULL) ||
                                Vest_IsFriendDead(sJuggledPeer) || Vest_IsFriendBlownUp(sJuggledPeer))) {
        sJuggledPeer = -1;
    }
    UpdatePushes(play);
    UpdateLifted(play, player);
    UpdateFalling(play, player);
    FollowStick(play);
    for (i = 0; i < MAX_HITS; i++) {
        if (sHits[i].wait > 0) {
            sHits[i].wait--;
        } else {
            sHits[i].actor = NULL;
        }
    }
    sIsRefused = false;
    RefuseTalk(play, player);
    if (sStop > 0) {
        // The game doesn't look at the buttons while he stands still, so they are kept for afterwards.
        sStop--;
        if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
            sHeldB = true;
        }
        if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
            sWantsJump = 6;
        }
        return;
    }
    if (sHeldB) {
        sHeldB = false;
        input->press.button |= BTN_B;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        sLastPress = 0;
    } else if (sLastPress < 100) {
        sLastPress++;
    }
    if (sWantsSpin > 0) {
        sWantsSpin--;
    }
    DECR(sSlamTime);
    if ((sUppercut > 0) || (sSpin > 0)) {
        if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
            input->press.button &= ~BTN_B;
            sWantsSpin = 10;
        }
        if (sUppercut > 0) {
            UpdateUppercut(play, player);
            PullUp(play, player);
        } else {
            UpdateSpin(play, player);
        }
        if ((sUppercut > 0) || (sSpin > 0)) {
            return;
        }
    }
    if (player->actionFunc != Player_Action_25) {
        sSpinsLeft = 0;
        if (player->actionFunc != Player_Action_29) {
            sJuggledPeer = -1;
            sJuggled = NULL;
            if (sSpared != NULL) {
                if (IsInList(play, sSpared, ACTORCAT_ENEMY) && (sSpared->colChkInfo.health > 1)) {
                    sSpared->colChkInfo.health = 1; // One more touch is enough.
                }
                sSpared = NULL;
            }
        }
    } else if ((sWantsSpin > 0) || CHECK_BTN_ALL(input->press.button, BTN_B)) {
        if ((sSpinsLeft > 0) && (player->transformation == PLAYER_FORM_ZORA)) {
            input->press.button &= ~BTN_B;
            StartSpin(play, player);
            return;
        }
        if (sWantsSpin > 0) {
            sWantsSpin = 0;
            input->press.button |= BTN_B; // The last one is a normal kick, which sends them away.
        }
    }
    if (IsZoraAttack(player)) {
        sCombo = player->unk_ADD;
        sComboTime = 9;
    } else if (sComboTime > 0) {
        sComboTime--;
        if (CHECK_BTN_ALL(input->press.button, BTN_B) && (player->transformation == PLAYER_FORM_ZORA)) {
            player->unk_ADD = CLAMP(sCombo, 0, 2);
            player->unk_ADC = -1; // Or the game forgets it
        }
    }
    if (!IsFree(play, player)) {
        sWantsJump = 0;
        return;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_B) && !Guns_AreOut() &&
        (Player_GetMeleeWeaponHeld(player) != PLAYER_MELEEWEAPON_NONE) &&
        !(player->stateFlags1 & PLAYER_STATE1_ZORA_BOOMERANG_THROWN) && HasSpunStick()) {
        input->press.button &= ~BTN_B;
        bzero(sTurns, sizeof(sTurns));
        StartUppercut(play, player);
        return;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_A) && IsAButtonFree(play, player)) {
        input->press.button &= ~BTN_A;
        sWantsJump = 6;
    }
    if (sWantsJump > 0) {
        sWantsJump--;
        if (CanJump(play, player)) {
            sWantsJump = 0;
            Jump(play, player);
        }
    }
}

// Faster than the game does it, and what comes after the last frame that hits is left out if he wants to go on.
RECOMP_HOOK("Player_Action_84") void Brawl_BeforeAttack(Player* this, PlayState* play) {
    f32 last;
    f32 magnitude;
    s16 yaw;

    sRunner = NULL;
    if ((this->actor.id != ACTOR_PLAYER) || !IsZoraAttack(this)) {
        return;
    }
    sRunner = this;
    sRunnerPlay = play;
    this->skelAnime.playSpeed = PLAYER_ANIM_ADJUSTED_SPEED * 1.35f;
    last = GetLastHitFrame(this);
    if ((this->meleeWeaponAnimation == PLAYER_MWA_ZORA_PUNCH_KICK) && !sFlurryIsOver) {
        this->skelAnime.playSpeed = PLAYER_ANIM_ADJUSTED_SPEED * 2.6f;
        this->av2.actionVar2 = 0;
        if (this->skelAnime.curFrame >= 8.2f) {
            s32 i;

            sFlurry++;
            for (i = 0; i < MAX_HITS; i++) {
                sHits[i].wait = 0;
            }
            if ((sFlurry < FLURRY_LEAST) || ((sFlurry < FLURRY_MOST) && (sLastPress <= 7))) {
                this->skelAnime.curFrame = 5.0f;
                Player_PlaySfx(this, NA_SE_IT_SWORD_SWING_HARD);
            } else {
                sFlurryIsOver = true;
                this->skelAnime.curFrame = 3.0f;
                this->meleeWeaponQuads[0].elem.atDmgInfo.damage = this->meleeWeaponQuads[1].elem.atDmgInfo.damage = 4;
                Player_PlaySfx(this, NA_SE_IT_ZORA_KICK_SWING);
            }
        }
        return;
    }
    if (CHECK_BTN_ALL(CONTROLLER1(&play->state)->press.button, BTN_B)) {
        this->av2.actionVar2 = 1; // The game would only see this in its next update.
    }
    if ((this->skelAnime.curFrame > (last + 0.5f)) &&
        ((this->av2.actionVar2 != 0) ||
         ((this->skelAnime.curFrame > (last + 2.5f)) && GetStick(play, &yaw, &magnitude)))) {
        this->skelAnime.curFrame = this->skelAnime.endFrame;
    }
}

RECOMP_HOOK_RETURN("Player_Action_84") void Brawl_AfterAttack(void) {
    Player* player = sRunner;
    f32 magnitude;
    f32 speed;
    s16 yaw;
    s32 hasStick;

    sRunner = NULL;
    if ((player == NULL) || !IsZoraAttack(player) || (player->speedXZ < 0.0f) ||
        !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) {
        return;
    }
    hasStick = GetStick(sRunnerPlay, &yaw, &magnitude);
    if (!hasStick) {
        yaw = player->actor.shape.rot.y;
    }
    FindTarget(sRunnerPlay, player, yaw);
    if (sTarget != NULL) {
        f32 gap = sTargetDist - 34.0f;

        // Closes in on them, and stays with them when they back off
        yaw = sTargetYaw;
        speed = CLAMP(gap * 0.45f, 0.0f, hasStick ? 11.0f : 10.0f);
        if (player->skelAnime.curFrame > GetLastHitFrame(player)) {
            speed *= 0.6f;
        }
        Math_ScaledStepToS(&player->actor.shape.rot.y, yaw, 0x2000);
    } else {
        speed = hasStick ? MIN(magnitude * 0.125f, 7.5f) : 0.0f;
        Math_ScaledStepToS(&player->actor.shape.rot.y, yaw, 0xC00);
    }
    player->yaw = player->actor.shape.rot.y;
    player->speedXZ = speed;
}

static Actor* FindHeld(void) {
    s32 i;

    for (i = 0; i < MAX_LIFTED; i++) {
        if ((sLifted[i].actor != NULL) && !sLifted[i].isDown) {
            return sLifted[i].actor;
        }
    }
    return NULL;
}

// He jumps higher than most people are, but his feet go around below him.
RECOMP_HOOK("CollisionCheck_SetAT") void Brawl_BeforeSetAttack(PlayState* play, CollisionCheckContext* colChkCtx, Collider* collider) {
    if ((collider != NULL) && (collider == sFlipCylinder)) {
        ColliderCylinder* cylinder = (ColliderCylinder*)collider;

        cylinder->dim.yShift -= FLIP_DEPTH;
        cylinder->dim.height += FLIP_DEPTH;
    }
}

// In the air he turns towards whoever he's about to kick.
RECOMP_HOOK("Player_Action_29") void Brawl_BeforeJumpAttack(Player* this, PlayState* play) {
    static const f32 sSides[MAX_LIFTED] = { 0.0f, 20.0f, -20.0f, 36.0f };
    s32 isHolding = false;
    f32 frame;
    s32 i;

    if ((this->actor.id != ACTOR_PLAYER) || (this->transformation != PLAYER_FORM_ZORA) ||
        (this->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) {
        return;
    }
    this->skelAnime.playSpeed = PLAYER_ANIM_ADJUSTED_SPEED * 1.5f;
    frame = this->skelAnime.curFrame;
    if (frame < FLIP_START) {
        sHasFlipped = sHasKicked = false;
    }
    if (GetJuggled(play, this) != NULL) {
        if (FindLifted(sJuggled) == NULL) {
            Lift(sJuggled, false); // Still in the air from something else
        }
    }
    if ((frame >= FLIP_START) && (frame < FLIP_END)) {
        Player_SetCylinderForAttack(this, DMG_ZORA_PUNCH, 3, 46);
        sFlipCylinder = &this->cylinder.base;
    } else if ((frame >= KICK_FULL) && (frame < 12.0f) && ((FindHeld() != NULL) || (sJuggledPeer >= 0))) {
        Player_SetCylinderForAttack(this, DMG_ZORA_PUNCH, 4, 46); // So that the kick doesn't miss them
        sFlipCylinder = &this->cylinder.base;
    } else {
        EndFlip(this);
    }
    if (frame >= FLIP_END) {
        for (i = 0; i < MAX_HITS; i++) {
            if (sHits[i].blow == BLOW_FLIP) {
                sHits[i].wait = 0;
            }
        }
        if (!sHasKicked && (sJuggledPeer >= 0) && (Link_GetFriend(sJuggledPeer) != NULL)) {
            Pvp_HitAgain(&Link_GetFriend(sJuggledPeer)->actor); // The kick isn't part of the flip.
        }
        sHasKicked = true;
    }
    for (i = 0; i < MAX_LIFTED; i++) {
        Actor* actor = sLifted[i].actor;

        if ((actor == NULL) || sLifted[i].isDown) {
            continue;
        }
        isHolding = true;
        if (!IsBody(actor)) {
            HoldInFront(play, this, actor, this->actor.shape.rot.y, 30.0f, sSides[i], 4.0f);
            StartPush(actor, this->actor.shape.rot.y, 2.0f, 4.0f);
            continue;
        }
        CarryBody(play, this, actor, this->actor.shape.rot.y, sSides[i], 4.0f, 2.0f, 4.0f);
        if ((frame >= FLIP_START) && (frame < FLIP_END) && !sHasFlipped && (sJuggled == actor) && (FindHit(actor) == NULL)) {
            sHasFlipped = true;
            HitBody(play, this, actor, BLOW_FLIP);
            this->actor.velocity.y = MAX(this->actor.velocity.y, 5.5f);
        } else if (frame >= KICK_FULL) {
            sLifted[i].isDown = true;
            ThrowBody(play, this, actor, BLOW_SLAM, this->actor.shape.rot.y);
            this->actor.velocity.y = MIN(this->actor.velocity.y, -7.0f);
            if (sJuggled == actor) {
                sJuggled = NULL;
            }
        }
    }
    if (isHolding) {
        Math_StepToF(&this->speedXZ, 3.0f, 2.0f);
        return;
    }
    if (sJuggledPeer >= 0) {
        FollowFriend(this);
        return;
    }
    FindTarget(play, this, this->actor.shape.rot.y);
    if (sTarget != NULL) {
        Math_ScaledStepToS(&this->actor.shape.rot.y, sTargetYaw, 0x800);
        this->yaw = this->actor.shape.rot.y;
        if (sTargetDist > 40.0f) {
            Math_StepToF(&this->speedXZ, 10.0f, 1.0f);
        }
    }
}

// One leg straight out in front of him, with the foot this far above the hip. The other one hangs down, or stands.
static void PoseKick(Vec3s* joints, s32 isLeft, f32 height, f32 part) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    Frame rootFrame;
    Frame waist;
    Frame lower;
    Vec3f root;
    s32 i;

    root.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    root.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    root.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &rootFrame);
    GetJointFrame(&rootFrame, &joints[JOINT_WAIST], &waist);
    GetJointFrame(&waist, &joints[JOINT_LOWER], &lower);
    for (i = 0; i < 2; i++) {
        s32 leg = (i > 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        Vec3f hip = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * ((i > 0) ? 1.0f : -1.0f));
        Vec3f pole = { 0.0f, 0.4f, 1.0f };
        Vec3f to = hip;
        Vec3s posed[2];
        Frame first;
        Frame second;

        if (i == isLeft) {
            to.y += height;
            to.z += 26.0f;
            pole.y = 1.0f;
            pole.z = 0.2f;
        } else {
            to.y -= 24.0f;
            to.z -= 3.0f;
        }
        Bend(&hip, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&posed[0], &lower, &first);
        SetJoint(&posed[1], &first, &second);
        BlendJoint(&joints[leg], &posed[0], part);
        BlendJoint(&joints[leg + 1], &posed[1], part);
    }
}

static void TurnBody(Vec3s* joints, s16 spin) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Frame turned = sWorld;
    Frame rootFrame;

    turned.x.x = Math_CosS(spin);
    turned.x.z = -Math_SinS(spin);
    turned.z.x = Math_SinS(spin);
    turned.z.z = Math_CosS(spin);
    GetJointFrame(&turned, &joints[JOINT_ROOT], &rootFrame);
    SetJoint(&joints[JOINT_ROOT], &sWorld, &rootFrame);
}

// The game has no animation for this, so the arm and the turning are added to its own punch.
static PlayState* sPosePlay;
static Vec3f sPosBefore;

RECOMP_HOOK("AnimTaskQueue_Update") void Brawl_BeforeAnimations(PlayState* play, AnimTaskQueue* queue) {
    Player* player = GET_PLAYER(play);

    sPosePlay = play;
    if (player != NULL) {
        sPosBefore = player->actor.world.pos;
    }
}

RECOMP_HOOK_RETURN("AnimTaskQueue_Update") void Brawl_AfterAnimations(void) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    PlayState* play = sPosePlay;
    Player* player;
    Vec3s* joints;
    Vec3s posed[2];
    Frame turned;
    Frame rootFrame;
    Frame upper;
    Frame first;
    Frame second;
    Vec3f root;
    Vec3f shoulder;
    Vec3f to;
    Vec3f pole = { -1.0f, 0.0f, 0.3f };
    f32 part;
    s16 spin;

    sPosePlay = NULL;
    if ((play != NULL) && GunExec_IsActive() && ((player = GET_PLAYER(play)) != NULL)) {
        GunExec_Pose(player->skelAnime.jointTable);
        return;
    }
    // The punches themselves also move him forward, which would end inside of whoever he hits.
    if ((play != NULL) && ((player = GET_PLAYER(play)) != NULL) && IsZoraAttack(player) && (sTarget != NULL) &&
        (sTargetDist < 40.0f)) {
        player->actor.world.pos.x = sPosBefore.x;
        player->actor.world.pos.z = sPosBefore.z;
    }
    if ((play != NULL) && ((player = GET_PLAYER(play)) != NULL) && (player->transformation == PLAYER_FORM_ZORA)) {
        static const f32 sHeights[] = { 6.0f, 16.0f, -6.0f, 11.0f };

        joints = player->skelAnime.jointTable;
        if (Izuna_IsActive()) {
            Izuna_Pose(joints);
        } else if (sSpin > 0) {
            PoseKick(joints, sSpinsLeft & 1, 5.0f, 1.0f);
            TurnBody(joints, (s16)(s32)((sSpin / (f32)SPIN_TIME) * 0x10000));
        } else if (IsZoraAttack(player) && (player->meleeWeaponAnimation == PLAYER_MWA_ZORA_PUNCH_KICK) && !sFlurryIsOver) {
            PoseKick(joints, sFlurry & 1, sHeights[sFlurry % ARRAY_COUNT(sHeights)],
                     CLAMP((player->skelAnime.curFrame - 4.0f) * 0.4f, 0.0f, 1.0f));
        }
    }
    if ((sUppercut == 0) || (play == NULL) || ((player = GET_PLAYER(play)) == NULL) ||
        (player->transformation != PLAYER_FORM_ZORA) || (player->actionFunc != Player_Action_25)) {
        return;
    }
    joints = player->skelAnime.jointTable;
    part = MIN(CLAMP(sUppercut / 3.0f, 0.0f, 1.0f), CLAMP((UPPERCUT_TIME + 1 - sUppercut) / 3.0f, 0.0f, 1.0f));
    // Two times around
    spin = (s16)(s32)((MIN(sUppercut, UPPERCUT_TIME) / (f32)UPPERCUT_TIME) * 0x20000);

    turned = sWorld;
    turned.x.x = Math_CosS(spin);
    turned.x.z = -Math_SinS(spin);
    turned.z.x = Math_SinS(spin);
    turned.z.z = Math_CosS(spin);
    root.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    root.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    root.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;

    // The arm first, as if he didn't turn
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &rootFrame);
    GetJointFrame(&rootFrame, &joints[JOINT_UPPER], &upper);
    shoulder = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, -shape->shoulder.z);
    to = shoulder;
    to.x += 2.0f;
    to.y += 40.0f;
    to.z += 5.0f;
    Bend(&shoulder, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
    SetJoint(&posed[0], &upper, &first);
    SetJoint(&posed[1], &first, &second);
    BlendJoint(&joints[JOINT_RIGHT_SHOULDER], &posed[0], part);
    BlendJoint(&joints[JOINT_RIGHT_FOREARM], &posed[1], part);

    GetJointFrame(&turned, &joints[JOINT_ROOT], &rootFrame);
    SetJoint(&joints[JOINT_ROOT], &sWorld, &rootFrame);
}
