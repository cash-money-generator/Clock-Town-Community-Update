#include "gun_executions.h"
#include "base.h"
#include "deathblow.h"
#include "flesh.h"
#include "recompconfig.h"
#include "vehicle_body.h"
#include "variety.h"

extern PlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru_hit;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Lside_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Rside_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Rside_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_Rside_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_jump_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_jump_kiru_finsh_end;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_jump_rollkiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_normal_kiru;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_pierce_kiru_finsh;
extern PlayerAnimationHeader gPlayerAnim_link_fighter_pierce_kiru_finsh_end;

// Finishing off an NPC that is down on their knees, in the style of a deathblow.
//
// The player's own update function is paused while this plays, just like the NPC's.

#define MAX_STEPS 4
#define APPROACH_FRAMES 2
#define BLOW_SPEED 2.4f // Of the ones that are posed here
#define CAN_LEAVE 3 // Frames after the kill until he can go on with something else
#define STRIKE_DISTANCE 130.0f
// Of the one through the mouth
#define TWIST_FRAME 13
#define KICK_START 22
#define KICK_HIT 5
#define KICK_END 11

// These two belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);
PlayerAnimationHeader* Player_GetIdleAnim(Player* player);

typedef enum {
    EVENT_NONE,
    EVENT_STAB,
    EVENT_MOUTH,
    EVENT_KICK_OFF,
    EVENT_PULL_OUT,
    EVENT_SLASH,
    EVENT_SLASH_ARM,
    EVENT_SLASH_HEAD,
    EVENT_SPLIT,
    EVENT_FALL_FORWARD,
    EVENT_BASH, // These are for the bat
    EVENT_SMASH,
    EVENT_HOME_RUN,
} ExecutionEvent;

typedef struct {
    PlayerAnimationHeader* anims[2]; // One-handed and two-handed
    f32 speed;
    u8 frames;
    u8 event;
    u8 eventFrame;
    u8 hitStop; // How long everything freezes on impact
    f32 leap;
} ExecutionStep;

typedef struct {
    f32 distance;
    ExecutionStep steps[MAX_STEPS];
} ExecutionMove;

typedef enum {
    MOVE_MOUTH,
    MOVE_IMPALE,
    MOVE_OVERHEAD,
    MOVE_DECAPITATE,
    MOVE_FLURRY,
    MOVE_BACKSTAB,
    MOVE_BAT_SMASH,
    MOVE_BAT_FLURRY,
    MOVE_BAT_HOME_RUN,
    MOVE_COUNT,
} ExecutionMoveId;

static ExecutionMove sMoves[MOVE_COUNT] = {
    // In through the mouth and out of the back of the head. Then he puts his foot on their chest and kicks them off the blade.
    { 33.0f,
      {
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh }, 1.00f, 34,
            EVENT_MOUTH, 3, 5, 0.0f },
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh_end, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end }, 0.70f,
            20, EVENT_NONE, 0, 0, 0.0f },
      } },
    // Straight through the chest, a long pause, then the blade comes out.
    { 36.0f,
      {
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh }, 2.20f, 6,
            EVENT_STAB, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh_end, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end }, 2.00f,
            6, EVENT_PULL_OUT, 1, 0, 0.0f },
      } },
    // Leaps up and brings the blade down.
    { 40.0f,
      {
          { { &gPlayerAnim_link_fighter_jump_rollkiru, &gPlayerAnim_link_fighter_Lpower_jump_kiru }, 2.40f, 4, EVENT_NONE,
            0, 0, 34.0f },
          { { &gPlayerAnim_link_fighter_jump_kiru_finsh, &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit }, 1.60f, 3,
            EVENT_SPLIT, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_jump_kiru_finsh_end, &gPlayerAnim_link_fighter_Lpower_jump_kiru_end }, 2.30f, 5,
            EVENT_NONE, 0, 0, 0.0f },
      } },
    // One clean cut. The body stays on its knees for a moment.
    { 38.0f,
      {
          { { &gPlayerAnim_link_fighter_Rside_kiru_finsh, &gPlayerAnim_link_fighter_LRside_kiru_finsh }, 2.00f, 4,
            EVENT_SLASH_HEAD, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_Rside_kiru_finsh_end, &gPlayerAnim_link_fighter_LRside_kiru_finsh_end }, 2.00f, 8,
            EVENT_FALL_FORWARD, 3, 0, 0.0f },
      } },
    // Three cuts, each worse than the last.
    { 38.0f,
      {
          { { &gPlayerAnim_link_fighter_normal_kiru, &gPlayerAnim_link_fighter_Lnormal_kiru }, 2.60f, 2, EVENT_SLASH, 1, 0,
            0.0f },
          { { &gPlayerAnim_link_fighter_Rside_kiru, &gPlayerAnim_link_fighter_LRside_kiru }, 2.60f, 2, EVENT_SLASH_ARM, 1,
            0, 0.0f },
          { { &gPlayerAnim_link_fighter_Lside_kiru_finsh, &gPlayerAnim_link_fighter_LLside_kiru_finsh }, 2.40f, 4,
            EVENT_SLASH_HEAD, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_Lside_kiru_finsh_end, &gPlayerAnim_link_fighter_LLside_kiru_finsh_end }, 2.00f, 7,
            EVENT_FALL_FORWARD, 2, 0, 0.0f },
      } },
    // From behind: lifted up on the blade, then dropped.
    { 32.0f,
      {
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh }, 2.20f, 8,
            EVENT_STAB, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_pierce_kiru_finsh_end, &gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end }, 2.00f,
            6, EVENT_PULL_OUT, 1, 0, 0.0f },
      } },
    // Leaps up and flattens them.
    { 38.0f,
      {
          { { &gPlayerAnim_link_fighter_Lpower_jump_kiru, &gPlayerAnim_link_fighter_Lpower_jump_kiru }, 2.40f, 4,
            EVENT_NONE, 0, 0, 34.0f },
          { { &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit, &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit }, 1.60f, 3,
            EVENT_SMASH, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_Lpower_jump_kiru_end, &gPlayerAnim_link_fighter_Lpower_jump_kiru_end }, 2.30f, 5,
            EVENT_NONE, 0, 0, 0.0f },
      } },
    // Left, right, and out of the park.
    { 36.0f,
      {
          { { &gPlayerAnim_link_fighter_Lnormal_kiru, &gPlayerAnim_link_fighter_Lnormal_kiru }, 2.60f, 2, EVENT_BASH, 1, 0,
            0.0f },
          { { &gPlayerAnim_link_fighter_LRside_kiru, &gPlayerAnim_link_fighter_LRside_kiru }, 2.60f, 2, EVENT_BASH, 1, 0,
            0.0f },
          { { &gPlayerAnim_link_fighter_LLside_kiru_finsh, &gPlayerAnim_link_fighter_LLside_kiru_finsh }, 2.30f, 4,
            EVENT_HOME_RUN, 1, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_LLside_kiru_finsh_end, &gPlayerAnim_link_fighter_LLside_kiru_finsh_end }, 2.00f,
            6, EVENT_NONE, 0, 0, 0.0f },
      } },
    // One big swing.
    { 36.0f,
      {
          { { &gPlayerAnim_link_fighter_LLside_kiru_finsh, &gPlayerAnim_link_fighter_LLside_kiru_finsh }, 1.80f, 6,
            EVENT_HOME_RUN, 2, 1, 0.0f },
          { { &gPlayerAnim_link_fighter_LLside_kiru_finsh_end, &gPlayerAnim_link_fighter_LLside_kiru_finsh_end }, 2.00f,
            7, EVENT_NONE, 0, 0, 0.0f },
      } },
};

static struct {
    Actor* victim;
    ActorFunc playerUpdate;
    ExecutionMove* move;
    s32 moveId;
    s32 twoHanded;
    s32 step;
    s32 stepFrame;
    s32 hitStop;
    s32 totalFrames;
    s32 stabbed;
    s32 victimDead;
    s16 yaw;
    s16 cameraSide;
    Vec3f standPos;
    Vec3f startPos;
    f32 leapHeight;
    s32 isHolding; // The move is over, and he stays in its last pose.
    f32 strain;
    s32 kick; // Frame of it, or 0
    s32 blow; // DeathblowType of the one that is posed here instead of by the game
    f32 blowTime;
    f32 blowPitch;
    s32 blowBlocked; // Something is behind him, so he can't step back.
    f32 blowDist;
    Vec3f anchor; // Where the victim was
    Vec3f blade;
    s32 hasBlade;
    s32 stabFrame;
    f32 stuckFrame; // The animation goes no further while the blade is in there. 0 if it isn't.
    Vec3f at;
    Vec3f eye;
} sExec;

// What was seen last
static Variety sFrontMoves;
static s32 sWasBackstab; // The next one from behind is another one, for which they turn around.
static Variety sBatMoves;
static Variety sBlows; // The ways of MOVE_MOUTH

static Vec3s sSavedUpper;
static Vec3s sSavedLeg[3];
static s32 sIsPosed;
static Vec3s sSavedJoints[PLAYER_LIMB_MAX];
static s32 sIsBlow;

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

s32 Execution_IsEnabled(void) {
    return GET_SETTING(u32, "executions") == 0;
}

s32 Execution_IsActive(void) {
    return (sExec.victim != NULL) || Grab_IsActive() || Izuna_IsActive() || GunExec_IsActive() || Burrow_IsActive() ||
           Sprout_IsFeeding();
}

s32 Execution_IsPublic(void) {
    return (sExec.victim != NULL) || Izuna_IsActive() || GunExec_IsActive(); // The others do it themselves
}

void Execution_Reset(void) {
    sExec.victim = NULL;
}

static void PlayVoice(Player* player) {
    // Fierce Deity and human Link have their own voices.
    u16 sfxId = NA_SE_VO_LI_SWORD_L + ((player->transformation == PLAYER_FORM_HUMAN) ? SFX_VOICE_BANK_SIZE : 0);

    AudioSfx_PlaySfx(sfxId, &player->actor.projectedPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                     &gSfxDefaultReverb);
}

static void Finish(PlayState* play, Player* player) {
    Actor* victim = sExec.victim;
    s32 victimDead = sExec.victimDead;

    sExec.victim = NULL;
    if (!victimDead && (victim->update != NULL)) {
        Reactions_DieAs(play, player, victim, DEATH_FALL_BACK);
    }
    player->actor.update = sExec.playerUpdate;
    player->actor.world.pos.y = sExec.standPos.y;
    player->invincibilityTimer = -20;
    func_8085B384(player, play); // Stand idle
    ModCamera_End(play);
}

static void StartStep(PlayState* play, Player* player, s32 step) {
    ExecutionStep* info = &sExec.move->steps[step];
    PlayerAnimationHeader* anim = info->anims[sExec.twoHanded];
    // Flows out of the last move while the new one already goes on, but is done before the blade hits something.
    f32 blend = (info->event == EVENT_NONE) ? 5.0f : CLAMP(info->eventFrame * 1.5f, 1.0f, 5.0f);

    sExec.step = step;
    sExec.stepFrame = 0;
    sExec.stuckFrame = 0.0f;
    sExec.isHolding = false;
    PlayerAnimation_Change(play, &player->skelAnime, anim, info->speed, 0.0f, Animation_GetLastFrame(anim), ANIMMODE_ONCE,
                           -blend);
    if ((info->event != EVENT_NONE) && (info->event != EVENT_PULL_OUT) && (info->event != EVENT_FALL_FORWARD)) {
        Actor_PlaySfx(&player->actor,
                      (sExec.moveId >= MOVE_BAT_SMASH) ? NA_SE_IT_HAMMER_SWING : NA_SE_IT_SWORD_SWING_HARD);
        PlayVoice(player);
    } else if (info->leap > 0.0f) {
        PlayVoice(player);
    }
}

static void KillVictim(PlayState* play, Player* player, DeathType type) {
    sExec.victimDead = true;
    Reactions_DieAs(play, player, sExec.victim, type);
}

static void DoEvent(PlayState* play, Player* player, u8 event) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    s16 away = sExec.yaw;
    Vec3f chest;
    Vec3f neck;

    Reactions_GetChestPos(victim, &chest);
    neck = chest;
    neck.y += data->dimHeight * 0.2f;

    switch (event) {
        case EVENT_STAB:
            // Out of the other side
            sExec.stabbed = true;
            Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE);
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            if (data->canBleed) {
                Blood_SpawnHit(play, &chest);
                Splatter_Jet(&chest, away, 30, 16.0f, 6.0f, 8.0f);
            }
            break;
        case EVENT_MOUTH:
            sExec.stabbed = true;
            sExec.stabFrame = sExec.totalFrames;
            Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE_HARD);
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            if (data->headFrame != 0) {
                neck = data->headPos;
            }
            if (data->canBleed) {
                Blood_SpawnHit(play, &neck);
                Splatter_Jet(&neck, away, 34, 15.0f, 5.0f, 7.0f);
                Splatter_ChunksOf(victim, &neck, 3, 6.0f);
            }
            break;
        case EVENT_KICK_OFF:
            if (data->headFrame != 0) {
                neck = data->headPos;
            }
            Actor_PlaySfx(victim, NA_SE_PL_BODY_HIT);
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            if (data->canBleed) {
                Blood_SpawnHit(play, &neck);
                Splatter_Jet(&neck, away + 0x8000, 34, 11.0f, 10.0f, 9.0f);
                Splatter_Jet(&neck, away, 16, 8.0f, 9.0f, 9.0f);
            }
            KillVictim(play, player, DEATH_FALL_BACK);
            victim->speed = 10.0f;
            victim->velocity.y = 6.0f;
            break;
        case EVENT_PULL_OUT:
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            if (data->canBleed) {
                Blood_SpawnHit(play, &chest);
                Splatter_Jet(&chest, away + 0x8000, 35, 13.0f, 9.0f, 9.0f);
                Splatter_Jet(&chest, away, 20, 8.0f, 8.0f, 9.0f);
            }
            KillVictim(play, player, (sExec.moveId == MOVE_BACKSTAB) ? DEATH_FALL_FORWARD : DEATH_FALL_BACK);
            break;
        case EVENT_SLASH:
        case EVENT_SLASH_ARM:
        case EVENT_SLASH_HEAD:
            Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE);
            if (data->canBleed) {
                Blood_SpawnHit(play, &chest);
                Splatter_Jet(&chest, away + ((sExec.step & 1) ? 0x3000 : -0x3000), 24, 15.0f, 7.0f, 8.0f);
            }
            if (Dismember_IsEnabled() && (event != EVENT_SLASH)) {
                data->severRequest = (event == EVENT_SLASH_HEAD) ? SEVER_HEAD : SEVER_ARM;
                if ((event == EVENT_SLASH_HEAD) && data->canBleed) {
                    Splatter_Spray(&neck, 40, 5.0f, 18.0f, 9.0f);
                }
            }
            break;
        case EVENT_SPLIT:
            Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE_HARD);
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            if (data->canBleed) {
                Blood_SpawnHit(play, &chest);
                Splatter_Spray(&chest, 50, 14.0f, 13.0f, 10.0f);
                Splatter_ChunksOf(victim, &chest, 6, 7.0f);
            }
            if (Dismember_IsEnabled()) {
                data->severRequest = SEVER_CLEAVE;
                data->cutYaw = player->actor.shape.rot.y;
            }
            KillVictim(play, player, DEATH_FALL_BACK);
            break;
        case EVENT_FALL_FORWARD:
            KillVictim(play, player, DEATH_FALL_FORWARD);
            break;
        case EVENT_BASH:
        case EVENT_SMASH:
        case EVENT_HOME_RUN:
            Props_PlayThunk(&victim->projectedPos);
            if (data->canBleed) {
                Blood_SpawnHit(play, &neck);
                Splatter_Jet(&neck, away + ((sExec.step & 1) ? 0x3000 : -0x3000), (event == EVENT_BASH) ? 14 : 30, 13.0f,
                             8.0f, 8.0f);
            }
            if (event == EVENT_SMASH) {
                KillVictim(play, player, DEATH_FALL_BACK);
            } else if (event == EVENT_HOME_RUN) {
                KillVictim(play, player, DEATH_BLOWN_AWAY);
                victim->speed = 14.0f;
            }
            break;
        default:
            return;
    }

    if (event != EVENT_FALL_FORWARD) {
        if (data->canBleed) {
            Bloody_Splash(&chest, 3, 1.0f);
        }
        Actor_RequestQuakeAndRumble(&player->actor, play, 3, 5);
    }
}

// Where the blade is, about halfway to the tip. The game itself only keeps track of that during a swing.
void Execution_AfterHand(void) {
    static Vec3f sPart = { 1900.0f, 400.0f, 0.0f };

    if (sExec.victim != NULL) {
        Matrix_MultVec3f(&sPart, &sExec.blade);
        sExec.hasBlade = true;
    }
}

// The mouth isn't in the middle of the head for everyone.
static f32 GetMouthUp(Actor* victim) {
    switch (victim->id) {
        case ACTOR_EN_DAIKU:
        case ACTOR_EN_DAIKU2:
            return 6.5f; // A big head on a thick neck
        default:
            return (Flesh_GetType(victim) == FLESH_WOOD) ? -21.0f : -1.5f; // The highest part of a Deku is the leaves.
    }
}

// Keeps the mouth on the blade, however tall they are.
static void HoldOnBlade(PlayState* play, Player* player, NpcData* data) {
    Actor* victim = sExec.victim;
    f32 up;
    f32 dist;
    f32 ahead;

    if ((data->headFrame == 0) || ((play->gameplayFrames - data->headFrame) > 3) || !sExec.hasBlade ||
        ((sExec.totalFrames - sExec.stabFrame) < 3)) { // The arm is still on its way up.
        return;
    }
    // The lower part of the blade, so that the rest comes out behind
    up = sExec.blade.y - (data->headPos.y + GetMouthUp(victim));
    Math_StepToF(&data->lift, CLAMP(data->lift + up, -12.0f, 34.0f), 3.0f);
    dist = ((sExec.blade.x - data->headPos.x) * Math_SinS(sExec.yaw)) +
           ((sExec.blade.z - data->headPos.z) * Math_CosS(sExec.yaw));
    ahead = CLAMP(dist * 0.4f, -3.0f, 3.0f);
    victim->world.pos.x += Math_SinS(sExec.yaw) * ahead;
    victim->world.pos.z += Math_CosS(sExec.yaw) * ahead;
}

static void UpdateMouth(PlayState* play, Player* player, NpcData* data) {
    Vec3f mouth = data->headPos;
    s32 frame = sExec.totalFrames;

    HoldOnBlade(play, player, data);
    // Trembling, with the head pushed back
    data->tilt = -0x380 + (s16)(Math_SinS(frame * 0x4600) * 0x160);
    data->sway = (s16)(Math_SinS(frame * 0x3300) * 0x140);
    if (sExec.hitStop > 0) {
        return;
    }
    if (sExec.stepFrame == TWIST_FRAME) {
        Actor_PlaySfx(sExec.victim, NA_SE_EN_CUTBODY);
        Actor_RequestQuakeAndRumble(&player->actor, play, 2, 4);
        if (data->canBleed) {
            Splatter_Jet(&mouth, sExec.yaw, 18, 9.0f, 7.0f, 8.0f);
            Splatter_Jet(&mouth, sExec.yaw + 0x8000, 10, 5.0f, 6.0f, 7.0f);
        }
    }
    if (data->canBleed && ((frame % 2) == 0)) {
        mouth.x -= Math_SinS(sExec.yaw) * 5.0f;
        mouth.z -= Math_CosS(sExec.yaw) * 5.0f;
        Blood_SpawnDroplets(play, &mouth, 3, 1.0f, 1.0f);
    }
}

static void UpdateVictim(PlayState* play, NpcData* data) {
    if (sExec.victimDead) {
        return;
    }
    data->sway = 0;
    if (sExec.stabbed && (sExec.moveId == MOVE_MOUTH)) {
        UpdateMouth(play, GET_PLAYER(play), data);
    } else if (sExec.stabbed) {
        // Hanging on the blade
        data->tilt = (s16)(Math_SinS(sExec.totalFrames * 0x2800) * 0x120) +
                     ((sExec.moveId == MOVE_BACKSTAB) ? -0x500 : 0x500);
        Math_StepToF(&data->lift, (sExec.moveId == MOVE_BACKSTAB) ? 9.0f : 3.0f, 1.2f);
        if (data->canBleed && ((sExec.totalFrames % 4) == 0)) {
            Vec3f chest;

            Reactions_GetChestPos(sExec.victim, &chest);
            Blood_SpawnDroplets(play, &chest, 3, 1.5f, 2.0f);
        }
    } else {
        Math_ScaledStepToS(&data->tilt, 0x500, 0x100);
    }
}

static void MoveTo(Vec3f* pos, const Vec3f* to, f32 k) {
    pos->x += (to->x - pos->x) * k;
    pos->y += (to->y - pos->y) * k;
    pos->z += (to->z - pos->z) * k;
}

static void UpdateCamera(PlayState* play, Player* player) {
    Actor* victim = sExec.victim;
    f32 rest;
    f32 height = GetNpcData(victim)->dimHeight;
    s16 yaw;
    f32 dist;
    Vec3f at;
    Vec3f eye;

    // Circles slowly from the side to behind the victim, moving in all the time.
    yaw = sExec.yaw + (sExec.cameraSide * (0x4400 - (sExec.totalFrames * 0xA0)));
    dist = MAX(125.0f - (sExec.totalFrames * 0.7f), 85.0f);
    at.x = (player->actor.world.pos.x + victim->world.pos.x) * 0.5f;
    at.y = sExec.standPos.y + CLAMP(height * 0.5f, 22.0f, 45.0f) + (sExec.leapHeight * 0.4f);
    at.z = (player->actor.world.pos.z + victim->world.pos.z) * 0.5f;
    eye.x = at.x + (Math_SinS(yaw) * dist);
    eye.y = at.y + 14.0f;
    eye.z = at.z + (Math_CosS(yaw) * dist);
    // Follows all of that softly, starting from wherever the camera was.
    if (sExec.totalFrames <= 1) {
        Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

        sExec.at = camera->at;
        sExec.eye = camera->eye;
    }
    rest = 0.35f + (0.2f * Ease(sExec.totalFrames / 8.0f));
    MoveTo(&sExec.at, &at, rest);
    MoveTo(&sExec.eye, &eye, rest);
    ModCamera_Set(play, &sExec.at, &sExec.eye, 50.0f);
}

// Where the blade goes in
static void GetWound(Vec3f* pos) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);

    Reactions_GetChestPos(victim, pos);
    if (sExec.blow == DEATHBLOW_RISING) {
        pos->y -= data->dimHeight * 0.06f;
    } else if (data->headFrame != 0) {
        pos->y = data->headPos.y + ((sExec.blow == DEATHBLOW_LUNGE) ? GetMouthUp(victim) : -4.0f);
    } else {
        pos->y += data->dimHeight * 0.2f;
    }
}

static void UpdateBlow(PlayState* play, Player* player) {
    const DeathblowTimes* times = &gDeathblowTimes[sExec.blow];
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    f32 previous = sExec.blowTime;
    f32 dist;
    Vec3f hand;
    Vec3f wound;

    if (sExec.hitStop > 0) {
        sExec.hitStop--;
        sExec.blowTime += 0.3f;
    } else {
        sExec.blowTime += sExec.victimDead ? (BLOW_SPEED * 1.25f) : BLOW_SPEED;
    }
    dist = Deathblow_GetDistance(sExec.blow, player->transformation, sExec.blowTime);
    if (sExec.blowBlocked) {
        dist = MIN(dist, sExec.blowDist);
    }
    // He never jumps to where he has to be.
    sExec.blowDist += (dist - sExec.blowDist) * MIN(sExec.blowTime * 0.3f, 1.0f);
    player->actor.world.pos.x = sExec.anchor.x - (Math_SinS(sExec.yaw) * sExec.blowDist);
    player->actor.world.pos.y = sExec.standPos.y;
    player->actor.world.pos.z = sExec.anchor.z - (Math_CosS(sExec.yaw) * sExec.blowDist);

    if (!sExec.victimDead) {
        f32 pitch;

        victim->world.pos.x = sExec.anchor.x;
        victim->world.pos.z = sExec.anchor.z;
        GetWound(&wound);
        Deathblow_GetHand(sExec.blow, player->transformation, sExec.blowTime, &hand);
        if (!sExec.stabbed) {
            // From where he'll be when it goes in
            Vec3f there;

            Deathblow_GetHand(sExec.blow, player->transformation, times->stab, &there);
            pitch = Math_Atan2F_XY(Deathblow_GetDistance(sExec.blow, player->transformation, times->stab) - there.z,
                                   wound.y - (sExec.standPos.y + there.y));
            sExec.blowPitch = (sExec.blow == DEATHBLOW_RISING) ? CLAMP(pitch, 0.1f, 0.75f) : CLAMP(pitch, -0.3f, 0.3f);
        } else if (sExec.blow != DEATHBLOW_POUNCE) {
            // Held where the blade is
            f32 up = sExec.standPos.y + hand.y + (Math_SinF(sExec.blowPitch) * (sExec.blowDist - hand.z)) - wound.y;

            Math_StepToF(&data->lift, CLAMP(data->lift + up, -9.0f, 26.0f), 3.0f);
        } else {
            Math_StepToF(&data->lift, -3.0f, 1.5f); // Under his weight
        }
        data->tilt = (sExec.stabbed ? ((sExec.blow == DEATHBLOW_RISING) ? 0x700 : -0x280) : 0x500) +
                     (s16)(Math_SinS(sExec.totalFrames * 0x4600) * 0x120);
        data->sway = (s16)(Math_SinS(sExec.totalFrames * 0x3300) * 0x100);
        if (sExec.stabbed && data->canBleed && ((sExec.totalFrames & 1) == 0)) {
            wound.x -= Math_SinS(sExec.yaw) * 5.0f;
            wound.z -= Math_CosS(sExec.yaw) * 5.0f;
            Blood_SpawnDroplets(play, &wound, 3, 1.0f, 1.0f);
        }
        if ((previous < times->stab) && (sExec.blowTime >= times->stab)) {
            DoEvent(play, player, (sExec.blow == DEATHBLOW_LUNGE) ? EVENT_MOUTH : EVENT_STAB);
            sExec.hitStop = 1;
        } else if ((previous < (times->stab + 4.5f)) && (sExec.blowTime >= (times->stab + 4.5f))) {
            // Up to the hilt
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
            Actor_RequestQuakeAndRumble(&player->actor, play, 2, 4);
            if (data->canBleed) {
                Splatter_Jet(&wound, sExec.yaw, 20, 10.0f, 7.0f, 8.0f);
            }
        } else if ((previous < (times->kick - 2.0f)) && (sExec.blowTime >= (times->kick - 2.0f))) {
            PlayVoice(player);
        } else if ((previous < times->kick) && (sExec.blowTime >= times->kick)) {
            DoEvent(play, player, (sExec.blow == DEATHBLOW_LUNGE) ? EVENT_KICK_OFF : EVENT_PULL_OUT);
            victim->speed = 10.0f;
            victim->velocity.y = (sExec.blow == DEATHBLOW_POUNCE) ? 3.0f : 6.0f;
            sExec.hitStop = 1;
        }
    }
    if (sExec.blowTime >= times->end) {
        Finish(play, player);
    }
}

static s32 WantsToLeave(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);

    return (ABS(input->rel.stick_x) > 30) || (ABS(input->rel.stick_y) > 30) ||
           CHECK_BTN_ANY(input->press.button, BTN_A | BTN_B | BTN_R | BTN_Z);
}

static void Execution_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    ExecutionStep* step;

    if ((sExec.victim == NULL) || (sExec.victim->update == NULL) || (play->csCtx.state != CS_STATE_IDLE) ||
        (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        if (sExec.victim != NULL) {
            Finish(play, player);
        } else {
            thisx->update = sExec.playerUpdate;
        }
        return;
    }

    sExec.totalFrames++;
    if (sExec.victimDead) {
        sExec.victimDead++;
        // Whoever wants to go on doesn't have to watch the end of it.
        if ((sExec.victimDead > CAN_LEAVE) && (sExec.leapHeight <= 0.0f) && WantsToLeave(play)) {
            Finish(play, player);
            return;
        }
    }
    if (sExec.moveId == MOVE_MOUTH) {
        Math_ScaledStepToS(&thisx->shape.rot.y, sExec.yaw, 0x2800);
        thisx->world.rot.y = player->yaw = thisx->shape.rot.y;
        PlayerAnimation_Update(play, &player->skelAnime);
        Actor_SetFocus(thisx, 40.0f);
        UpdateBlow(play, player);
        if (sExec.victim != NULL) {
            UpdateCamera(play, player);
        }
        return;
    }
    step = &sExec.move->steps[sExec.step];

    if (sExec.totalFrames <= APPROACH_FRAMES) {
        // Slide into position
        f32 k = Ease((f32)sExec.totalFrames / APPROACH_FRAMES);

        thisx->world.pos.x = sExec.startPos.x + ((sExec.standPos.x - sExec.startPos.x) * k);
        thisx->world.pos.z = sExec.startPos.z + ((sExec.standPos.z - sExec.startPos.z) * k);
        sExec.startPos.y += (sExec.standPos.y - sExec.startPos.y) * 0.5f;
        if (sExec.totalFrames == APPROACH_FRAMES) {
            sExec.startPos.y = sExec.standPos.y;
        }
    }
    Math_ScaledStepToS(&thisx->shape.rot.y, sExec.yaw, 0x2800);
    thisx->world.rot.y = thisx->shape.rot.y;
    player->yaw = thisx->shape.rot.y;

    if (sExec.hitStop > 0) {
        // Not a complete stop, but as slow as if the blade got stuck for a moment
        f32 speed = player->skelAnime.playSpeed;

        sExec.hitStop--;
        player->skelAnime.playSpeed = speed * 0.12f;
        PlayerAnimation_Update(play, &player->skelAnime);
        player->skelAnime.playSpeed = speed;
    } else {
        if ((sExec.stuckFrame > 0.0f) && (player->skelAnime.curFrame >= sExec.stuckFrame)) {
            f32 speed = player->skelAnime.playSpeed;

            player->skelAnime.playSpeed = 0.0f;
            PlayerAnimation_Update(play, &player->skelAnime);
            player->skelAnime.playSpeed = speed;
            sExec.isHolding = true;
        } else if (PlayerAnimation_Update(play, &player->skelAnime)) {
            sExec.isHolding = true;
        }
        sExec.stepFrame++;
        if (step->leap > 0.0f) {
            sExec.leapHeight = Math_SinS((sExec.stepFrame * 0x8000) / step->frames) * step->leap;
        } else {
            sExec.leapHeight = 0.0f;
        }
        if ((step->event != EVENT_NONE) && (sExec.stepFrame == step->eventFrame)) {
            DoEvent(play, player, step->event);
            if (step->event == EVENT_MOUTH) {
                sExec.stuckFrame = 3.5f; // Pointing up at a face
            } else if (step->event == EVENT_STAB) {
                sExec.stuckFrame = step->eventFrame + 0.6f; // Straight ahead
            }
            sExec.hitStop = step->hitStop;
        } else if ((sExec.moveId == MOVE_MOUTH) && (sExec.step == 0) && (sExec.stepFrame >= KICK_START) &&
                   (sExec.stepFrame < (KICK_START + KICK_END))) {
            sExec.kick++;
            if (sExec.kick == 2) {
                PlayVoice(player);
            } else if (sExec.kick == KICK_HIT) {
                DoEvent(play, player, EVENT_KICK_OFF);
                sExec.hitStop = 4;
            }
        } else if (sExec.stepFrame >= step->frames) {
            if (((sExec.step + 1) >= MAX_STEPS) || (sExec.move->steps[sExec.step + 1].frames == 0)) {
                Finish(play, player);
                return;
            }
            StartStep(play, player, sExec.step + 1);
        }
    }
    if (sExec.stepFrame >= (KICK_START + KICK_END)) {
        sExec.kick = 0;
    }
    // Puts his weight behind it for as long as he holds the pose
    if (sExec.isHolding && ((step->frames - sExec.stepFrame) > 4)) {
        sExec.strain += (1.0f - sExec.strain) * 0.2f;
    } else {
        sExec.strain *= 0.6f; // Gone before the next move
    }
    thisx->world.pos.y = ((sExec.totalFrames <= APPROACH_FRAMES) ? sExec.startPos.y : sExec.standPos.y) + sExec.leapHeight;
    Actor_SetFocus(thisx, 40.0f);

    UpdateVictim(play, GetNpcData(sExec.victim));
    UpdateCamera(play, player);
}

void Execution_BeforePlayerDraw(Player* player) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Vec3s* joints = player->skelAnime.jointTable;
    Frame root;
    Frame upper;
    f32 lean;
    f32 sin;
    f32 cos;
    s32 i;

    sIsPosed = sIsBlow = false;
    if ((sExec.victim != NULL) && (joints != NULL) && (sExec.moveId == MOVE_MOUTH)) {
        static DeathblowPose sPose;

        sPose.type = sExec.blow;
        sPose.form = player->transformation;
        sPose.time = sExec.blowTime;
        sPose.pitch = sExec.blowPitch;
        sPose.strain = sExec.stabbed && !sExec.victimDead;
        sPose.mix = Ease(MIN(sExec.blowTime / 2.5f, (gDeathblowTimes[sExec.blow].end - sExec.blowTime) / 5.0f));
        for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
            sSavedJoints[i] = joints[i];
        }
        sIsBlow = true;
        Deathblow_Apply(&sPose, joints);
        return;
    }
    if ((sExec.victim == NULL) || (joints == NULL) || ((sExec.strain < 0.01f) && (sExec.kick == 0))) {
        return;
    }
    sIsPosed = true;
    sSavedUpper = joints[JOINT_UPPER];
    for (i = 0; i < 3; i++) {
        sSavedLeg[i] = joints[PLAYER_LIMB_LEFT_THIGH + i];
    }
    if (sExec.kick > 0) {
        Feral_PoseKick(joints, sExec.kick);
    }
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &root);
    GetJointFrame(&root, &joints[JOINT_UPPER], &upper);
    // Forwards, breathing heavily
    lean = sExec.strain * (0.08f + (Math_SinF(sExec.totalFrames * 0.4f) * 0.03f));
    sin = Math_SinF(lean);
    cos = Math_CosF(lean);
    for (i = 0; i < 3; i++) {
        Vec3f* axis = (i == 0) ? &upper.x : (i == 1) ? &upper.y : &upper.z;
        f32 y = axis->y;

        axis->y = (y * cos) - (axis->z * sin);
        axis->z = (axis->z * cos) + (y * sin);
    }
    SetJoint(&joints[JOINT_UPPER], &root, &upper);
}

void Execution_AfterPlayerDraw(Player* player) {
    s32 i;

    if (sIsBlow) {
        sIsBlow = false;
        for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
            player->skelAnime.jointTable[i] = sSavedJoints[i];
        }
    }

    if (sIsPosed) {
        sIsPosed = false;
        player->skelAnime.jointTable[JOINT_UPPER] = sSavedUpper;
        for (i = 0; i < 3; i++) {
            player->skelAnime.jointTable[PLAYER_LIMB_LEFT_THIGH + i] = sSavedLeg[i];
        }
    }
}

static s32 IsSword(Player* player) {
    PlayerMeleeWeapon weapon = Player_GetMeleeWeaponHeld(player);

    return (weapon >= PLAYER_MELEEWEAPON_SWORD_KOKIRI) && (weapon <= PLAYER_MELEEWEAPON_SWORD_TWO_HANDED);
}

s32 Execution_TryStart(PlayState* play, Player* player, Actor* actor, Collider* attack) {
    NpcData* data = GetNpcData(actor);
    CollisionPoly* poly;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    s32 bgId;
    s32 fromBehind;

    if (!Execution_IsEnabled() || Execution_IsActive() || Vehicle_IsDriving() || !IsSword(player) ||
        ((attack != &player->meleeWeaponQuads[0].base) && (attack != &player->meleeWeaponQuads[1].base)) ||
        ((player->transformation != PLAYER_FORM_HUMAN) && (player->transformation != PLAYER_FORM_FIERCE_DEITY)) ||
        !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || (player->rideActor != NULL) ||
        (actor->xzDistToPlayer > STRIKE_DISTANCE) || (fabsf(actor->playerHeightRel) > 30.0f)) {
        return false;
    }

    sExec.victim = actor;
    sExec.playerUpdate = player->actor.update;
    sExec.twoHanded = Player_GetMeleeWeaponHeld(player) == PLAYER_MELEEWEAPON_SWORD_TWO_HANDED;
    sExec.yaw = actor->yawTowardsPlayer + 0x8000;
    sExec.hitStop = 0;
    sExec.totalFrames = 0;
    sExec.stabbed = false;
    sExec.victimDead = false;
    sExec.leapHeight = 0.0f;
    sExec.strain = 0.0f;
    sExec.kick = 0;
    sExec.hasBlade = false;
    sExec.startPos = player->actor.world.pos;

    fromBehind = ABS_ALT((s16)(actor->yawTowardsPlayer - data->baseRot.y)) > 0x5000;
    if (Props_HasBat(player)) {
        s32 swing = Variety_Pick(&sBatMoves, 7);

        Variety_Use(&sBatMoves, swing);
        sExec.moveId = MOVE_BAT_SMASH + swing;
    } else if (fromBehind && !sWasBackstab) {
        sExec.moveId = MOVE_BACKSTAB;
    } else {
        s32 count = Dismember_IsEnabled() ? MOVE_BACKSTAB : MOVE_DECAPITATE;
        u32 possible = (1 << count) - 1;

        if (data->dimHeight < 38) {
            possible &= ~(1 << MOVE_MOUTH); // Far above their heads
        }
        sExec.moveId = Variety_Pick(&sFrontMoves, possible);
        Variety_Use(&sFrontMoves, sExec.moveId);
        data->baseRot.y = actor->yawTowardsPlayer;
    }
    sWasBackstab = sExec.moveId == MOVE_BACKSTAB;
    sExec.move = &sMoves[sExec.moveId];

    // Stand at the right distance, unless there's a wall or a ledge there.
    sExec.standPos = player->actor.world.pos;
    from = actor->world.pos;
    from.y += 20.0f;
    to = from;
    to.x -= Math_SinS(sExec.yaw) * (sExec.move->distance + 15.0f);
    to.z -= Math_CosS(sExec.yaw) * (sExec.move->distance + 15.0f);
    if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        f32 floorY;

        to.x = actor->world.pos.x - (Math_SinS(sExec.yaw) * sExec.move->distance);
        to.z = actor->world.pos.z - (Math_CosS(sExec.yaw) * sExec.move->distance);
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to);
        if (fabsf(floorY - player->actor.world.pos.y) < 15.0f) {
            sExec.standPos.x = to.x;
            sExec.standPos.y = floorY;
            sExec.standPos.z = to.z;
        }
    }

    sExec.blow = Variety_Pick(&sBlows, (1 << DEATHBLOW_MAX) - 1);
    if (sExec.moveId == MOVE_MOUTH) {
        Variety_Use(&sBlows, sExec.blow);
    }
    sExec.blowTime = 0.0f;
    sExec.blowPitch = 0.0f;
    sExec.anchor = actor->world.pos;
    sExec.blowDist = Math_Vec3f_DistXZ(&player->actor.world.pos, &actor->world.pos);
    sExec.blowBlocked = (sExec.standPos.x != to.x) || (sExec.standPos.z != to.z);
    if (sExec.blowBlocked) {
        sExec.standPos.y = player->actor.world.pos.y;
    }

    // Film from the side with the most room.
    from.y += 15.0f;
    sExec.cameraSide = 1;
    to.x = from.x + (Math_SinS(sExec.yaw + 0x4000) * 120.0f);
    to.y = from.y;
    to.z = from.z + (Math_CosS(sExec.yaw + 0x4000) * 120.0f);
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId) ||
        (Rand_ZeroOne() < 0.5f)) {
        to.x = from.x + (Math_SinS(sExec.yaw - 0x4000) * 120.0f);
        to.z = from.z + (Math_CosS(sExec.yaw - 0x4000) * 120.0f);
        if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
            sExec.cameraSide = -1;
        }
    }

    data->state = NPC_STATE_EXECUTED;
    data->kneel = 1.0f;
    func_8082DC38(player); // Ends the sword swing, so it can't hit anyone else
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.update = Execution_PlayerUpdate;
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }

    ModCamera_Start(play);
    if (sExec.moveId == MOVE_MOUTH) {
        // Under it all he just stands there.
        PlayerAnimation_Change(play, &player->skelAnime, Player_GetIdleAnim(player), 1.0f, 0.0f,
                               Animation_GetLastFrame(Player_GetIdleAnim(player)), ANIMMODE_LOOP, -4.0f);
        Actor_PlaySfx(&player->actor, NA_SE_IT_SWORD_SWING_HARD);
        PlayVoice(player);
        return true;
    }
    StartStep(play, player, 0);
    return true;
}
