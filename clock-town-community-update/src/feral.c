#include "base.h"
#include "recompconfig.h"

// Kicking loose heads around, and eating bodies on all fours.
//
// The kick is laid over whatever the player is doing, so walking and running go on. For the rest, the player's own update
// function is paused, like during executions.

extern PlayerAnimationHeader gPlayerAnim_link_child_tunnel_start;

// These belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);
void Player_InitItemAction(PlayState* play, Player* player, PlayerItemAction itemAction);

#define KICK_FRAMES 11
#define KICK_IMPACT 4

#define HOLD_FRAMES 14
#define BITE_FRAMES 22
#define BITES_PER_BODY 8
#define BITE_HEALTH 8 // Half a heart, so a whole body is worth four
#define CROUCH_FRAME 25 // Of the crawling animation: on all fours
#define SQUAT_FRAME 11
#define CROUCH_SPEED 2
#define BODIES_PER_SQUAT 3
#define SQUAT_DELAY (10 * 20) // After the last body
#define SQUAT_FRAMES 70
#define MAX_PILES 8
#define BITES_PER_PILE 3

typedef enum {
    FERAL_NONE,
    FERAL_EAT,
    FERAL_SQUAT,
} FeralMode;

// The left leg of the game's animation for kicking a chest open, changed into a much higher swing.
static Vec3s sKickPose[KICK_FRAMES][3] = {
    { { 184, -3305, -2500 }, { 0, 0, 14500 }, { -2189, -1237, -18417 } },
    { { -583, -3624, -1500 }, { 0, 0, 16500 }, { -2230, -1053, -17839 } },
    { { -1500, -4200, -6000 }, { 0, 0, 16000 }, { -2354, -478, -16312 } },
    { { -2500, -4200, -13500 }, { 0, 0, 9000 }, { -2300, -800, -15000 } },
    { { -3000, -3800, -18500 }, { 0, 0, 2500 }, { -1980, -2130, -14500 } },
    { { -3000, -3600, -19500 }, { 0, 0, 1500 }, { -2100, -2600, -14500 } },
    { { -2800, -3400, -17000 }, { 0, 0, 3500 }, { -2163, -3000, -15500 } },
    { { -2531, -2708, -12500 }, { 0, 0, 7500 }, { -2600, -2800, -16296 } },
    { { -1924, -2598, -9000 }, { 0, 0, 10000 }, { -2700, -2529, -17177 } },
    { { -1488, -2497, -6800 }, { 0, 0, 10817 }, { -2306, -1608, -18512 } },
    { { -1246, -2443, -6187 }, { 0, 0, 10524 }, { -2020, -1239, -19243 } },
};

static struct {
    s32 frame; // 0 when not kicking
    Actor* owner;
    s32 piece; // -1 for a Bomber's head
} sKick;

static struct {
    s32 mode;
    Actor* body; // NULL when eating a pile
    s32 pile;
    ActorFunc playerUpdate;
    s32 frame;
    s32 animFrame;
    s32 isLeaving;
    s16 yaw;
    Vec3f standPos;
} sFeral;

static s32 sHoldTimer;
static s32 sBodiesEaten; // Since the last time he had to go
static s32 sSquatDelay;

static Vec3f sPiles[MAX_PILES];
static s32 sPileBites[MAX_PILES];
static s32 sPileCount;
static s32 sNextPile;

// The pose is changed right before drawing, and put back before the next update.
static Vec3s sSavedJoints[PLAYER_LIMB_MAX];
static s32 sJointsChanged;

s32 Feral_IsActive(void) {
    return sFeral.mode != FERAL_NONE;
}

void Feral_Reset(void) {
    sKick.frame = 0;
    sFeral.mode = FERAL_NONE;
    sFeral.body = NULL;
    sHoldTimer = 0;
    sPileCount = 0;
    sNextPile = 0;
    sJointsChanged = false;
}

s32 Feral_BounceOffWalls(PlayState* play, Vec3f* prev, Vec3f* pos, Vec3f* velocity) {
    CollisionPoly* poly;
    Vec3f hit;
    Vec3f n;
    f32 dot;
    s32 bgId;

    if (!BgCheck_EntityLineTest1(&play->colCtx, prev, pos, &hit, &poly, true, false, true, true, &bgId)) {
        return false;
    }
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    dot = (velocity->x * n.x) + (velocity->y * n.y) + (velocity->z * n.z);
    velocity->x = (velocity->x - (n.x * dot * 2.0f)) * 0.7f;
    velocity->y = (velocity->y - (n.y * dot * 2.0f)) * 0.7f;
    velocity->z = (velocity->z - (n.z * dot * 2.0f)) * 0.7f;
    pos->x = hit.x + (n.x * 5.0f);
    pos->y = hit.y + (n.y * 5.0f);
    pos->z = hit.z + (n.z * 5.0f);
    Splatter_Spray(pos, 6, 4.0f, 4.0f, 8.0f);
    return true;
}

// Kicking

static s32 GetHeadPos(Actor* actor, s32 pieceIndex, Vec3f* pos) {
    NpcData* data = GetNpcData(actor);

    if (pieceIndex < 0) {
        if ((data->bomberDraw == NULL) || !data->headReady || data->isHeadGone || (data->headSpinSpeed != 0)) {
            return false;
        }
        pos->x = data->severedNeckPos.x + data->headOffset.x;
        pos->y = data->severedNeckPos.y + data->headOffset.y;
        pos->z = data->severedNeckPos.z + data->headOffset.z;
        return true;
    }
    if ((pieceIndex >= data->pieceCount) || !data->pieces[pieceIndex].isHead || data->pieces[pieceIndex].isGone || (data->pieces[pieceIndex].spinSpeed != 0)) {
        return false;
    }
    *pos = data->pieces[pieceIndex].pos;
    return true;
}

static s32 CanKick(PlayState* play, Player* player) {
    u32 busy = PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_CARRYING_ACTOR | PLAYER_STATE1_800000 |
               PLAYER_STATE1_8000000 | PLAYER_STATE1_20000000;

    return !Vehicle_IsDriving() && !Execution_IsActive() && !Feral_IsActive() && !Vest_IsActive() && !Player_InCsMode(play) &&
           (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && (player->rideActor == NULL) &&
           !(player->stateFlags1 & busy) && !(player->stateFlags3 & PLAYER_STATE3_1000) && (player->speedXZ > 1.0f);
}

static void FindHeadToKick(PlayState* play, Player* player) {
    // The foot arrives a few frames later, so start early when running.
    f32 reach = 16.0f + (player->speedXZ * (KICK_IMPACT - 1));
    s32 category;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            NpcData* data = GetNpcData(actor);
            s32 i;

            if ((data == NULL) || (actor->draw == NULL) || ((data->bomberDraw == NULL) && (data->pieceCount == 0))) {
                continue;
            }
            for (i = -1; i < data->pieceCount; i++) {
                Vec3f pos;
                f32 dist;
                s16 angle;

                if (!GetHeadPos(actor, i, &pos) || (fabsf(pos.y - player->actor.world.pos.y) > 25.0f)) {
                    continue;
                }
                dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &pos);
                angle = Math_Vec3f_Yaw(&player->actor.world.pos, &pos) - player->yaw;
                if ((dist < 12.0f) || ((dist < reach) && (ABS_ALT(angle) < 0x2400))) {
                    sKick.frame = 1;
                    sKick.owner = actor;
                    sKick.piece = i;
                    Actor_PlaySfx(&player->actor, NA_SE_IT_ZORA_KICK_SWING);
                    return;
                }
            }
        }
    }
}

static void LaunchHead(PlayState* play, Player* player) {
    NpcData* data;
    Vec3f pos;
    Vec3f velocity;
    s16 yaw = player->actor.shape.rot.y + (s16)Rand_CenteredFloat(0x1000);
    f32 speed = 9.0f + (player->speedXZ * 1.1f) + (Rand_ZeroOne() * 3.0f);

    if ((sKick.owner->update == NULL) || (sKick.owner->draw == NULL)) {
        return;
    }
    data = GetNpcData(sKick.owner);
    if ((data == NULL) || !GetHeadPos(sKick.owner, sKick.piece, &pos) ||
        (Math_Vec3f_DistXZ(&player->actor.world.pos, &pos) > 45.0f)) {
        return;
    }

    velocity.x = Math_SinS(yaw) * speed;
    velocity.y = 6.0f + (Rand_ZeroOne() * 4.0f);
    velocity.z = Math_CosS(yaw) * speed;
    if (sKick.piece < 0) {
        data->headVelocity = velocity;
        data->headSpinSpeed = 0x1C00;
        data->headIsKicked = true;
    } else {
        SeveredPiece* piece = &data->pieces[sKick.piece];

        piece->velocity = velocity;
        piece->spinSpeed = 0x1C00;
        piece->isKicked = true;
    }
    if ((sKick.piece < 0) || data->canBleed) {
        Splatter_Spray(&pos, 10, 6.0f, 7.0f, 8.0f);
    }
    Actor_PlaySfx(&player->actor, NA_SE_PL_BODY_HIT);
}

// Taking over the player

static void Begin(PlayState* play, Player* player, FeralMode mode) {
    sFeral.mode = mode;
    sFeral.playerUpdate = player->actor.update;
    sFeral.frame = 0;
    sFeral.animFrame = 0;
    sFeral.isLeaving = false;
    sFeral.standPos = player->actor.world.pos;
    sFeral.yaw = player->actor.shape.rot.y;
    sKick.frame = 0;
    sHoldTimer = 0;

    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Ends the sword swing
    player->stateFlags1 &= ~PLAYER_STATE1_CHARGING_SPIN_ATTACK;
    Player_InitItemAction(play, player, PLAYER_IA_NONE);
    player->heldItemId = ITEM_FE;
    Player_SetModelGroup(player, PLAYER_MODELGROUP_DEFAULT);
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_link_child_tunnel_start, 0.0f, 0.0f, 79.0f,
                           ANIMMODE_LOOP, 0.0f);
}

static void End(PlayState* play, Player* player) {
    sFeral.mode = FERAL_NONE;
    sFeral.body = NULL;
    player->actor.update = sFeral.playerUpdate;
    func_8085B384(player, play); // Stand idle
}

static s32 IsInterrupted(PlayState* play) {
    return (play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
           (play->transitionTrigger != TRANS_TRIGGER_OFF);
}

// Moves towards the pose, or back up again. Returns true once it's reached.
static s32 StepAnimation(PlayState* play, Player* player, s32 target) {
    s32 reached;

    if (sFeral.isLeaving) {
        target = 0;
    }
    if (sFeral.animFrame < target) {
        sFeral.animFrame = MIN(sFeral.animFrame + CROUCH_SPEED, target);
    } else {
        sFeral.animFrame = MAX(sFeral.animFrame - CROUCH_SPEED, target);
    }
    reached = sFeral.animFrame == target;
    player->skelAnime.curFrame = sFeral.animFrame;
    PlayerAnimation_Update(play, &player->skelAnime);
    return reached;
}

static void PlayPlayerVoice(Player* player, u16 sfxId) {
    if (player->transformation == PLAYER_FORM_HUMAN) {
        sfxId += SFX_VOICE_BANK_SIZE;
    }
    AudioSfx_PlaySfx(sfxId, &player->actor.projectedPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                     &gSfxDefaultReverb);
}

// Eating

// A point on the body, which may be lying down
static void GetBodyPoint(Actor* actor, f32 height, Vec3f* pos) {
    Vec3f offset = { 0.0f, 0.0f, 0.0f };

    // Someone who died as a ragdoll lies right where he is.
    offset.y = (GetNpcData(actor)->isRagdoll || GetNpcData(actor)->isCut) ? 3.0f : height;
    Matrix_Push();
    Matrix_Translate(actor->world.pos.x, actor->world.pos.y, actor->world.pos.z, MTXMODE_NEW);
    Matrix_RotateYS(actor->shape.rot.y, MTXMODE_APPLY);
    Matrix_RotateXS(actor->shape.rot.x, MTXMODE_APPLY);
    Matrix_RotateZS(actor->shape.rot.z, MTXMODE_APPLY);
    Matrix_MultVec3f(&offset, pos);
    Matrix_Pop();
}

static void GetMeatPos(Actor* actor, Vec3f* pos) {
    NpcData* data = GetNpcData(actor);

    GetBodyPoint(actor, (data->bomberDraw != NULL) ? 20.0f : CLAMP(data->dimHeight * 0.5f, 5.0f, 60.0f), pos);
    pos->y += 6.0f;
}

static s32 CanBeEaten(Actor* actor, NpcData* data) {
    if ((data == NULL) || (actor->draw == NULL) || (actor->update == NULL) || data->isEaten) {
        return false;
    }
    return ((data->bomberDraw != NULL) && data->headReady && (data->timer >= 30)) ||
           ((data->state == NPC_STATE_DYING) && data->hasPool);
}

s32 Feral_CanBeEaten(Actor* actor) {
    return (actor->init == NULL) && (actor->update != NULL) && CanBeEaten(actor, GetNpcData(actor)) &&
           !((sFeral.mode != FERAL_NONE) && (sFeral.body == actor));
}

void Feral_GetMeatPos(Actor* actor, Vec3f* pos) {
    GetMeatPos(actor, pos);
}

static s32 FindPile(Player* player, f32* nearestDist) {
    s32 nearest = -1;
    s32 i;

    *nearestDist = 40.0f;
    for (i = 0; i < sPileCount; i++) {
        f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &sPiles[i]);

        if ((sPileBites[i] < BITES_PER_PILE) && (dist < *nearestDist) &&
            (fabsf(sPiles[i].y - player->actor.world.pos.y) < 30.0f)) {
            nearest = i;
            *nearestDist = dist;
        }
    }
    return nearest;
}

static Actor* FindBody(PlayState* play, Player* player, f32 nearestDist) {
    Actor* nearest = NULL;
    s32 category;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            Vec3f pos;
            f32 dist;

            if (!CanBeEaten(actor, GetNpcData(actor))) {
                continue;
            }
            GetMeatPos(actor, &pos);
            dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &pos);
            if ((dist < nearestDist) && (fabsf(pos.y - player->actor.world.pos.y) < 30.0f)) {
                nearest = actor;
                nearestDist = dist;
            }
        }
    }
    return nearest;
}

static void Bite(PlayState* play, Player* player, s32 time) {
    Actor* body = sFeral.body;
    NpcData* data = GetNpcData(body);
    s32 isBomber = data->bomberDraw != NULL;
    s32 bleeds = isBomber || data->canBleed;
    Vec3f meat;

    GetMeatPos(body, &meat);
    switch (time) {
        case 1:
            if ((data->bites % 2) == 0) {
                Actor_PlaySfx(&player->actor, NA_SE_EN_REDEAD_CRY);
            }
            break;
        case 5: // Teeth in
            Actor_PlaySfx(body, NA_SE_EN_DODO_M_EAT);
            if (bleeds) {
                Bloody_Mouth(2);
                Blood_SpawnDroplets(play, &meat, 6, 3.0f, 5.0f);
            }
            break;
        case 8:
        case 11:
            if (bleeds) {
                Blood_SpawnDroplets(play, &meat, 3, 2.5f, 4.0f);
            }
            break;
        case 14: // Tears a piece off
            Actor_PlaySfx(body, NA_SE_EN_CUTBODY);
            data->bites++;
            if (bleeds) {
                Splatter_Jet(&meat, sFeral.yaw + 0x8000 + (s16)Rand_CenteredFloat(0x6000), 14, 7.0f, 11.0f, 8.0f);
                Splatter_ChunksOf(body, &meat, 2, 5.0f);
                Bloody_Splash(&meat, 1, 0.9f);
            }
            if (!isBomber && Dismember_IsEnabled() && ((data->bites == 3) || (data->bites == 6))) {
                data->severRequest = SEVER_ANY;
            }
            break;
        case 18: // Swallows it, which is healthy
            Actor_PlaySfx(&player->actor, NA_SE_EN_GOLON_SIRLOIN_EAT - SFX_FLAG);
            if (gSaveContext.save.saveInfo.playerData.health < gSaveContext.save.saveInfo.playerData.healthCapacity) {
                Health_ChangeBy(play, BITE_HEALTH);
            }
            break;
        case BITE_FRAMES - 1:
            if (data->bites < BITES_PER_BODY) {
                break;
            }
            // Nothing left but a stain
            data->isEaten = true;
            if (++sBodiesEaten == BODIES_PER_SQUAT) {
                sSquatDelay = SQUAT_DELAY;
            }
            body->shape.shadowDraw = NULL;
            if (bleeds) {
                Splatter_Spray(&meat, 20, 7.0f, 7.0f, 10.0f);
                Splatter_ChunksOf(body, &meat, 5, 5.0f);
                Splatter_Pool(play, &meat, 50.0f);
            }
            sFeral.isLeaving = true;
            sFeral.frame = 0;
            break;
        default:
            break;
    }
}

static void SpawnCrumbs(PlayState* play, Vec3f* pos, s32 count) {
    static Color_RGBA8 sPrim = { 110, 66, 26, 255 };
    static Color_RGBA8 sEnv = { 60, 34, 10, 255 };
    Vec3f accel = { 0.0f, -1.0f, 0.0f };
    s32 i;

    for (i = 0; i < count; i++) {
        Vec3f velocity;

        velocity.x = Rand_CenteredFloat(5.0f);
        velocity.y = 2.0f + (Rand_ZeroOne() * 3.0f);
        velocity.z = Rand_CenteredFloat(5.0f);
        EffectSsDtBubble_SpawnCustomColor(play, pos, &velocity, &accel, &sPrim, &sEnv, 12 + (s16)(Rand_ZeroOne() * 10.0f),
                                          14, false);
    }
}

static void BitePile(PlayState* play, Player* player, s32 time) {
    Vec3f pos = sPiles[sFeral.pile];

    pos.y += 5.0f;
    switch (time) {
        case 5:
            Actor_PlaySfx(&player->actor, NA_SE_EN_DODO_M_EAT);
            SpawnCrumbs(play, &pos, 4);
            break;
        case 9:
            SpawnCrumbs(play, &pos, 2);
            break;
        case 14: // The pile gets smaller with every bite
            sPileBites[sFeral.pile]++;
            SpawnCrumbs(play, &pos, 5);
            break;
        case 18:
            Actor_PlaySfx(&player->actor, NA_SE_EN_GOLON_SIRLOIN_EAT - SFX_FLAG);
            break;
        case BITE_FRAMES - 1:
            if (sPileBites[sFeral.pile] >= BITES_PER_PILE) {
                sFeral.isLeaving = true;
                sFeral.frame = 0;
            }
            break;
        default:
            break;
    }
}

static void UpdateEating(PlayState* play, Player* player) {
    Actor* body = sFeral.body;
    NpcData* data = ((body != NULL) && (body->update != NULL)) ? GetNpcData(body) : NULL;

    if (!sFeral.isLeaving) {
        if (((body != NULL) && !CanBeEaten(body, data)) ||
            !CHECK_BTN_ALL(CONTROLLER1(&play->state)->cur.button, BTN_B)) {
            sFeral.isLeaving = true;
            sFeral.frame = 0;
        } else {
            // Don't let it vanish halfway.
            if (body != NULL) {
                data->timer = MIN(data->timer, (data->bomberDraw != NULL) ? 60 : 100);
            }
        }
    }

    if (StepAnimation(play, player, CROUCH_FRAME)) {
        if (sFeral.isLeaving) {
            End(play, player);
            return;
        }
        if (body != NULL) {
            Bite(play, player, sFeral.frame % BITE_FRAMES);
        } else {
            BitePile(play, player, sFeral.frame % BITE_FRAMES);
        }
        sFeral.frame++;
    }
}

// The call of nature

static void UpdateSquatting(PlayState* play, Player* player) {
    if (!StepAnimation(play, player, SQUAT_FRAME)) {
        return;
    }
    if (sFeral.isLeaving) {
        End(play, player);
        return;
    }

    sFeral.frame++;
    if ((sFeral.frame == 8) || (sFeral.frame == 32)) {
        PlayPlayerVoice(player, NA_SE_VO_LI_PUSH);
    }
    if (sFeral.frame == 50) {
        CollisionPoly* poly;
        Vec3f pos = player->actor.world.pos;
        Vec3f velocity = { 0.0f, 0.6f, 0.0f };
        Vec3f accel = { 0.0f, 0.05f, 0.0f };
        static Color_RGBA8 sPrim = { 120, 110, 60, 120 };
        static Color_RGBA8 sEnv = { 70, 60, 20, 120 };
        f32 floorY;

        pos.x -= Math_SinS(sFeral.yaw) * 13.0f;
        pos.y += 20.0f;
        pos.z -= Math_CosS(sFeral.yaw) * 13.0f;
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
        pos.y = (fabsf(floorY - player->actor.world.pos.y) < 20.0f) ? floorY : player->actor.world.pos.y;
        sPiles[sNextPile] = pos;
        sPileBites[sNextPile] = 0;
        sNextPile = (sNextPile + 1) % MAX_PILES;
        sPileCount = MIN(sPileCount + 1, MAX_PILES);

        Actor_PlaySfx(&player->actor, NA_SE_EN_CUTBODY);
        pos.y += 10.0f;
        func_800B0DE0(play, &pos, &velocity, &accel, &sPrim, &sEnv, 80, 8);
    }
    if (sFeral.frame == 58) {
        PlayPlayerVoice(player, NA_SE_VO_LI_BREATH_REST);
    }
    if (sFeral.frame >= SQUAT_FRAMES) {
        sFeral.isLeaving = true;
    }
}

static void Feral_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;

    if ((sFeral.mode == FERAL_NONE) || IsInterrupted(play)) {
        End(play, player);
        return;
    }
    thisx->world.pos.x += (sFeral.standPos.x - thisx->world.pos.x) * 0.35f;
    thisx->world.pos.z += (sFeral.standPos.z - thisx->world.pos.z) * 0.35f;
    thisx->world.pos.y = sFeral.standPos.y;
    Math_ScaledStepToS(&thisx->shape.rot.y, sFeral.yaw, 0x1800);
    thisx->world.rot.y = player->yaw = thisx->shape.rot.y;
    Actor_SetFocus(thisx, 25.0f);

    if (sFeral.mode == FERAL_EAT) {
        UpdateEating(play, player);
    } else {
        UpdateSquatting(play, player);
    }
}

// Either a body or, if that is NULL, a pile
static void StartEating(PlayState* play, Player* player, Actor* body, s32 pile) {
    CollisionPoly* poly;
    Vec3f meat;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    f32 dist = (player->transformation == PLAYER_FORM_FIERCE_DEITY) ? 36.0f : 24.0f;
    f32 floorY;
    s32 bgId;

    Begin(play, player, FERAL_EAT);
    sFeral.body = body;
    sFeral.pile = pile;
    if (body != NULL) {
        GetMeatPos(body, &meat);
    } else {
        meat = sPiles[pile];
    }
    if (Math_Vec3f_DistXZ(&player->actor.world.pos, &meat) > 3.0f) {
        sFeral.yaw = Math_Vec3f_Yaw(&player->actor.world.pos, &meat);
    }

    // Far enough away for the head to end up over the body, unless there's a wall or a ledge there
    to.x = meat.x - (Math_SinS(sFeral.yaw) * dist);
    to.y = player->actor.world.pos.y + 20.0f;
    to.z = meat.z - (Math_CosS(sFeral.yaw) * dist);
    from = player->actor.world.pos;
    from.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to);
    if ((fabsf(floorY - player->actor.world.pos.y) < 15.0f) &&
        !BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        sFeral.standPos.x = to.x;
        sFeral.standPos.y = floorY;
        sFeral.standPos.z = to.z;
    }
    player->actor.update = Feral_PlayerUpdate;
}

void Feral_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    if (sJointsChanged) {
        Lib_MemCpy(player->skelAnime.jointTable, sSavedJoints, sizeof(sSavedJoints));
        sJointsChanged = false;
    }
    DECR(sSquatDelay);

    if (sKick.frame > 0) {
        if (!CanKick(play, player) && (sKick.frame < KICK_IMPACT)) {
            sKick.frame = 0;
        } else {
            if (sKick.frame == KICK_IMPACT) {
                LaunchHead(play, player);
            }
            if (++sKick.frame > KICK_FRAMES) {
                sKick.frame = 0;
            }
        }
    } else if (CanKick(play, player)) {
        FindHeadToKick(play, player);
    }

    if (((player->transformation != PLAYER_FORM_HUMAN) && (player->transformation != PLAYER_FORM_FIERCE_DEITY)) ||
        !IsPlayerReady(play, player)) {
        sHoldTimer = 0;
        return;
    }

    if ((sBodiesEaten >= BODIES_PER_SQUAT) && (sSquatDelay == 0) && (player->speedXZ < 1.0f) && (player->meleeWeaponState == 0)) {
        sBodiesEaten = 0;
        Begin(play, player, FERAL_SQUAT);
        player->actor.update = Feral_PlayerUpdate;
        return;
    }

    if (CHECK_BTN_ALL(CONTROLLER1(&play->state)->cur.button, BTN_B)) {
        f32 pileDist;
        s32 pile = FindPile(player, &pileDist);
        // Whatever is closest
        Actor* body = FindBody(play, player, (pile >= 0) ? pileDist : 50.0f);

        if ((body == NULL) && (pile < 0)) {
            sHoldTimer = 0;
        } else if (++sHoldTimer >= HOLD_FRAMES) {
            StartEating(play, player, body, pile);
        }
    } else {
        sHoldTimer = 0;
    }
}

// Drawing

static s16 Mix(s16 from, s16 to, f32 weight) {
    return from + (s16)((s16)(to - from) * weight);
}

static f32 Ramp(f32 value, f32 start, f32 end) {
    return CLAMP((value - start) / (end - start), 0.0f, 1.0f);
}

// From 1 to KICK_FRAMES
void Feral_PoseKick(Vec3s* joints, s32 frame) {
    f32 weight = MIN(MIN(frame * 0.5f, (KICK_FRAMES + 1 - frame) * 0.34f), 1.0f);
    s32 i;

    for (i = 0; i < 3; i++) {
        Vec3s* joint = &joints[PLAYER_LIMB_LEFT_THIGH + i];
        Vec3s* pose = &sKickPose[frame - 1][i];

        joint->x = Mix(joint->x, pose->x, weight);
        joint->y = Mix(joint->y, pose->y, weight);
        joint->z = Mix(joint->z, pose->z, weight);
    }
}

static void PoseEating(Vec3s* joints) {
    f32 time = sFeral.frame % BITE_FRAMES;
    f32 dive;
    f32 rip;

    joints[0].z += 2000; // The animation starts behind the player's position.
    if (sFeral.isLeaving || (sFeral.animFrame != CROUCH_FRAME)) {
        return;
    }

    // Down into the body, shaking from side to side, then up with a piece of it, chewing.
    dive = Ramp(time, 0.0f, 4.0f) * (1.0f - Ramp(time, 12.0f, 14.0f));
    rip = Ramp(time, 12.0f, 14.0f) * (1.0f - Ramp(time, 17.0f, 21.0f));
    joints[0].y -= 250.0f * dive;
    joints[PLAYER_LIMB_UPPER_ROOT].z += (s16)((4500.0f * dive) - (6500.0f * rip));
    joints[PLAYER_LIMB_HEAD].z += (s16)((6500.0f * dive) - (7500.0f * rip));
    if ((time >= 5.0f) && (time <= 12.0f)) {
        f32 shake = Math_SinS((s16)(time * 0x5800));

        joints[PLAYER_LIMB_HEAD].x += (s16)(shake * 5000.0f);
        joints[PLAYER_LIMB_HEAD].y += (s16)(shake * 3500.0f);
        joints[PLAYER_LIMB_UPPER_ROOT].x += (s16)(shake * 1500.0f);
    } else if (time > 15.0f) {
        joints[PLAYER_LIMB_HEAD].z += (s16)(Math_SinS((s16)(time * 0x6000)) * 1100.0f);
    }
}

static void PoseSquatting(Vec3s* joints) {
    joints[0].z += 2000;
    if (!sFeral.isLeaving && (sFeral.animFrame == SQUAT_FRAME)) {
        // Straining
        f32 strain = (sFeral.frame < 50) ? 1.0f : 0.0f;

        joints[PLAYER_LIMB_UPPER_ROOT].x += (s16)(Math_SinS((s16)(sFeral.frame * 0x7000)) * 260.0f * strain);
        joints[PLAYER_LIMB_HEAD].z += (s16)(2200.0f * strain);
    }
}

#define PILE_RINGS 6
#define PILE_SIDES 8

static void DrawPiles(PlayState* play) {
    // Three rolls on top of each other, ending in a point
    static f32 sRingSize[PILE_RINGS] = { 80.0f, 100.0f, 62.0f, 76.0f, 36.0f, 46.0f };
    static f32 sRingHeight[PILE_RINGS] = { 0.0f, 25.0f, 48.0f, 68.0f, 88.0f, 104.0f };
    static Vtx sVtx[(PILE_RINGS * PILE_SIDES) + 1];
    static s32 sReady = false;
    s32 ring;
    s32 side;
    s32 i;

    if (sPileCount == 0) {
        return;
    }
    if (!sReady) {
        for (i = 0; i <= (PILE_RINGS * PILE_SIDES); i++) {
            s32 isTip = i == (PILE_RINGS * PILE_SIDES);
            s16 angle = (i % PILE_SIDES) * (0x10000 / PILE_SIDES);
            f32 size = isTip ? 0.0f : sRingSize[i / PILE_SIDES];
            f32 light = (isTip || ((i / PILE_SIDES) & 1)) ? 1.0f : 0.55f;

            light *= 0.85f + (Math_SinS(angle) * 0.15f);
            sVtx[i].v.ob[0] = Math_SinS(angle) * size;
            sVtx[i].v.ob[1] = isTip ? 145.0f : sRingHeight[i / PILE_SIDES];
            sVtx[i].v.ob[2] = Math_CosS(angle) * size;
            sVtx[i].v.cn[0] = 112.0f * light;
            sVtx[i].v.cn[1] = 68.0f * light;
            sVtx[i].v.cn[2] = 28.0f * light;
            sVtx[i].v.cn[3] = 255;
        }
        sReady = true;
    }

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_25);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, SHADE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    for (i = 0; i < sPileCount; i++) {
        f32 scale = 0.06f * (1.0f - (sPileBites[i] * 0.25f));

        if (sPileBites[i] >= BITES_PER_PILE) {
            continue;
        }
        Matrix_Translate(sPiles[i].x, sPiles[i].y, sPiles[i].z, MTXMODE_NEW);
        Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        for (ring = 0; ring < PILE_RINGS; ring++) {
            s32 isLast = ring == (PILE_RINGS - 1);

            gSPVertex(POLY_OPA_DISP++, &sVtx[ring * PILE_SIDES], isLast ? (PILE_SIDES + 1) : (PILE_SIDES * 2), 0);
            for (side = 0; side < PILE_SIDES; side++) {
                s32 next = (side + 1) % PILE_SIDES;

                if (isLast) {
                    gSP1Triangle(POLY_OPA_DISP++, side, next, PILE_SIDES, 0);
                } else {
                    gSP2Triangles(POLY_OPA_DISP++, side, next, PILE_SIDES + next, 0, side, PILE_SIDES + next,
                                  PILE_SIDES + side, 0);
                }
            }
        }
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK | G_LIGHTING);
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}

void Feral_PreDraw(PlayState* play) {
    Player* player = GET_PLAYER(play);

    DrawPiles(play);

    if ((player == NULL) || sJointsChanged || ((sKick.frame == 0) && (sFeral.mode == FERAL_NONE))) {
        return;
    }
    Lib_MemCpy(sSavedJoints, player->skelAnime.jointTable, sizeof(sSavedJoints));
    sJointsChanged = true;
    if (sFeral.mode == FERAL_EAT) {
        PoseEating(player->skelAnime.jointTable);
    } else if (sFeral.mode == FERAL_SQUAT) {
        PoseSquatting(player->skelAnime.jointTable);
    } else {
        Feral_PoseKick(player->skelAnime.jointTable, sKick.frame);
    }
}
