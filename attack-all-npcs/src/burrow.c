#include "attack_all_npcs.h"
#include "vehicle_body.h"

// What a Deku does to someone's back: the same as with a flower. Hold the attack button behind them to spin and dive in.
// They swell up for as long as the button is held, and burst when it's released. The longer that takes, the higher and
// further he flies out.
//
// Like during an execution, the player's own update function is paused, and so is the victim's.

extern PlayerAnimationHeader gPlayerAnim_pn_attack;
extern PlayerAnimationHeader gPlayerAnim_pn_kakku;

// These belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);
void func_80834DB8(Player* player, PlayerAnimationHeader* anim, f32 speed, PlayState* play);
s32 Player_SetAction(PlayState* play, Player* player, PlayerActionFunc actionFunc, s32 arg3);
void Player_Action_94(Player* player, PlayState* play); // Flying with a flower in each hand

#define REACH 62.0f
#define HOLD_FRAMES 6
#define STAND_DISTANCE 38.0f
#define DEKU_LENGTH 34.0f
#define HIDDEN -3900.0f // Like in a flower: the player isn't drawn from this depth on

// Frames, at 20 a second
enum {
    WIND_UP = 8,
    LEAP_END = 15,
    IN_END = 22,
    BURST_MIN = 34,
    CHARGED = 50,
    BURST_MAX = 72,
};

static struct {
    Actor* victim; // NULL if nothing is going on
    ActorFunc playerUpdate;
    s32 frame;
    s16 yaw;
    s16 spin;
    s16 cameraSide;
    s16 victimYaw;
    f32 height; // Where he goes in
    Vec3f standPos;
    Vec3f victimPos;
    Vec3f victimScale;
    Vec3f at;
    Vec3f eye;
} sBurrow;

static s32 sHoldTimer;

s32 Burrow_IsActive(void) {
    return sBurrow.victim != NULL;
}

s32 Burrow_IsVictim(Actor* actor) {
    return (actor != NULL) && (sBurrow.victim == actor);
}

void Burrow_Reset(void) {
    sBurrow.victim = NULL;
    sHoldTimer = 0;
}

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

static f32 Part(s32 from, s32 to) {
    return Ease((f32)(sBurrow.frame - from) / (to - from));
}

static Vec3f Between(const Vec3f* a, const Vec3f* b, f32 k) {
    Vec3f pos;

    pos.x = a->x + ((b->x - a->x) * k);
    pos.y = a->y + ((b->y - a->y) * k);
    pos.z = a->z + ((b->z - a->z) * k);
    return pos;
}

static void RestoreVictim(void) {
    sBurrow.victim->scale = sBurrow.victimScale;
    sBurrow.victim->world.pos = sBurrow.victimPos;
    sBurrow.victim->shape.rot.y = sBurrow.victimYaw;
}

static void RestorePlayer(PlayState* play, Player* player) {
    player->actor.update = sBurrow.playerUpdate;
    player->actor.shape.rot.x = player->actor.shape.rot.z = 0;
    player->unk_ABC = 0.0f;
    player->invincibilityTimer = -20;
    sBurrow.victim = NULL;
    ModCamera_End(play);
}

// Something came in between.
static void Stop(PlayState* play, Player* player) {
    Actor* victim = sBurrow.victim;

    if (victim->update != NULL) {
        RestoreVictim();
        if (GetNpcData(victim)->state == NPC_STATE_EXECUTED) { // Not if somebody else has killed them
            GetNpcData(victim)->state = NPC_STATE_PANIC;
            GetNpcData(victim)->timer = 60;
        }
    }
    player->actor.world.pos = sBurrow.standPos;
    player->actor.shape.rot.y = sBurrow.yaw;
    RestorePlayer(play, player);
    func_8085B384(player, play); // Stand idle
}

static void Burst(PlayState* play, Player* player) {
    Actor* victim = sBurrow.victim;
    s32 isCharged = sBurrow.frame >= CHARGED;
    Vec3f pos = sBurrow.victimPos;

    RestoreVictim();
    pos.y += sBurrow.height;
    player->actor.world.pos = pos;
    Wanted_AddCrime(victim, true);
    Reactions_AlarmLater(victim);
    Reactions_Gib(play, player, victim);
    if (GetNpcData(victim)->canBleed) {
        Splatter_Spray(&pos, 40, 9.0f, 26.0f, 10.0f);
    }
    Splatter_ChunksOf(victim, &pos, 12, 9.0f);
    Actor_PlaySfx(&player->actor, NA_SE_PL_DEKUNUTS_OUT_GRD);
    Actor_RequestQuakeAndRumble(&player->actor, play, 6, 10);
    RestorePlayer(play, player);

    // From here on it's a normal flight out of one of the flowers up high.
    player->actor.shape.rot.y = player->actor.world.rot.y = player->yaw = Camera_GetInputDirYaw(GET_ACTIVE_CAM(play));
    Math_Vec3f_Copy(player->unk_AF0, &pos);
    func_80834DB8(player, &gPlayerAnim_pn_kakku, isCharged ? 27.0f : 21.0f, play);
    Player_SetAction(play, player, Player_Action_94, 1);
    player->zoraBoomerangActor = NULL;
    player->stateFlags3 |= PLAYER_STATE3_200 | PLAYER_STATE3_2000;
    player->av1.actionVar1 = isCharged ? 1 : 0; // How far he can fly
    player->av2.actionVar2 = 9999;
    player->speedXZ = 0.0f;
}

static void UpdateCamera(PlayState* play) {
    s16 yaw = sBurrow.yaw + (sBurrow.cameraSide * (0x2C00 + (sBurrow.frame * 0x50)));
    f32 swell = Part(IN_END, BURST_MAX);
    f32 dist = 135.0f - (swell * 30.0f);
    Vec3f at = sBurrow.victimPos;
    Vec3f eye;
    f32 k = 0.2f + (0.2f * Ease(sBurrow.frame / 14.0f));

    at.x -= Math_SinS(sBurrow.yaw) * 14.0f * (1.0f - swell);
    at.y += sBurrow.height + 4.0f;
    at.z -= Math_CosS(sBurrow.yaw) * 14.0f * (1.0f - swell);
    eye = at;
    eye.x += Math_SinS(yaw) * dist;
    eye.y += 14.0f;
    eye.z += Math_CosS(yaw) * dist;
    if (sBurrow.frame <= 1) {
        Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

        sBurrow.at = camera->at;
        sBurrow.eye = camera->eye;
    }
    sBurrow.at = Between(&sBurrow.at, &at, k);
    sBurrow.eye = Between(&sBurrow.eye, &eye, k);
    ModCamera_Set(play, &sBurrow.at, &sBurrow.eye, 52.0f);
}

// Spins around his own axis, which goes from standing up to pointing at the victim.
static void MovePlayer(Player* player) {
    f32 leap = Part(WIND_UP, LEAP_END);
    f32 in = (f32)(sBurrow.frame - LEAP_END) / (IN_END - LEAP_END);
    s16 tilt = (s16)(0x4000 * leap);
    f32 sin = Math_SinS(sBurrow.yaw);
    f32 cos = Math_CosS(sBurrow.yaw);
    Vec3f head = sBurrow.standPos;
    Vec3f back = sBurrow.victimPos;
    f32 forward;
    MtxF mtx;

    in = CLAMP(in, 0.0f, 1.0f);
    head.y += DEKU_LENGTH;
    back.x -= sin * 9.0f;
    back.y += sBurrow.height;
    back.z -= cos * 9.0f;
    head = Between(&head, &back, leap);
    head.y += Math_SinS((s16)(0x7FFF * leap)) * 16.0f;
    // And then all the way in
    forward = (in * (DEKU_LENGTH + 4.0f)) - (Math_SinS(tilt) * DEKU_LENGTH);
    player->actor.world.pos.x = head.x + (sin * forward);
    player->actor.world.pos.y = head.y - (Math_CosS(tilt) * DEKU_LENGTH);
    player->actor.world.pos.z = head.z + (cos * forward);

    sBurrow.spin += (s16)(0x600 + (0x2A00 * Part(0, LEAP_END)));
    Matrix_Push();
    Matrix_RotateYS(sBurrow.yaw, MTXMODE_NEW);
    Matrix_RotateXS(tilt, MTXMODE_APPLY);
    Matrix_RotateYS(sBurrow.spin, MTXMODE_APPLY);
    Matrix_Get(&mtx);
    Matrix_Pop();
    Matrix_MtxFToYXZRot(&mtx, &player->actor.shape.rot, false);
}

static void MoveVictim(PlayState* play) {
    Actor* victim = sBurrow.victim;
    NpcData* data = GetNpcData(victim);
    f32 swell = Part(IN_END - 4, BURST_MAX - 14);
    f32 strength = Part(LEAP_END, IN_END);
    s32 frame = sBurrow.frame;
    f32 wobble = Math_SinS(frame * 0x3400) * strength;
    Vec3f hole = sBurrow.victimPos;

    victim->speed = 0.0f;
    victim->velocity.x = victim->velocity.y = victim->velocity.z = 0.0f;
    victim->world.pos = sBurrow.victimPos;
    if (frame < LEAP_END) {
        return;
    }
    Reactions_Animate(play, victim, 3.6f);
    // Something is moving around in there.
    victim->scale.x = sBurrow.victimScale.x * (1.0f + (0.62f * swell) + (0.10f * wobble));
    victim->scale.z = sBurrow.victimScale.z * (1.0f + (0.62f * swell) - (0.10f * wobble));
    victim->scale.y = sBurrow.victimScale.y * (1.0f - (0.08f * swell) + (0.07f * Math_SinS(frame * 0x4B00) * strength));
    victim->world.pos.y += fabsf(Math_SinS(frame * 0x2800)) * 5.0f * strength;
    victim->shape.rot.y = sBurrow.victimYaw + (s16)(Math_SinS(frame * 0x5200) * 0x900 * strength);

    hole.x -= Math_SinS(sBurrow.yaw) * 11.0f;
    hole.y += sBurrow.height;
    hole.z -= Math_CosS(sBurrow.yaw) * 11.0f;
    if (data->canBleed && ((frame < IN_END) || ((frame % 4) == 0))) {
        Splatter_Jet(&hole, sBurrow.yaw + 0x8000, (frame < IN_END) ? 6 : 3, 8.0f, 6.0f, 8.0f);
        Blood_SpawnDroplets(play, &hole, 3, 2.0f, 4.0f);
    }
    if (frame == LEAP_END) {
        Actor_PlaySfx(victim, NA_SE_PL_DEKUNUTS_IN_GRD);
        Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
        Splatter_ChunksOf(victim, &hole, 4, 5.0f);
        Reactions_Shout(victim);
    } else if ((frame % 18) == 0) {
        Reactions_Shout(victim);
    }
    if ((frame > IN_END) && ((frame % 9) == 0)) {
        Actor_PlaySfx(victim, NA_SE_PL_DEKUNUTS_STRUGGLE);
    }
}

static void Burrow_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;

    if (!Burrow_IsActive()) {
        thisx->update = sBurrow.playerUpdate;
        return;
    }
    if ((sBurrow.victim->update == NULL) || (GetNpcData(sBurrow.victim)->state != NPC_STATE_EXECUTED) ||
        (play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
        (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        Stop(play, player);
        return;
    }

    sBurrow.frame++;
    PlayerAnimation_Update(play, &player->skelAnime);
    if (sBurrow.frame <= IN_END) {
        MovePlayer(player);
    }
    if (sBurrow.frame == IN_END) {
        player->actor.world.pos = sBurrow.victimPos;
        player->unk_ABC = HIDDEN;
    }
    MoveVictim(play);
    Actor_SetFocus(thisx, 20.0f);
    UpdateCamera(play);
    if ((sBurrow.frame >= BURST_MAX) ||
        ((sBurrow.frame >= BURST_MIN) && !CHECK_BTN_ALL(CONTROLLER1(&play->state)->cur.button, BTN_B))) {
        Burst(play, player);
    }
}

static f32 GetHeight(Actor* actor) {
    return CLAMP(actor->focus.pos.y - actor->world.pos.y, 26.0f, 80.0f) * 0.52f;
}

// Only from behind
static Actor* FindVictim(PlayState* play, Player* player) {
    Actor* nearest = NULL;
    f32 nearestDist = REACH;
    s32 category;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            CollisionPoly* poly;
            Vec3f from;
            Vec3f to;
            Vec3f hit;
            s16 yaw;
            s32 bgId;

            if ((actor->draw == NULL) || !(actor->flags & ACTOR_FLAG_INSIDE_CULLING_VOLUME) || !IsAttackable(actor, player) ||
                !Reactions_IsLiving(actor) || (actor->xzDistToPlayer >= nearestDist) ||
                (fabsf(actor->playerHeightRel) > 20.0f)) {
                continue;
            }
            yaw = actor->yawTowardsPlayer + 0x8000;
            if ((ABS_ALT((s16)(yaw - player->actor.shape.rot.y)) > 0x2800) || (ABS_ALT((s16)(yaw - actor->shape.rot.y)) > 0x3000)) {
                continue;
            }
            from = player->actor.world.pos;
            to = actor->world.pos;
            from.y += 20.0f;
            to.y += 20.0f;
            if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
                continue;
            }
            nearest = actor;
            nearestDist = actor->xzDistToPlayer;
        }
    }
    return nearest;
}

static void Start(PlayState* play, Player* player, Actor* victim) {
    NpcData* data = GetNpcData(victim);
    CollisionPoly* poly;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    s32 bgId;

    bzero(&sBurrow, sizeof(sBurrow));
    sBurrow.victim = victim;
    sBurrow.playerUpdate = player->actor.update;
    sBurrow.yaw = victim->yawTowardsPlayer + 0x8000;
    sBurrow.standPos = player->actor.world.pos;
    sBurrow.victimPos = victim->world.pos;
    sBurrow.victimScale = victim->scale;
    sBurrow.victimYaw = victim->shape.rot.y;
    sBurrow.height = GetHeight(victim);

    // Film from the side with the most room.
    from = sBurrow.victimPos;
    from.y += sBurrow.height;
    sBurrow.cameraSide = (Rand_ZeroOne() < 0.5f) ? 1 : -1;
    to.x = from.x + (Math_SinS(sBurrow.yaw + (sBurrow.cameraSide * 0x3400)) * 150.0f);
    to.y = from.y;
    to.z = from.z + (Math_CosS(sBurrow.yaw + (sBurrow.cameraSide * 0x3400)) * 150.0f);
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        sBurrow.cameraSide = -sBurrow.cameraSide;
    }

    data->state = NPC_STATE_EXECUTED;
    DetachNpcFromPlayer(player, victim);
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Ends a spin
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.update = Burrow_PlayerUpdate;
    PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_pn_attack, 1.0f, 0.0f,
                           Animation_GetLastFrame(&gPlayerAnim_pn_attack), ANIMMODE_ONCE, -3.0f);
    ModCamera_Start(play);
}

// A Deku's attack button normally blows a bubble. Right behind someone it waits to see whether it's held.
void Burrow_PreUpdate(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);
    Actor* victim;

    if ((player == NULL) || (player->transformation != PLAYER_FORM_DEKU) || Burrow_IsActive() || !CanBeKilled() ||
        !IsPlayerReady(play, player)) {
        sHoldTimer = 0;
        return;
    }
    if (sHoldTimer == 0) {
        if (!CHECK_BTN_ALL(input->press.button, BTN_B) || (FindVictim(play, player) == NULL)) {
            return;
        }
    }
    if (!CHECK_BTN_ALL(input->cur.button, BTN_B)) {
        input->press.button |= BTN_B; // Only a tap, so blow after all
        sHoldTimer = 0;
        return;
    }
    input->press.button &= ~BTN_B;
    if (++sHoldTimer < HOLD_FRAMES) {
        input->cur.button &= ~BTN_B;
        return;
    }
    sHoldTimer = 0;
    victim = FindVictim(play, player);
    if ((victim != NULL) && Reactions_TakeOver(play, victim, NULL)) {
        if (GetNpcData(victim)->isFloating) {
            return;
        }
        Start(play, player, victim);
    }
}
