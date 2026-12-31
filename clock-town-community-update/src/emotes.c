#include "gun_executions.h"
#include "emotes.h"
#include "guns.h"
#include "gun_wheel.h"

// Waving, sitting and the like, just for fun. Hold L and press B for a wheel with all of them, point and let go of L.
// They run inside the game's own way of standing still, as if they were one of the things Link does when he's bored. So
// whatever ends that, like walking, a hit or someone who talks, ends an emote as well.

void func_8085B384(Player* player, PlayState* play); // Stand idle
void Player_Action_Idle(Player* player, PlayState* play);

extern PlayerAnimationHeader gPlayerAnim_cl_tewofuru;
extern PlayerAnimationHeader gPlayerAnim_al_unun;
extern PlayerAnimationHeader gPlayerAnim_al_no;
extern PlayerAnimationHeader gPlayerAnim_link_normal_talk_free;
extern PlayerAnimationHeader gPlayerAnim_link_normal_talk_free_wait;
extern PlayerAnimationHeader gPlayerAnim_link_normal_wait_free;
extern PlayerAnimationHeader gPlayerAnim_alink_ozigi;
extern PlayerAnimationHeader gPlayerAnim_alink_ozigi_loop;
extern PlayerAnimationHeader gPlayerAnim_alink_ozigi_modori;
extern PlayerAnimationHeader gPlayerAnim_alink_dance_loop;
extern PlayerAnimationHeader gPlayerAnim_demo_suwari1;
extern PlayerAnimationHeader gPlayerAnim_demo_suwari2;
extern PlayerAnimationHeader gPlayerAnim_demo_suwari3;
extern PlayerAnimationHeader gPlayerAnim_clink_op3_wait1;
extern PlayerAnimationHeader gPlayerAnim_link_keirei;

#define FOREVER 0
#define HOLD -1 // Goes on until SALUTE_HOLD, and stays there
#define SALUTE_HOLD 35.0f
#define SETTLE_FRAMES 40
#define WHEEL_X 160
#define WHEEL_Y 100
#define WHEEL_RADIUS 62.0f

typedef struct {
    PlayerAnimationHeader* anim;
    f32 speed;
    s16 repeats; // Or FOREVER, or HOLD
    f32 morph;   // Updates that it takes to get from the last one to this one
} Stage;

#define STAGES 3

static const Stage sStages[EMOTE_MAX][STAGES] = {
    { { &gPlayerAnim_cl_tewofuru, 0.9f, 4, 6.0f } },
    { { &gPlayerAnim_al_unun, 0.8f, 1, 5.0f } },
    { { &gPlayerAnim_al_no, 0.8f, 1, 5.0f } },
    { { &gPlayerAnim_link_normal_talk_free, 0.67f, 1, 5.0f }, { &gPlayerAnim_link_normal_talk_free_wait, 0.67f, FOREVER, 0.0f } },
    { { &gPlayerAnim_alink_ozigi, 0.8f, 1, 5.0f },
      { &gPlayerAnim_alink_ozigi_loop, 0.67f, 1, 0.0f },
      { &gPlayerAnim_alink_ozigi_modori, 0.8f, 1, 0.0f } },
    { { &gPlayerAnim_alink_dance_loop, 0.8f, FOREVER, 6.0f } },
    { { &gPlayerAnim_demo_suwari1, 0.67f, FOREVER, 9.0f } },
    { { &gPlayerAnim_clink_op3_wait1, 0.5f, FOREVER, 13.0f } },
    { { &gPlayerAnim_link_keirei, 1.1f, HOLD, 5.0f } },
};

// The wheel

static u8 sIsOpen;
static u8 sIsStanding;
static u8 sSettle; // The wheel is closed, but a stick still points.
static s32 sSlot;
static f32 sOpen; // 0 to 1
static f32 sGrow[EMOTE_MAX];

// The emote

static s32 sEmote = -1;
static s32 sStage;
static s32 sRepeat;
static s32 sTime;
static f32 sLastFrame;
static PlayerAnimationHeader* sAnim;
static s16 sNextLook; // When he looks around while sitting
static u8 sIsOnEdge;
static u8 sIsMoving;
static Vec3f sSeat;
static s16 sSeatYaw;
static ALIGNED(16) u8 sStandBuffer[PLAYER_LIMB_BUF_SIZE + 0x20]; // How he would stand
static u8 sHasStand;

void Emotes_Reset(void) {
    sIsOpen = false;
    sSettle = 0;
    sOpen = 0.0f;
    sEmote = -1;
}

s32 Emotes_HoldsCamera(void) {
    return sIsOpen || (sSettle > 0);
}

static s32 CanEmote(PlayState* play, Player* player) {
    return Guns_IsFree(play, player) && (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && !Grab_IsActive() &&
           !Izuna_IsActive() && !GunExec_IsActive() && !Burrow_IsActive() && (play->pauseCtx.state == PAUSE_STATE_OFF);
}

static f32 GetFloorAt(PlayState* play, Player* player, f32 x, f32 y, f32 z) {
    CollisionPoly* poly;
    Vec3f pos;
    s32 bgId;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return BgCheck_EntityRaycastFloor5(&play->colCtx, &poly, &bgId, &player->actor, &pos);
}

#define EDGE_REACH 48.0f

// How far behind the edge he sits, so that his knees are past it and his legs hang in front. Every form has its own legs.
static f32 sSeatBack[PLAYER_FORM_MAX] = { 5.5f, 5.5f, 5.5f, 3.5f, 3.5f };
// His hips are lifted by this, or his thighs would sink into what he sits on.
static s16 sSeatLift[PLAYER_FORM_MAX] = { 0, 0, 0, 340, 340 };
// And lying down he has to come down to the ground.
static s16 sLieDrop[PLAYER_FORM_MAX] = { 1750, 200, 1400, 0, 1070 };

// A drop close by that is deep enough to let his legs hang down
static s32 FindEdge(PlayState* play, Player* player) {
    static const s16 sTurns[] = { 0, 0x1000, -0x1000, 0x2000, -0x2000, 0x3000, -0x3000, 0x4000, -0x4000,
                                  0x5000, -0x5000, 0x6000, -0x6000, 0x7000, -0x7000, -0x8000 };
    Vec3f* pos = &player->actor.world.pos;
    f32 size = player->ageProperties->unk_08;
    f32 drop = 34.0f * size;
    f32 nearest = EDGE_REACH + 1.0f;
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sTurns); i++) {
        s16 yaw = player->actor.shape.rot.y + sTurns[i];
        f32 x = Math_SinS(yaw);
        f32 z = Math_CosS(yaw);
        f32 dist;

        for (dist = 4.0f; dist <= EDGE_REACH; dist += 4.0f) {
            f32 floorY = GetFloorAt(play, player, pos->x + (x * dist), pos->y + 25.0f, pos->z + (z * dist));
            Vec3f from;
            Vec3f to;
            Vec3f hit;
            CollisionPoly* poly;
            s32 bgId;
            f32 in;
            f32 out;
            s32 k;

            if (fabsf(floorY - pos->y) < 8.0f) {
                continue;
            }
            if (floorY > (pos->y - drop)) {
                break; // A step, or something to walk against
            }
            // The exact place
            in = dist - 4.0f;
            out = dist;
            for (k = 0; k < 5; k++) {
                f32 middle = (in + out) * 0.5f;

                if (fabsf(GetFloorAt(play, player, pos->x + (x * middle), pos->y + 25.0f, pos->z + (z * middle)) - pos->y) < 8.0f) {
                    in = middle;
                } else {
                    out = middle;
                }
            }
            // His legs need room too.
            from = *pos;
            from.y += 14.0f;
            to.x = pos->x + (x * (in + (16.0f * size)));
            to.y = from.y;
            to.z = pos->z + (z * (in + (16.0f * size)));
            if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
                break;
            }
            // The way he already looks is worth a few steps.
            if ((in + (ABS_ALT(sTurns[i]) * 0.0008f)) < nearest) {
                f32 back = sSeatBack[player->transformation];

                nearest = in + (ABS_ALT(sTurns[i]) * 0.0008f);
                sSeat.x = pos->x + (x * (in - back));
                sSeat.y = pos->y;
                sSeat.z = pos->z + (z * (in - back));
                sSeatYaw = yaw;
            }
            break;
        }
    }
    return nearest <= EDGE_REACH;
}

static void PlayStage(PlayState* play, Player* player, s32 stage) {
    const Stage* info = &sStages[sEmote][stage];

    sStage = stage;
    sRepeat = 0;
    sAnim = info->anim;
    sLastFrame = 0.0f;
    PlayerAnimation_Change(play, &player->skelAnime, info->anim, info->speed, 0.0f, Animation_GetLastFrame(info->anim),
                           ((info->repeats == 1) || (info->repeats == HOLD)) ? ANIMMODE_ONCE : ANIMMODE_LOOP, -info->morph);
}

static void Start(PlayState* play, Player* player, s32 emote) {
    Guns_PutAway();
    if (player->actionFunc != Player_Action_Idle) {
        func_8085B384(player, play);
    }
    player->speedXZ = 0.0f;
    sEmote = emote;
    sTime = 0;
    sHasStand = false;
    sNextLook = 100 + (s16)(Rand_ZeroOne() * 80.0f);
    sIsMoving = sIsOnEdge = (emote == EMOTE_SIT) && FindEdge(play, player);
    PlayStage(play, player, 0);
}

static void Stop(PlayState* play, Player* player) {
    if ((player->actionFunc == Player_Action_Idle) && (player->skelAnime.animation == sAnim)) {
        func_8085B384(player, play);
    }
    sEmote = -1;
}

static void UpdateEmote(PlayState* play, Player* player) {
    SkelAnime* skelAnime = &player->skelAnime;
    const Stage* info = &sStages[sEmote][sStage];

    if ((player->actionFunc != Player_Action_Idle) || (skelAnime->animation != sAnim) || !CanEmote(play, player)) {
        Stop(play, player);
        return;
    }
    sTime++;
    if (info->repeats == FOREVER) {
        if ((sEmote == EMOTE_SIT) && (sTime >= sNextLook)) {
            // The other two ways he sits there in the opening of the game, one after the other
            static PlayerAnimationHeader* sSitting[] = { &gPlayerAnim_demo_suwari1, &gPlayerAnim_demo_suwari2,
                                                         &gPlayerAnim_demo_suwari3 };
            s32 next = (sAnim != sSitting[0]) ? 0 : (Rand_ZeroOne() < 0.6f) ? 1 : 2;

            sAnim = sSitting[next];
            PlayerAnimation_Change(play, skelAnime, sAnim, 0.67f, 0.0f, Animation_GetLastFrame(sAnim), ANIMMODE_LOOP, -10.0f);
            sNextLook = sTime + ((next == 0) ? (120 + (s32)(Rand_ZeroOne() * 120.0f)) : (70 + (s32)(Rand_ZeroOne() * 40.0f)));
        }
    } else if (info->repeats == HOLD) {
        // It never gets to its last frame, or the game would think that he's done.
        if (skelAnime->curFrame >= SALUTE_HOLD) {
            skelAnime->playSpeed = 0.0f;
        }
    } else if (info->repeats > 1) {
        if (skelAnime->curFrame < sLastFrame) {
            sRepeat++;
        }
        sLastFrame = skelAnime->curFrame;
        if (sRepeat >= info->repeats) {
            Stop(play, player);
            return;
        }
    } else if (((sStage + 1) < STAGES) && (sStages[sEmote][sStage + 1].anim != NULL) && (skelAnime->morphWeight <= 0.0f) &&
               (skelAnime->curFrame >= (skelAnime->endFrame - info->speed))) {
        PlayStage(play, player, sStage + 1); // Before the game thinks he's done
    }
    if (sIsMoving) {
        f32 left = Math_Vec3f_StepToXZ(&player->actor.world.pos, &sSeat, 3.0f);

        Math_ScaledStepToS(&player->actor.shape.rot.y, sSeatYaw, 0x1000);
        player->yaw = player->actor.world.rot.y = player->actor.shape.rot.y;
        sIsMoving = (left > 0.5f) || (player->actor.shape.rot.y != sSeatYaw);
        if (sTime > 40) {
            sIsMoving = false; // Something is in the way.
        }
    }
    if (sEmote == EMOTE_WAVE) {
        PlayerAnimationHeader* stand = &gPlayerAnim_link_normal_wait_free;

        AnimTaskQueue_AddLoadPlayerFrame(play, stand, (s32)(sTime * 0.67f) % (Animation_GetLastFrame(stand) + 1), PLAYER_LIMB_MAX,
                                         (Vec3s*)ALIGN16((uintptr_t)sStandBuffer));
        sHasStand = true;
    }
}

static void Mix(s16* value, s16 to, f32 part) {
    *value += (s16)((s16)(to - *value) * part);
}

static void MixJoint(Vec3s* joint, const Vec3s* to, f32 part) {
    Mix(&joint->x, to->x, part);
    Mix(&joint->y, to->y, part);
    Mix(&joint->z, to->z, part);
}

static void TurnJoint(Vec3s* joint, s16 x, s16 y, s16 z, f32 part) {
    Vec3s to;

    to.x = x;
    to.y = y;
    to.z = z;
    MixJoint(joint, &to, part);
}

static void SetFace(Vec3s* joints, s32 eyes, s32 mouth) {
    s16* face = &GET_APPEARANCE_FROM_JOINT_TABLE(joints);

    *face = (*face & 0xFF00) | ((mouth + 1) << 4) | (eyes + 1);
}

// All joints of this update are known now. What the game's own animations don't have is added here, which is early enough for
// the other players to see it as well.
static PlayState* sAnimPlay;

RECOMP_HOOK("AnimTaskQueue_Update") void Emotes_BeforeAnimations(PlayState* play, AnimTaskQueue* queue) {
    sAnimPlay = play;
}

RECOMP_HOOK_RETURN("AnimTaskQueue_Update") void Emotes_AfterAnimations(void) {
    PlayState* play = sAnimPlay;
    Player* player;
    Vec3s* joints;
    f32 part;
    s32 i;

    sAnimPlay = NULL;
    if ((sEmote < 0) || (play == NULL) || ((player = GET_PLAYER(play)) == NULL) || (player->skelAnime.animation != sAnim) ||
        (player->actionFunc != Player_Action_Idle)) {
        return;
    }
    joints = player->skelAnime.jointTable;
    part = CLAMP(sTime / 7.0f, 0.0f, 1.0f);
    if ((sEmote == EMOTE_WAVE) && sHasStand) {
        // The game only has him wave from a horse.
        Vec3s* stand = (Vec3s*)ALIGN16((uintptr_t)sStandBuffer);

        for (i = 0; i <= PLAYER_LIMB_LEFT_FOOT; i++) {
            if (i == 0) {
                joints[0].x += (s16)((stand[0].x - joints[0].x) * part);
                joints[0].y += (s16)((stand[0].y - joints[0].y) * part);
                joints[0].z += (s16)((stand[0].z - joints[0].z) * part);
            } else {
                MixJoint(&joints[i], &stand[i], part);
            }
        }
    } else if ((sEmote == EMOTE_SIT) && sIsOnEdge) {
        joints[0].y += (s16)(sSeatLift[player->transformation] * part);
    } else if (sEmote == EMOTE_SIT) {
        // On the ground, with one knee up, and his feet move a little.
        f32 sway = Math_SinF(sTime * 0.07f);

        TurnJoint(&joints[PLAYER_LIMB_RIGHT_THIGH], -596, 1625, -16600, part);
        TurnJoint(&joints[PLAYER_LIMB_RIGHT_SHIN], 0, 0, 1200, part);
        TurnJoint(&joints[PLAYER_LIMB_LEFT_THIGH], 3305, -2492, -23000 + (s16)(sway * 300.0f), part);
        TurnJoint(&joints[PLAYER_LIMB_LEFT_SHIN], 0, 0, 14000 - (s16)(sway * 600.0f), part);
        joints[0].y += (s16)((sSeatLift[player->transformation] - 80) * part);
    } else if ((sEmote == EMOTE_SALUTE) && (player->skelAnime.playSpeed == 0.0f)) {
        joints[PLAYER_LIMB_UPPER_ROOT].z += (s16)(Math_SinF(sTime * 0.12f) * 130.0f); // He breathes, but nothing else moves.
    } else if (sEmote == EMOTE_SLEEP) {
        joints[0].y -= (s16)(sLieDrop[player->transformation] * part);
        joints[PLAYER_LIMB_UPPER_ROOT].z += (s16)(Math_SinF(sTime * 0.1f) * 420.0f * part); // He breathes.
        joints[PLAYER_LIMB_HEAD].z += (s16)(Math_SinF((sTime * 0.1f) - 0.6f) * 300.0f * part);
        if (sTime > 8) {
            SetFace(joints, (sTime > 14) ? PLAYER_EYES_CLOSED : PLAYER_EYES_HALF, PLAYER_MOUTH_CLOSED);
        }
    }
}

void Emotes_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Input* input = CONTROLLER1(&play->state);
    s32 i;

    if (player == NULL) {
        return;
    }
    if (!sIsOpen && CHECK_BTN_ALL(input->cur.button, BTN_L) && CHECK_BTN_ALL(input->press.button, BTN_B) && CanEmote(play, player)) {
        sIsOpen = true;
        sIsStanding = player->speedXZ < 1.0f;
        sSlot = -1;
        sSettle = 0;
        GunWheel_StartPointing();
        Audio_PlaySfx(NA_SE_SY_CURSOR);
    }
    if (sIsOpen) {
        GunWheel_Cancel();
        if (!CanEmote(play, player)) {
            sIsOpen = false;
        } else if (!CHECK_BTN_ALL(input->cur.button, BTN_L)) {
            sIsOpen = false;
            sSettle = SETTLE_FRAMES;
            if (sSlot >= 0) {
                Start(play, player, sSlot);
            }
        } else {
            GunWheel_Point(input, EMOTE_MAX, sIsStanding, &sSlot);
        }
        // Nothing else happens meanwhile, except that he can keep walking.
        input->press.button = 0;
        input->cur.button &= BTN_L;
        if (sIsStanding) {
            input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        }
    } else if (sSettle > 0) {
        s32 isLeft = (SQ(input->cur.stick_x) + SQ(input->cur.stick_y)) > SQ(20);

        sSettle--;
        if (!isLeft && (GunWheel_GetPush() < 0.25f)) {
            sSettle = 0;
        } else if (isLeft && sIsStanding) {
            input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        }
    }
    Math_StepToF(&sOpen, sIsOpen ? 1.0f : 0.0f, sIsOpen ? 0.25f : 0.34f);
    for (i = 0; i < EMOTE_MAX; i++) {
        Math_StepToF(&sGrow[i], ((i == sSlot) && (sOpen > 0.0f)) ? 1.0f : 0.0f, 0.34f);
    }
    if (sEmote >= 0) {
        UpdateEmote(play, player);
    }
}

void Emotes_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    f32 open = sOpen * sOpen * (3.0f - (2.0f * sOpen));
    s32 alpha = (s32)(255.0f * open);
    s32 i;
    s32 k;

    if (sOpen <= 0.0f) {
        return;
    }
    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 0, 0, 0, (s32)(70.0f * open));
    gDPFillRectangle(OVERLAY_DISP++, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    for (i = 0; i < EMOTE_MAX; i++) {
        s16 angle = (i * 0x10000) / EMOTE_MAX;
        f32 x = WHEEL_X + (Math_SinS(angle) * WHEEL_RADIUS * (0.7f + (0.3f * open)));
        f32 y = WHEEL_Y - (Math_CosS(angle) * WHEEL_RADIUS * (0.7f + (0.3f * open)));
        f32 radius = 19.0f + (4.0f * sGrow[i]);

        if (sGrow[i] > 0.0f) {
            GunWheel_FillDisc(play, x, y, radius + 2.0f, 120, 220, 255, (s32)(alpha * sGrow[i]));
        }
        GunWheel_FillDisc(play, x, y, radius, 18 + (s32)(10.0f * sGrow[i]), 20 + (s32)(30.0f * sGrow[i]),
                          30 + (s32)(40.0f * sGrow[i]), (alpha * 225) / 255);
    }
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    for (i = 0; i < EMOTE_MAX; i++) {
        s16 angle = (i * 0x10000) / EMOTE_MAX;
        s32 half = 13 + (s32)(3.0f * sGrow[i]);
        s32 step = (32 * 1024) / (half * 2);
        s32 x = WHEEL_X + (s32)(Math_SinS(angle) * WHEEL_RADIUS * (0.7f + (0.3f * open))) - half;
        s32 y = WHEEL_Y - (s32)(Math_CosS(angle) * WHEEL_RADIUS * (0.7f + (0.3f * open))) - half;

        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, alpha);
        OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, (void*)gEmoteIcons[i], 32, 32, x, y, half * 2, half * 2, step, step);
    }
    if (sSlot >= 0) {
        for (k = 1; k >= 0; k--) {
            gDPPipeSync(OVERLAY_DISP++);
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, k ? 0 : 215, k ? 0 : 240, k ? 0 : 255, alpha);
            OVERLAY_DISP = Gfx_DrawTexRectI8(OVERLAY_DISP, (void*)gEmoteNames[sSlot], 128, 16, WHEEL_X - 64 + k, WHEEL_Y - 8 + k,
                                             128, 16, 1 << 10, 1 << 10);
        }
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
