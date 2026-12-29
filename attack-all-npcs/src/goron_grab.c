#include "attack_all_npcs.h"
#include "vehicle_body.h"

// What a Goron does with an empty bottle and someone to fill it. Bombers lose their heads. Anyone else is lifted up by an
// arm and a leg, and pulled apart.
//
// Like during an execution, the player's own update function is paused, and so is the victim's.

extern PlayerAnimationHeader gPlayerAnim_pg_wait;
extern PlayerAnimationHeader gPlayerAnim_link_bottle_bug_miss;
extern PlayerAnimationHeader gPlayerAnim_link_bottle_fish_miss;
extern PlayerAnimationHeader gPlayerAnim_link_bottle_fish_in;
extern PlayerAnimationHeader gPlayerAnim_link_silver_carry;
extern PlayerAnimationHeader gPlayerAnim_link_silver_throw;

// These two belong to the player's own code.
void func_8082DC38(Player* player);
void Player_InitItemAction(PlayState* play, Player* player, PlayerItemAction itemAction);
void func_8085B384(Player* player, PlayState* play);

#define GRAB_REACH 72.0f
#define STAND_DISTANCE 38.0f
#define HOLD_HEIGHT 73.0f
#define HOLD_WIDTH 27.0f // How far each hand is from the middle once there are two halves

typedef enum { GRAB_NONE, GRAB_HALVES, GRAB_HEAD } GrabMode;

// Frames, at 20 a second
enum {
    REACH_END = 8,
    LIFT_END = 20,
    RIP = 35,
    FILL = 44,
    THROW = 56,
    THROW_END = 78,
};

// How he does it with a Bomber: caught with the swing of the bottle, held up in one hand, and then the other hand takes
// the head and throws it over his shoulder.
typedef struct {
    s16 caught;
    s16 up;     // Held up
    s16 lower;  // Comes down again
    s16 reach;  // The other hand is on the head
    s16 rip;
    s16 wind;   // Swings the head back
    s16 toss;   // Lets go of it
    s16 drop;   // Lets go of the body
    s16 end;
    s16 turn;   // The head is turned this far on the neck before it comes off
    f32 swingSpeed;
    s32 isLowSwing;
    Vec3f high; // To his right, up, and to the front
    Vec3f front;
    Vec3f show; // Where he holds the head after that
} HeadPlan;

static const HeadPlan sPlans[] = {
    // Up in the air, down to his face, rip
    { 6, 14, 26, 33, 43, 53, 59, 62, 76, 0, 1.4f, true, { -13.0f, 74.0f, 17.0f }, { -6.0f, 39.0f, 31.0f }, { 20.0f, 70.0f, 15.0f } },
    // Eye to eye, and all in one go over his shoulder
    { 5, 11, 21, 24, 31, 31, 38, 43, 56, 0, 1.0f, false, { -8.0f, 48.0f, 34.0f }, { -6.0f, 44.0f, 31.0f }, { 14.0f, 68.0f, 14.0f } },
};
static s32 sVersion; // Which of the two it is this time

enum { HAND_RIGHT, HAND_LEFT };

// The joints of a Bomber. Zero is his position.
#define BOMBER_JOINTS 21
#define BOMBER_LEFT_LEG 2
#define BOMBER_RIGHT_LEG 5
#define BOMBER_LEFT_ARM 9
#define BOMBER_RIGHT_ARM 12
#define BOMBER_HEAD_JOINT 17

static struct {
    GrabMode mode;
    Actor* victim;
    ActorFunc playerUpdate;
    s32 frame;
    s32 button;
    s32 isDead;
    s32 isReleased;
    s32 cannotTear; // In one piece until the end
    s16 yaw;
    s16 startYaw;
    s16 cameraSide;
    Vec3f standPos;
    Vec3f startPos;
    Vec3f floorPos; // In front of him
    BodyTurn body;  // The whole body, and later the legs
    BodyTurn upper;
    Vec3f bodyPos;
    Vec3f upperPos;
    Vec3f grip[2]; // Where he holds someone, seen from the body itself
    s32 hasGrip;
    Vec3f hand[2];
    Vec3f ripHand[2];
    f32 hold[2]; // 0 to 1, how much his hands follow what he holds
    s16 lean;    // Of his back, forward
    s16 turn;    // Of his shoulders, to his right
    s32 isTossed;

    Vec3f at;
    Vec3f eye;
} sGrab;

static Vec3s sSavedJoints[6];
static Vec3s sSavedUpper;
static Vec3s sVictimJoints[BOMBER_JOINTS]; // How he stood when he was grabbed
static s32 sIsPosed;

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

static f32 Part(s32 from, s32 to) {
    return Ease((f32)(sGrab.frame - from) / (to - from));
}

s32 Grab_IsActive(void) {
    return sGrab.mode != GRAB_NONE;
}

s32 Grab_IsVictim(Actor* actor) {
    return Grab_IsActive() && (sGrab.victim == actor);
}

void Grab_Reset(void) {
    sGrab.mode = GRAB_NONE;
    sGrab.victim = NULL;
    sIsPosed = false;
    Dismember_EndGrip();
}

// To his right, up, and to the front
static Vec3f Place(f32 right, f32 up, f32 front) {
    f32 sin = Math_SinS(sGrab.yaw);
    f32 cos = Math_CosS(sGrab.yaw);
    Vec3f pos = sGrab.standPos;

    pos.x += (front * sin) - (right * cos);
    pos.y += up;
    pos.z += (front * cos) + (right * sin);
    return pos;
}

static Vec3f Between(const Vec3f* a, const Vec3f* b, f32 k) {
    Vec3f pos;

    pos.x = a->x + ((b->x - a->x) * k);
    pos.y = a->y + ((b->y - a->y) * k);
    pos.z = a->z + ((b->z - a->z) * k);
    return pos;
}

static void PlayVoice(Player* player, u16 sfxId) {
    AudioSfx_PlaySfx(sfxId + player->ageProperties->voiceSfxIdOffset, &player->actor.projectedPos, 4,
                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

static void PlayAnim(PlayState* play, Player* player, PlayerAnimationHeader* anim, f32 speed, f32 blend) {
    PlayerAnimation_Change(play, &player->skelAnime, anim, speed, 0.0f, Animation_GetLastFrame(anim), ANIMMODE_ONCE, -blend);
}

static void SetHold(f32 hold) {
    sGrab.hold[HAND_RIGHT] = sGrab.hold[HAND_LEFT] = hold;
}

static s32 IsBloody(void) {
    return GetNpcData(sGrab.victim)->canBleed;
}

static SeveredPiece* GetUpperHalf(NpcData* data) {
    s32 i;

    for (i = 0; i < data->pieceCount; i++) {
        if (data->pieces[i].isHalf && data->pieces[i].isHeld) {
            return &data->pieces[i];
        }
    }
    return NULL;
}

static Vec3f OnBody(const Vec3f* pos, const BodyTurn* turn, const Vec3f* local) {
    Vec3f result = *local;

    BodyTurn_Apply(turn, &result);
    AddScaled(&result, pos, 1.0f);
    return result;
}

// Moves a body to where the hand is.
static void HangFrom(Vec3f* pos, const BodyTurn* turn, const Vec3f* local, const Vec3f* hand) {
    Vec3f offset = *local;

    BodyTurn_Apply(turn, &offset);
    *pos = *hand;
    AddScaled(pos, &offset, -1.0f);
}

static void MoveVictim(void) {
    Actor* victim = sGrab.victim;

    victim->world.pos = sGrab.bodyPos;
    victim->shape.yOffset = GetNpcData(victim)->saved.yOffset * Math_CosS(sGrab.body.spin);
    BodyTurn_ToRot(&sGrab.body, &victim->shape.rot);
    Dismember_TurnGrip(&sGrab.body);
}

static void FillBottle(PlayState* play, Player* player) {
    // The bottle may have moved to another button, or be filled with something else.
    if (IsBloody() && Blood_IsEnabled() && (GET_CUR_FORM_BTN_ITEM(sGrab.button) == ITEM_BOTTLE)) {
        Inventory_UpdateBottleItem(play, ITEM_OBABA_DRINK, sGrab.button);
        Actor_PlaySfx(&player->actor, NA_SE_IT_SCOOP_UP_WATER);
    }
}

// Lets go of both halves, or of someone who is still whole.
static void Release(PlayState* play, Player* player, f32 speed) {
    Actor* victim = sGrab.victim;
    NpcData* data = GetNpcData(victim);
    SeveredPiece* upper = GetUpperHalf(data);
    s16 yaw = sGrab.yaw;

    sGrab.isReleased = true;
    if ((victim->update == NULL) || (data->bomberDraw != NULL)) {
        return;
    }
    if (upper != NULL) {
        upper->isHeld = false;
        upper->yaw = yaw - 0x1400;
        upper->twist = sGrab.upper.twist;
        upper->spin = 0;
        upper->spinSpeed = 0x300;
        upper->twistSpeed = 0x500;
        upper->velocity.x = Math_SinS(upper->yaw) * speed;
        upper->velocity.y = speed * 0.3f;
        upper->velocity.z = Math_CosS(upper->yaw) * speed;
    }
    Reactions_DieAs(play, player, victim, DEATH_BLOWN_AWAY);
    data->timer = LEGS_STAND_FRAMES; // These don't stand anywhere.
    data->baseRot.y = yaw + 0x8000;
    data->fallAngle = (upper != NULL) ? 0x8000 : 0x4000;
    victim->world.rot.y = yaw + ((upper != NULL) ? 0x1400 : 0);
    victim->speed = speed;
    victim->velocity.y = speed * 0.3f;
    victim->shape.yOffset = data->saved.yOffset;
}

static void Finish(PlayState* play, Player* player) {
    Actor* victim = sGrab.victim;

    if ((victim != NULL) && (victim->update != NULL)) {
        NpcData* data = GetNpcData(victim);

        if (data->bomberDraw != NULL) {
            victim->world.pos.y = sGrab.floorPos.y;
            if (data->headSpinSpeed == 0) {
                data->headSpinSpeed = 0x800;
            }
        } else if (!sGrab.isReleased) {
            // Something came in between.
            if (!sGrab.isDead) {
                victim->world.pos = sGrab.floorPos;
            }
            Release(play, player, 3.0f);
        }
    }
    sGrab.mode = GRAB_NONE;
    sGrab.victim = NULL;
    Dismember_EndGrip();
    player->actor.update = sGrab.playerUpdate;
    player->actor.world.pos.y = sGrab.standPos.y;
    player->invincibilityTimer = -20;
    func_8085B384(player, play); // Stand idle
    ModCamera_End(play);
}

// Blood from both ends, for as long as there is any
static void Pour(PlayState* play, Player* player, Vec3f* pos, f32 strength) {
    if (!IsBloody()) {
        return;
    }
    Blood_SpawnDroplets(play, pos, 2 + (s32)(strength * 4.0f), 1.0f + strength, 1.0f + (strength * 3.0f));
    if ((sGrab.frame % 3) == 0) {
        Splatter_ChunksOf(sGrab.victim, pos, 1, 2.5f);
    }
    if ((sGrab.frame % 4) == 0) {
        Bloody_Splash(pos, 1, 1.0f);
    }
}

static void Tear(PlayState* play, Player* player) {
    Actor* victim = sGrab.victim;
    NpcData* data = GetNpcData(victim);
    Vec3f middle = Between(&sGrab.hand[HAND_RIGHT], &sGrab.hand[HAND_LEFT], 0.5f);

    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    PlayVoice(player, NA_SE_VO_LI_SWORD_L);
    Actor_RequestQuakeAndRumble(&player->actor, play, 6, 9);
    sGrab.ripHand[0] = sGrab.hand[0];
    sGrab.ripHand[1] = sGrab.hand[1];
    if (!Dismember_IsEnabled()) {
        sGrab.cannotTear = true;
    } else if (!Dismember_CanTearGrip()) {
        // Too small or too oddly built to have a waist
        Reactions_Gib(play, player, victim);
        sGrab.isDead = true;
        sGrab.isReleased = true;
        Bloody_Splash(&middle, 8, 1.2f);
        return;
    } else {
        data->severRequest = SEVER_HALF;
    }
    if (IsBloody()) {
        Vec3f above = middle;

        above.y += 4.0f;
        Blood_SpawnHit(play, &middle);
        Splatter_Spray(&middle, 60, 9.0f, 9.0f, 11.0f);
        Splatter_Jet(&above, sGrab.yaw + 0x4000, 26, 12.0f, 9.0f, 9.0f);
        Splatter_Jet(&above, sGrab.yaw - 0x4000, 26, 12.0f, 9.0f, 9.0f);
        Splatter_ChunksOf(sGrab.victim, &middle, 12, 6.0f);
        if (!sGrab.cannotTear) {
            Bloody_Splash(&middle, 9, 1.15f);
        }
    }
    sGrab.isDead = true;
    Reactions_CountDeath(play, player, victim);
    Reactions_AlarmLater(victim);
}

static void UpdateHalves(PlayState* play, Player* player) {
    Actor* victim = sGrab.victim;
    NpcData* data = GetNpcData(victim);
    s32 frame = sGrab.frame;
    f32 tremble = 0.0f;
    f32 stretch = Part(2, REACH_END + 4);
    s32 i;

    switch (frame) {
        case REACH_END:
            Actor_PlaySfx(&player->actor, NA_SE_PL_PULL_UP_ROCK);
            PlayVoice(player, NA_SE_VO_LI_PUSH);
            Reactions_CryHurt(victim);
            player->skelAnime.playSpeed = (80.0f - 28.0f) / (LIFT_END - REACH_END);
            break;
        case LIFT_END + 2:
        case RIP - 4:
            Reactions_CryHurt(victim);
            break;
        case LIFT_END + 5:
            PlayVoice(player, NA_SE_VO_LI_PUSH);
            break;
        case FILL:
            FillBottle(play, player);
            break;
        case THROW - 4:
            PlayAnim(play, player, &gPlayerAnim_link_silver_throw, 1.35f, 3.0f);
            PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            break;
        default:
            break;
    }

    if (frame <= RIP) {
        f32 lift = Part(REACH_END, LIFT_END);
        f32 strain = CLAMP((f32)(frame - LIFT_END) / (RIP - LIFT_END), 0.0f, 1.0f);
        Vec3f above;
        Vec3f middle;

        data->tilt = data->sway = 0;
        Math_StepToF(&data->kneel, 0.0f, 0.2f);
        Math_StepToF(&data->lift, 0.0f, 2.0f);
        // Upright and facing him at first. Then with the head to his right and the face up.
        sGrab.body.yaw = sGrab.yaw - 0x4000;
        sGrab.body.spin = (s16)(lift * 0x4000);
        sGrab.body.twist = (s16)(sGrab.yaw + 0x8000 - (s16)(lift * 0x5000));
        if (frame < REACH_END) {
            s16 rest = sGrab.startYaw - (s16)(sGrab.yaw + 0x8000);

            sGrab.body.twist += (s16)(rest * (1.0f - Part(0, 6)));
        }
        if (strain > 0.0f) {
            tremble = strain * strain;
            sGrab.body.spin += (s16)(Math_SinS(frame * 0x5A00) * tremble * 0x280);
            sGrab.body.twist += (s16)(Math_SinS(frame * 0x3700) * 0x700);
        }
        sGrab.bodyPos = Between(&sGrab.startPos, &sGrab.floorPos, Part(0, 6));
        if (sGrab.hasGrip) {
            Vec3f center = Between(&sGrab.grip[HAND_RIGHT], &sGrab.grip[HAND_LEFT], 0.5f);
            Vec3f low = sGrab.floorPos;

            low.y += center.y;
            // Up first, then over his head
            above = Place(0.0f, HOLD_HEIGHT + (Math_SinS(frame * 0x6400) * tremble * 1.6f), 5.0f);
            middle = Between(&low, &above, lift * lift);
            middle.y = low.y + ((above.y - low.y) * lift);
            HangFrom(&middle, &sGrab.body, &center, &middle);
            sGrab.bodyPos = Between(&sGrab.bodyPos, &middle, Part(REACH_END, REACH_END + 4));
        }
        MoveVictim();
        Dismember_SetGrip(stretch, 0.35f + (0.65f * strain));
        for (i = 0; i < 2; i++) {
            sGrab.hand[i] = OnBody(&sGrab.bodyPos, &sGrab.body, &sGrab.grip[i]);
        }
        if (strain > 0.0f) {
            // Everything that can give, gives.
            Vec3f apart = sGrab.hand[HAND_RIGHT];

            AddScaled(&apart, &sGrab.hand[HAND_LEFT], -1.0f);
            Normalize(&apart);
            AddScaled(&sGrab.hand[HAND_RIGHT], &apart, tremble * 2.0f);
            AddScaled(&sGrab.hand[HAND_LEFT], &apart, tremble * -2.0f);
        }
        SetHold(sGrab.hasGrip ? Part(1, REACH_END - 1) : 0.0f);
        if (IsBloody() && (strain > 0.55f) && ((frame % 2) == 0)) {
            // It starts to give way.
            middle = Between(&sGrab.hand[HAND_RIGHT], &sGrab.hand[HAND_LEFT], 0.5f);
            Blood_SpawnDroplets(play, &middle, 3, 2.0f, 2.0f);
            Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
        }
        if (frame == RIP) {
            Tear(play, player);
        }
        return;
    }

    if (!sGrab.isReleased) {
        SeveredPiece* upper = GetUpperHalf(data);
        f32 apart = Ease((f32)(frame - RIP) / 4.0f);
        f32 thrown = Part(THROW - 3, THROW + 1);
        f32 swing = (f32)(frame - RIP);
        // Both swing down and come to rest.
        f32 hang = Ease(swing / 7.0f) + (Math_SinS((s16)(swing * 0x1100)) * 0.22f * CLAMP(1.0f - (swing / 20.0f), 0.0f, 1.0f));

        for (i = 0; i < 2; i++) {
            f32 side = (i == HAND_RIGHT) ? 1.0f : -1.0f;
            Vec3f to = Place(side * HOLD_WIDTH, HOLD_HEIGHT - 6.0f - (thrown * 14.0f), 5.0f + (thrown * 26.0f));

            sGrab.hand[i] = Between(&sGrab.ripHand[i], &to, apart);
        }
        if (sGrab.cannotTear) {
            HangFrom(&sGrab.bodyPos, &sGrab.body, &sGrab.grip[HAND_LEFT], &sGrab.hand[HAND_LEFT]);
        } else {
            sGrab.body.spin = (s16)(s32)(0x4000 + (hang * 0x4000));
            HangFrom(&sGrab.bodyPos, &sGrab.body, &sGrab.grip[HAND_LEFT], &sGrab.hand[HAND_LEFT]);
        }
        MoveVictim();
        Dismember_SetGrip(1.0f, 0.0f);
        if (upper != NULL) {
            sGrab.upper.spin = (s16)(s32)(0x4000 - (hang * 0x4000));
            HangFrom(&sGrab.upperPos, &sGrab.upper, &sGrab.grip[HAND_RIGHT], &sGrab.hand[HAND_RIGHT]);
            upper->pos = sGrab.upperPos;
            upper->yaw = sGrab.upper.yaw;
            upper->spin = sGrab.upper.spin;
            upper->twist = sGrab.upper.twist;
            Pour(play, player, &upper->pos, 1.0f - Part(RIP, THROW));
            Pour(play, player, &upper->stumpPos, 1.0f - Part(RIP, THROW));
        }
        if (frame >= THROW) {
            Release(play, player, 9.0f);
        }
        return;
    }

    // Empty hands
    SetHold(MAX(sGrab.hold[HAND_RIGHT] - 0.25f, 0.0f));
    Dismember_SetGrip(sGrab.hold[HAND_RIGHT], 0.0f);
}

#define FLAIL_LEG 0x2600
#define FLAIL_LEG_REST -0x1000
#define FLAIL_LEG_OUT -0x700
#define FLAIL_KNEE 0x1C00
#define FLAIL_ARM 0x3400
#define FLAIL_ARM_REST -0x5000
#define FLAIL_ARM_OUT -0x2400
#define FLAIL_ELBOW -0xC00

#define HOLD_POINT (BOMBER_NECK * 0.6f) // Around his chest

static void TearHead(PlayState* play, Player* player, Vec3f* neck, s32 isTwisted) {
    Actor* victim = sGrab.victim;
    NpcData* data = GetNpcData(victim);

    Dismember_EndGrip();
    data->state = NPC_STATE_NORMAL; // From here on it's a decapitated Bomber like any other.
    data->defeated = true;
    victim->draw = data->originalDraw;
    Wanted_AddCrime(victim, true);
    Decapitate_Start(play, player, victim);
    data->headSpinSpeed = 0;
    data->headYaw = sGrab.yaw;
    data->headTwist = 0;
    sGrab.isDead = true;
    if (!isTwisted) {
        Reactions_AlarmLater(victim);
    }
}

// All four Bomber types have it directly after the actor.
static Vec3s* GetBomberJoints(Actor* actor) {
    return ((SkelAnime*)(actor + 1))->jointTable;
}

// Kicks and punches at the air. The last turn of a joint is around the axis from his left to his right, so that's the
// one that swings an arm or a leg: less is to the front. Knees bend with more, and elbows with less.
static void Flail(Actor* victim, f32 frame, f32 strength) {
    Vec3s* joints = GetBomberJoints(victim);
    s32 side;
    s32 i;

    if (joints == NULL) {
        return;
    }
    for (i = 1; i < BOMBER_JOINTS; i++) {
        joints[i] = sVictimJoints[i];
    }
    for (side = 0; side < 2; side++) {
        Vec3s* leg = &joints[side ? BOMBER_RIGHT_LEG : BOMBER_LEFT_LEG];
        Vec3s* arm = &joints[side ? BOMBER_RIGHT_ARM : BOMBER_LEFT_ARM];
        // Left and right take turns, but not exactly.
        s16 legPhase = (s16)(s32)(frame * 0x2900) + (side * 0x8000);
        s16 armPhase = (s16)(s32)(frame * 0x2300) + (side * 0x7000) + 0x2000;
        f32 uneven = 1.0f + (Math_SinS((s16)(s32)(frame * 0xB00) + (side * 0x5000)) * 0.3f);
        f32 out = side ? -1.0f : 1.0f;

        leg[0].z += (s16)(s32)(strength * uneven * ((Math_SinS(legPhase) * FLAIL_LEG) + FLAIL_LEG_REST));
        leg[0].y += (s16)(s32)(strength * out * FLAIL_LEG_OUT);
        leg[1].z += (s16)(s32)(strength * (Math_SinS(legPhase - 0x4000) + 1.0f) * FLAIL_KNEE);
        arm[0].z += (s16)(s32)(strength * uneven * ((Math_SinS(armPhase) * FLAIL_ARM) + FLAIL_ARM_REST));
        arm[0].y += (s16)(s32)(strength * out * ((Math_SinS(armPhase + 0x3000) * 0x900) + FLAIL_ARM_OUT));
        arm[1].z += (s16)(s32)(strength * (Math_SinS(armPhase - 0x4000) + 1.0f) * FLAIL_ELBOW);
    }
}

static void UpdateHead(PlayState* play, Player* player) {
    const HeadPlan* plan = &sPlans[sVersion];
    Actor* victim = sGrab.victim;
    NpcData* data = GetNpcData(victim);
    s32 frame = sGrab.frame;
    s32 tear = plan->turn ? (plan->reach + 6) : plan->rip; // When the head becomes a thing of its own
    f32 lift = Part(plan->caught, plan->up);
    f32 lower = Part(plan->lower, plan->reach);
    f32 strain = CLAMP((f32)(frame - plan->reach) / (plan->rip - plan->reach), 0.0f, 1.0f);
    f32 off = Part(plan->rip, plan->rip + 4);
    f32 wind = Part(plan->wind, plan->toss);
    f32 kick = (frame < plan->rip) ? CLAMP((f32)(frame - plan->caught) / 6.0f, 0.0f, 1.0f) : 0.0f;
    Vec3f grip;
    Vec3f to;
    Vec3f neck;
    Vec3f local = { 0.0f, HOLD_POINT, 0.0f };
    s16 facing;

    if (frame == plan->caught) {
        Actor_PlaySfx(&player->actor, NA_SE_PL_PULL_UP_ROCK);
        PlayAnim(play, player, &gPlayerAnim_link_bottle_fish_in, 43.0f / (plan->up - plan->caught + 3), 3.0f);
        Actor_RequestQuakeAndRumble(&player->actor, play, 2, 4);
        Reactions_CryHurt(victim);
    }
    if (frame == plan->up) {
        PlayVoice(player, NA_SE_VO_LI_PUSH);
    }
    // Held high, he looks up. Otherwise he looks him in the eye.
    if (frame == (plan->isLowSwing ? plan->lower : (plan->caught + 3))) {
        PlayAnim(play, player, &gPlayerAnim_pg_wait, 1.0f, 7.0f);
    }
    if ((frame == plan->up + 4) || (frame == plan->reach) || (frame == plan->rip - 4)) {
        if (!sGrab.isDead) {
            Reactions_CryHurt(victim);
        }
    }
    if (frame == plan->reach + 1) {
        PlayVoice(player, NA_SE_VO_LI_PUSH);
    }
    if (frame == plan->rip + 6) {
        FillBottle(play, player);
    }
    if (frame == plan->wind + 2) {
        PlayVoice(player, NA_SE_VO_LI_SWORD_N);
    }

    // His back and shoulders go along with it.
    {
        f32 pull = strain * strain * (1.0f - off);
        f32 follow = Part(plan->toss, plan->toss + 3) * (1.0f - Part(plan->toss + 4, plan->end - 2));

        sGrab.lean = (s16)((pull * 0x700) - (off * (1.0f - follow) * 0x380 * (1.0f - Part(plan->toss, plan->end - 2))) -
                           (follow * 0x300));
        sGrab.turn = (s16)(((off * 0x600) + (wind * 0xC00)) * (1.0f - Part(plan->toss + 2, plan->end - 2)));
    }

    // The body: caught from the floor, held up, then in front of his face
    if (!sGrab.isReleased) {
        Vec3f high = Place(plan->high.x, plan->high.y, plan->high.z);
        Vec3f front = Place(plan->front.x, plan->front.y, plan->front.z);
        f32 swing;

        grip = Between(&sGrab.startPos, &sGrab.floorPos, Part(plan->caught - 3, plan->caught + 1));
        grip.y += HOLD_POINT;
        // Outward first, and then up
        to = Between(&grip, &high, lift * lift);
        to.y = grip.y + ((high.y - grip.y) * lift);
        // A little too high, and back
        to.y += Math_SinS((s16)(CLAMP((frame - plan->up) / 6.0f, 0.0f, 1.0f) * 0x8000)) * 3.0f;
        grip = Between(&to, &front, lower);
        grip.y += Math_SinS(frame * 0x6400) * strain * (1.0f - off) * 1.0f;
        grip.y -= off * 7.0f;
        if (!plan->turn) {
            // The body is pulled the other way.
            grip.y -= strain * strain * 2.5f;
        }
        // Dangles behind on the way up, and swings out
        swing = Math_SinS((s16)((frame - plan->caught) * 0x1300)) * CLAMP(1.0f - ((frame - plan->caught) / 16.0f), 0.0f, 1.0f);
        if (frame < plan->caught) {
            swing = 0.0f;
        }
        // Faces him, or the camera while he is held up for everyone to see
        facing = sGrab.yaw + 0x8000;
        sGrab.body.yaw = sGrab.yaw - 0x4000;
        sGrab.body.spin = (s16)(swing * 0x1100) + (s16)(Math_SinS(frame * 0x2C00) * kick * 0x200) +
                          (s16)(Math_SinS(frame * 0x5200) * strain * (1.0f - off) * 0x280);
        sGrab.body.twist = facing + (s16)((s16)(sGrab.startYaw - facing) * (1.0f - Part(plan->caught - 2, plan->up))) +
                           (s16)(Math_SinS(frame * 0x1A00) * kick * 0x500);
        sGrab.body.twist += (s16)(sGrab.cameraSide * (plan->isLowSwing ? 0x5400 : 0x2C00) * lift * (1.0f - (lower * 0.15f)));
        HangFrom(&sGrab.bodyPos, &sGrab.body, &local, &grip);
        sGrab.hand[HAND_LEFT] = grip;
        sGrab.hold[HAND_LEFT] = Part(plan->caught - 3, plan->caught);
        if (data->bomberDraw == NULL) {
            MoveVictim();
            Dismember_SetGrip(0.0f, 0.0f);
        } else {
            victim->world.pos = sGrab.bodyPos;
            BodyTurn_ToRot(&sGrab.body, &victim->shape.rot);
            data->timer = 0; // Doesn't fall over yet
        }
        // Wilder once there's a hand on his head. After that only a few twitches are left.
        Flail(victim, frame, (frame < plan->rip) ? (kick * (0.8f + (strain * 0.2f)))
                                                 : (0.45f * SQ(1.0f - CLAMP((frame - plan->rip) / 9.0f, 0.0f, 1.0f))));
        local.y = BOMBER_NECK;
        neck = OnBody(&sGrab.bodyPos, &sGrab.body, &local);
    } else {
        sGrab.hold[HAND_LEFT] = MAX(sGrab.hold[HAND_LEFT] - 0.2f, 0.0f);
        // The body drops, and then falls over by itself.
        victim->velocity.y -= 1.5f;
        victim->world.pos.y = MAX(victim->world.pos.y + victim->velocity.y, sGrab.floorPos.y);
        neck = data->neckPos;
    }

    if (frame == tear) {
        TearHead(play, player, &neck, plan->turn);
    }
    if (frame == plan->rip) {
        Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
        PlayVoice(player, NA_SE_VO_LI_SWORD_L);
        Actor_RequestQuakeAndRumble(&player->actor, play, 5, 7);
        Blood_SpawnHit(play, &neck);
        Splatter_Spray(&neck, 45, 7.0f, 15.0f, 10.0f);
        Splatter_ChunksOf(sGrab.victim, &neck, 7, 6.0f);
        Bloody_Splash(&neck, 7, 1.05f);
        if (plan->turn) {
            Reactions_AlarmLater(victim);
        }
    }

    // The head: on the neck, up in his hand, and over his shoulder
    if (!sGrab.isTossed) {
        Vec3f show = Place(plan->show.x, plan->show.y, plan->show.z);
        Vec3f over = Place(17.0f, 72.0f, -9.0f);
        Vec3f held = Between(&neck, &show, off);

        held = Between(&held, &over, wind * wind);
        held.y += Math_SinS((s16)(wind * 0x8000)) * 7.0f;
        if (frame < plan->rip) {
            held.y += strain * strain * 1.5f * (data->bomberDraw != NULL);
        }
        if ((data->bomberDraw != NULL) && data->headReady) {
            if (plan->turn && (frame <= plan->rip)) {
                // Two jerks, and then all the way around
                f32 turned = (0.12f * Part(tear, tear + 2)) + (0.2f * Part(tear + 5, tear + 7)) +
                             (0.68f * Part(plan->rip - 4, plan->rip));

                data->headTwist = (s16)(s32)(turned * -57000.0f);
                if ((frame == tear + 1) || (frame == tear + 6) || (frame == plan->rip - 3)) {
                    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
                    Blood_SpawnDroplets(play, &neck, 8, 3.0f, 3.0f);
                }
            }
            data->headOffset.x = held.x - data->severedNeckPos.x;
            data->headOffset.y = held.y - data->severedNeckPos.y;
            data->headOffset.z = held.z - data->severedNeckPos.z;
            data->headSpin = (s16)(Math_SinS(frame * 0xE00) * 0x500 * off) - (s16)(wind * 0x2000);
            if (frame > plan->rip) {
                Pour(play, player, &held, 1.0f - (0.7f * Part(plan->rip, plan->toss)));
            }
        }
        sGrab.hand[HAND_RIGHT] = held;
        sGrab.hand[HAND_RIGHT].y += BOMBER_HEAD - 1.0f;
        sGrab.hold[HAND_RIGHT] = Part(plan->lower, plan->reach);
        if (frame >= plan->toss) {
            sGrab.isTossed = true;
            data->headYaw = sGrab.yaw;
            data->headSpinSpeed = -0x1400;
            data->headVelocity.x = Math_SinS(sGrab.yaw) * -7.0f;
            data->headVelocity.y = 6.5f;
            data->headVelocity.z = Math_CosS(sGrab.yaw) * -7.0f;
        }
    } else {
        // The hand follows through.
        Vec3f after = Place(24.0f, 70.0f, -16.0f);

        sGrab.hand[HAND_RIGHT] = Between(&sGrab.hand[HAND_RIGHT], &after, 0.4f);
        sGrab.hold[HAND_RIGHT] = 1.0f - Part(plan->toss + 2, plan->toss + 10);
    }
    if ((frame > plan->rip) && data->headReady && ((frame % 2) == 0)) {
        f32 beat = 0.7f + (0.3f * Math_SinS(frame * 0x1C00));

        Blood_SpawnDroplets(play, &data->neckPos, 5, 1.6f, 11.0f * beat * (1.0f - (0.6f * Part(plan->rip, plan->end))));
    }
    if (frame == plan->drop) {
        sGrab.isReleased = true;
        victim->velocity.y = 0.0f;
    }
}

static void UpdateCamera(PlayState* play) {
    s16 yaw = sGrab.yaw + (sGrab.cameraSide * (0x1C00 + (sGrab.frame * 0x40)));
    f32 up = (sGrab.mode == GRAB_HALVES) ? Part(REACH_END, LIFT_END) : Part(sPlans[sVersion].caught, sPlans[sVersion].up);
    f32 dist = 135.0f + (up * 35.0f) - (Part(LIFT_END, RIP) * 14.0f);
    Vec3f at = Place(0.0f, 38.0f + (up * 18.0f), 12.0f);
    Vec3f eye = at;
    f32 k;

    eye.x += Math_SinS(yaw) * dist;
    eye.y += 10.0f - (up * 14.0f);
    eye.z += Math_CosS(yaw) * dist;
    if (sGrab.frame <= 1) {
        Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

        sGrab.at = camera->at;
        sGrab.eye = camera->eye;
    }
    k = 0.2f + (0.2f * Ease(sGrab.frame / 14.0f));
    sGrab.at = Between(&sGrab.at, &at, k);
    sGrab.eye = Between(&sGrab.eye, &eye, k);
    ModCamera_Set(play, &sGrab.at, &sGrab.eye, 52.0f);
}

static void Grab_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    Vec3f grips[2];
    s32 i;

    if (!Grab_IsActive() || (sGrab.victim->update == NULL) || (play->csCtx.state != CS_STATE_IDLE) ||
        (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        if (Grab_IsActive()) {
            Finish(play, player);
        } else {
            thisx->update = sGrab.playerUpdate;
        }
        return;
    }

    // Before anything moves again: where his hands belong, as it was drawn
    if ((sGrab.mode == GRAB_HALVES) && !sGrab.isReleased && Dismember_GetGrip(grips)) {
        for (i = 0; i < 2; i++) {
            s32 isUpper = (i == HAND_RIGHT) && (GetUpperHalf(GetNpcData(sGrab.victim)) != NULL);
            const Vec3f* pos = isUpper ? &sGrab.upperPos : &sGrab.bodyPos;

            if (isUpper && !Dismember_IsUpperDrawn()) {
                // Just torn off. It starts out exactly where it was.
                Vec3f waist = GetUpperHalf(GetNpcData(sGrab.victim))->pos;

                sGrab.upper = sGrab.body;
                sGrab.upperPos = waist;
            }
            AddScaled(&grips[i], pos, -1.0f);
            BodyTurn_Undo(isUpper ? &sGrab.upper : &sGrab.body, &grips[i]);
            sGrab.grip[i] = grips[i];
        }
        sGrab.hasGrip = true;
    }

    sGrab.frame++;
    PlayerAnimation_Update(play, &player->skelAnime);
    Math_ScaledStepToS(&thisx->shape.rot.y, sGrab.yaw, 0x2000);
    thisx->world.rot.y = thisx->shape.rot.y;
    player->yaw = thisx->shape.rot.y;

    if (sGrab.mode == GRAB_HALVES) {
        UpdateHalves(play, player);
    } else {
        UpdateHead(play, player);
    }
    Actor_SetFocus(thisx, 40.0f);
    UpdateCamera(play);
    if (sGrab.frame >= ((sGrab.mode == GRAB_HALVES) ? THROW_END : sPlans[sVersion].end)) {
        Finish(play, player);
    }
}

// Both arms reach for what he holds. The rest of him does what the animation says.
void Grab_BeforePlayerDraw(Player* player) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_GORON];
    Vec3s* joints = player->skelAnime.jointTable;
    f32 sinYaw = Math_SinS(player->actor.shape.rot.y);
    f32 cosYaw = Math_CosS(player->actor.shape.rot.y);
    Frame rootFrame;
    Frame upper;
    Vec3f root;
    s32 i;

    sIsPosed = false;
    if (!Grab_IsActive() || (joints == NULL) || ((sGrab.hold[HAND_RIGHT] < 0.01f) && (sGrab.hold[HAND_LEFT] < 0.01f) && (sGrab.lean == 0) && (sGrab.turn == 0))) {
        return;
    }
    sIsPosed = true;
    for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
        sSavedJoints[i] = joints[JOINT_LEFT_SHOULDER + i];
    }
    sSavedUpper = joints[JOINT_UPPER];
    joints[JOINT_UPPER].x += sGrab.turn;
    joints[JOINT_UPPER].z += sGrab.lean;
    root.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    root.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    root.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &rootFrame);
    GetJointFrame(&rootFrame, &joints[JOINT_UPPER], &upper);

    for (i = 0; i < 2; i++) {
        s32 arm = (i == HAND_RIGHT) ? JOINT_RIGHT_SHOULDER : JOINT_LEFT_SHOULDER;
        f32 side = (i == HAND_RIGHT) ? -1.0f : 1.0f;
        Vec3f shoulder = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f offset = sGrab.hand[i];
        Vec3f to;
        Vec3f pole;
        Vec3s posed[2];
        Frame first;
        Frame second;

        AddScaled(&offset, &player->actor.world.pos, -1.0f);
        to.x = (offset.x * cosYaw) - (offset.z * sinYaw);
        to.y = offset.y;
        to.z = (offset.x * sinYaw) + (offset.z * cosYaw);
        // Elbows out, and a little to the back
        pole.x = side;
        pole.y = -0.35f;
        pole.z = -0.35f;
        Bend(&shoulder, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
        SetJoint(&posed[0], &upper, &first);
        SetJoint(&posed[1], &first, &second);
        BlendJoint(&joints[arm], &posed[0], sGrab.hold[i]);
        BlendJoint(&joints[arm + 1], &posed[1], sGrab.hold[i]);
        posed[0].x = posed[0].y = posed[0].z = 0;
        BlendJoint(&joints[arm + 2], &posed[0], sGrab.hold[i]);
    }
}

void Grab_AfterPlayerDraw(Player* player) {
    s32 i;

    if (sIsPosed) {
        sIsPosed = false;
        player->skelAnime.jointTable[JOINT_UPPER] = sSavedUpper;
        for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
            player->skelAnime.jointTable[JOINT_LEFT_SHOULDER + i] = sSavedJoints[i];
        }
    }
}

static Actor* FindVictim(PlayState* play, Player* player) {
    Actor* nearest = NULL;
    f32 nearestDist = GRAB_REACH;
    s32 category;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            CollisionPoly* poly;
            Vec3f from;
            Vec3f to;
            Vec3f hit;
            s32 bgId;

            if ((actor->draw == NULL) || !(actor->flags & ACTOR_FLAG_INSIDE_CULLING_VOLUME) || !IsAttackable(actor, player) ||
                !Reactions_IsLiving(actor) || (actor->xzDistToPlayer >= nearestDist) ||
                (fabsf(actor->playerHeightRel) > 25.0f) ||
                (ABS_ALT((s16)(actor->yawTowardsPlayer + 0x8000 - player->actor.shape.rot.y)) > 0x3000)) {
                continue;
            }
            // Not through a wall or a counter
            from = player->actor.world.pos;
            to = actor->world.pos;
            from.y += 25.0f;
            to.y += 25.0f;
            if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
                continue;
            }
            nearest = actor;
            nearestDist = actor->xzDistToPlayer;
        }
    }
    return nearest;
}

static void Start(PlayState* play, Player* player, Actor* victim, s32 button) {
    NpcData* data = GetNpcData(victim);
    CollisionPoly* poly;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    f32 floorY;
    s32 bgId;

    bzero(&sGrab, sizeof(sGrab));
    sGrab.mode = Decapitate_IsBomber(victim) && Dismember_IsEnabled() ? GRAB_HEAD : GRAB_HALVES;
    sGrab.victim = victim;
    sGrab.button = button;
    sGrab.playerUpdate = player->actor.update;
    sGrab.yaw = victim->yawTowardsPlayer + 0x8000;
    sGrab.startYaw = victim->shape.rot.y;
    sGrab.standPos = player->actor.world.pos;
    sGrab.startPos = sGrab.bodyPos = victim->world.pos;
    sGrab.floorPos = Place(0.0f, 0.0f, STAND_DISTANCE);
    to = sGrab.floorPos;
    to.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to);
    if (fabsf(floorY - sGrab.standPos.y) < 20.0f) {
        sGrab.floorPos.y = floorY;
    }

    // Film from the side with the most room.
    from = Place(0.0f, 45.0f, 0.0f);
    sGrab.cameraSide = (Rand_ZeroOne() < 0.5f) ? 1 : -1;
    to.x = from.x + (Math_SinS(sGrab.yaw + (sGrab.cameraSide * 0x2400)) * 160.0f);
    to.y = from.y;
    to.z = from.z + (Math_CosS(sGrab.yaw + (sGrab.cameraSide * 0x2400)) * 160.0f);
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
        sGrab.cameraSide = -sGrab.cameraSide;
    }

    data->state = NPC_STATE_EXECUTED;
    DetachNpcFromPlayer(player, victim);
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Ends a punch
    Player_InitItemAction(play, player, PLAYER_IA_NONE);
    player->heldItemId = ITEM_FE;
    Player_SetModelGroup(player, PLAYER_MODELGROUP_DEFAULT);
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.update = Grab_PlayerUpdate;
    if (sGrab.mode == GRAB_HEAD) {
        Vec3s* joints = GetBomberJoints(victim);
        s32 i;

#ifdef GRAB_VERSION
        sVersion = GRAB_VERSION;
#else
        sVersion = Rand_ZeroOne() < 0.5f;
#endif
        for (i = 0; (i < BOMBER_JOINTS) && (joints != NULL); i++) {
            sVictimJoints[i] = joints[i];
        }
        // The same swing as with the bottle, but with an empty hand
        PlayAnim(play, player, sPlans[sVersion].isLowSwing ? &gPlayerAnim_link_bottle_fish_miss : &gPlayerAnim_link_bottle_bug_miss,
                 sPlans[sVersion].swingSpeed, 2.0f);
    } else {
        // Crouches with his arms out until frame 28, and then lifts.
        PlayAnim(play, player, &gPlayerAnim_link_silver_carry, 28.0f / REACH_END, 3.0f);
    }
    Dismember_StartGrip(victim, sGrab.yaw - 0x4000);
    ModCamera_Start(play);
    Reactions_Shout(victim);
}

void Grab_PreUpdate(PlayState* play) {
    static const u16 sButtons[] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);
    s32 i;

    if ((player == NULL) || (player->transformation != PLAYER_FORM_GORON) || !CanBeKilled() || !IsPlayerReady(play, player)) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sButtons); i++) {
        s32 button = EQUIP_SLOT_C_LEFT + i;
        Actor* victim;

        if (!CHECK_BTN_ALL(input->press.button, sButtons[i]) || (GET_CUR_FORM_BTN_ITEM(button) != ITEM_BOTTLE)) {
            continue;
        }
        victim = FindVictim(play, player);
        // Without anyone around, or with someone who can't be held, the bottle works like it always did.
        if ((victim != NULL) && Reactions_TakeOver(play, victim, NULL)) {
            input->press.button &= ~sButtons[i];
            Start(play, player, victim, button);
        }
        return;
    }
}
