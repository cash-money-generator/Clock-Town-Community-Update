#include "base.h"
#include "vehicle_body.h"

// What a Zora does with someone who is down on their knees: kicked up high, caught in the air, turned over, and then
// both come down head first while they spin around.
//
// Like during an execution, the player's own update function is paused, and so is the victim's.

extern PlayerAnimationHeader gPlayerAnim_pz_attackC;
extern PlayerAnimationHeader gPlayerAnim_pz_wait;
extern PlayerAnimationHeader gPlayerAnim_link_normal_jump;
extern PlayerAnimationHeader gPlayerAnim_link_normal_landing;

// These two belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);

// Frames, at 20 a second
enum {
    KICK = 3,
    JUMP = 4,
    CATCH = 11,
    TURNED = 15, // Upside down, at the highest point
    IMPACT = 22,
    TOPPLE = 25, // Stands on their head until then
    LANDING = 30,
    DOWN = 32,
    END = 35,
};

// The other one: a roundhouse kick against the head, standing on one leg
enum {
    ROUND_SWING = 4,
    ROUND_KICK = 6,
    ROUND_DOWN = 11, // The foot is back on the floor
    ROUND_END = 15,
};

// The ones with the blades on his arms. He crosses them, is suddenly on the other side, and only then they fall apart.
enum {
    FINS_DASH = 7,
    FINS_CROSS_DASH = 11, // Back again, for the ones that go twice
    FINS_BLINKS = 6,      // The first of those that go everywhere, and then every other frame
    FINS_LAST_BLINK = 14,
};

typedef enum { STYLE_DROP, STYLE_ROUNDHOUSE, STYLE_PASS, STYLE_CROSS, STYLE_BLINKS, STYLE_MAX } Style;

#define IS_FINS(style) ((style) >= STYLE_PASS)

#define STAND_DISTANCE 30.0f
#define STRIKE_DISTANCE 100.0f
#define TURNS 2 // On the way down
#define MIDDLE 30.0f // Of a Zora, from his feet
#define HEAD 60.0f
#define HIGHEST 340.0f
#define LOWEST 55.0f
#define AWAY 46.0f // How far from them he lands

enum { HAND_RIGHT, HAND_LEFT };

static struct {
    Actor* victim;
    Style style;
    f32 kickHeight; // Of his ankle when it hits
    ActorFunc playerUpdate;
    s32 frame;
    s32 hitStop;
    s32 isReleased;
    s16 yaw;
    s16 startYaw;
    s16 cameraSide;
    f32 height;   // Of the middle of both, at the highest point
    f32 bodyHeight;
    f32 gap;      // Between the two
    f32 hold;     // 0 to 1, how much his arms are around them
    f32 kneel;
    Vec3f fromPos;  // Where he hit them
    Vec3f startPos; // Of the victim, when they are caught
    Vec3f standPos;
    Vec3f floorPos; // Below the victim
    Vec3f landPos;
    Vec3f middle;
    BodyTurn turn;
    s32 cutFrame; // When they fall apart
    f32 reach;    // How far away he starts and ends
    f32 low;      // 0 to 1, how much he crouches with his arms crossed
    f32 wide;     // The same with both arms stretched out
    Vec3f at;
    Vec3f eye;
} sDrop;

static Vec3s sSavedJoints[6];
static s32 sIsPosed;

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

static f32 Line(s32 from, s32 to) {
    return CLAMP((f32)(sDrop.frame - from) / (to - from), 0.0f, 1.0f);
}

// Faster and faster, but less than half a turn per frame, or it would look like the other way around
static f32 Spin(f32 x) {
    return x * (0.5f + (0.5f * x));
}

static f32 Part(s32 from, s32 to) {
    return Ease(Line(from, to));
}

static Vec3f Between(const Vec3f* a, const Vec3f* b, f32 k) {
    Vec3f pos;

    pos.x = a->x + ((b->x - a->x) * k);
    pos.y = a->y + ((b->y - a->y) * k);
    pos.z = a->z + ((b->z - a->z) * k);
    return pos;
}

s32 Izuna_IsActive(void) {
    return sDrop.victim != NULL;
}

s32 Izuna_IsVictim(Actor* actor) {
    return (actor != NULL) && (sDrop.victim == actor);
}

void Izuna_Reset(void) {
    sDrop.victim = NULL;
    sIsPosed = false;
}

static void PlayVoice(Player* player, u16 sfxId) {
    AudioSfx_PlaySfx(sfxId + player->ageProperties->voiceSfxIdOffset, &player->actor.projectedPos, 4,
                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

static void PlayAnim(PlayState* play, Player* player, PlayerAnimationHeader* anim, f32 speed, f32 blend) {
    PlayerAnimation_Change(play, &player->skelAnime, anim, speed, 0.0f, Animation_GetLastFrame(anim), ANIMMODE_ONCE,
                           -blend);
}

// Where someone's feet are, if this point of his body has to be in the middle
static void PutBody(Vec3f* pos, const BodyTurn* turn, f32 up, f32 front) {
    Vec3f offset = { 0.0f, 0.0f, 0.0f };

    offset.y = up;
    offset.z = front;
    BodyTurn_Apply(turn, &offset);
    *pos = sDrop.middle;
    AddScaled(pos, &offset, -1.0f);
}

static void MoveVictim(const Vec3f* pos, const BodyTurn* turn) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);

    victim->world.pos = *pos;
    BodyTurn_ToRot(turn, &victim->shape.rot);
    victim->shape.yOffset = data->saved.yOffset * Math_CosS(turn->spin);
    if (victim->scale.y > 0.0001f) {
        victim->shape.yOffset -= (sDrop.bodyHeight * KNEEL_DEPTH * data->kneel) / victim->scale.y;
    }
}

// From here on it's a body like any other.
static void Release(PlayState* play, Player* player) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);

    if (sDrop.isReleased) {
        return;
    }
    sDrop.isReleased = true;
    if (victim->update == NULL) {
        return;
    }
    if (sDrop.frame >= TOPPLE) {
        // Almost flat on the face already
        Reactions_DieAs(play, player, victim, DEATH_FALL_FORWARD);
        data->timer = 14;
        data->fallAngle = 0x3800;
        data->fallSpeed = 0x300;
        victim->world.pos.y = sDrop.floorPos.y;
    } else {
        Reactions_DieAs(play, player, victim, DEATH_BLOWN_AWAY);
        victim->speed = 2.0f;
        victim->velocity.y = 1.0f;
    }
    data->baseRot.y = sDrop.yaw;
    data->kneel = 0.0f;
    victim->shape.yOffset = data->saved.yOffset;
}

// A neck that breaks: a stick that snaps, much deeper than usual, a nut that is crushed, and falling bones. The game keeps the
// pointers.
static void PlayCrunch(Vec3f* projectedPos) {
    static f32 sSnapPitch;
    static f32 sCrushPitch;
    static f32 sBonesPitch;

    sSnapPitch = 0.62f + (Rand_ZeroOne() * 0.08f);
    sCrushPitch = 0.58f + (Rand_ZeroOne() * 0.08f);
    sBonesPitch = 0.80f + (Rand_ZeroOne() * 0.10f);
    AudioSfx_PlaySfx(NA_SE_IT_WOODSTICK_BROKEN, projectedPos, 4, &sSnapPitch, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    AudioSfx_PlaySfx(NA_SE_EV_NUTS_BROKEN, projectedPos, 4, &sCrushPitch, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    AudioSfx_PlaySfx(NA_SE_EN_STALKID_DEAD, projectedPos, 4, &sBonesPitch, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

#define ROUND_FREEZE 8

static void KickHead(PlayState* play, Player* player) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);
    Vec3f head = victim->world.pos;
    Vec3f zero = { 0.0f, 0.0f, 0.0f };

    head.y = player->actor.world.pos.y + sDrop.kickHeight + 2.0f;
    EffectSsHitmark_SpawnCustomScale(play, 0, 340, &head);
    EffectSsBlast_SpawnWhiteCustomScale(play, &head, &zero, &zero, 45, 90, 6);
    Actor_PlaySfx(victim, NA_SE_IT_HAMMER_HIT);
    PlayCrunch(&victim->projectedPos);
    Rumble_Request(0.0f, 255, 20, 150);
    ModCamera_Shake(play, 9, 5, 350, ROUND_FREEZE + 9);
    if (data->canBleed) {
        Blood_SpawnHit(play, &head);
        Splatter_Spray(&head, 50, 13.0f, 8.0f, 11.0f);
        Splatter_ChunksOf(victim, &head, 6, 8.0f);
        Bloody_Splash(&head, 5, 1.0f);
    }
    sDrop.isReleased = true;
    Reactions_DieAs(play, player, victim, DEATH_BLOWN_AWAY);
    FreezeFrames_OnBigHit(play, victim, ROUND_FREEZE);
    data->kneel = 0.0f;
    // A little to the side that the foot goes to, but not into the camera
    victim->world.rot.y = sDrop.yaw + (sDrop.cameraSide > 0 ? 0x0800 : 0x1800);
    victim->speed = 11.0f;
    victim->velocity.y = 6.5f;
    victim->freezeTimer = 4;
    if (Dismember_IsEnabled()) {
        data->severRequest = SEVER_HEAD;
    }
    sDrop.hitStop = 1;
}

static void UpdateRoundhouse(PlayState* play, Player* player) {
    // Only the pose turns around. The camera and everything else would turn along with the actor itself.
    player->actor.shape.rot.y = player->actor.world.rot.y = player->yaw = sDrop.yaw;
    player->actor.world.pos = Between(&sDrop.fromPos, &sDrop.standPos, Part(0, ROUND_SWING));
    if (sDrop.frame == ROUND_SWING) {
        Actor_PlaySfx(&player->actor, NA_SE_IT_ZORA_KICK_SWING);
        PlayVoice(player, NA_SE_VO_LI_SWORD_L);
    } else if (sDrop.frame == ROUND_KICK) {
        KickHead(play, player);
    } else if (sDrop.frame == ROUND_DOWN) {
        Player_PlaySfx(player, NA_SE_PL_WALK_GROUND + player->floorSfxOffset);
    }
    Actor_SetFocus(&player->actor, 40.0f);
}

// Angles are in radians, seen from above: 0 is towards the victim, and more is to his left.
typedef struct {
    f32 frame;
    f32 hips;
    f32 shoulders;
    f32 lean;   // Away from the leg he kicks with
    f32 height; // Of his waist
    f32 foot;   // Direction of that leg
    f32 reach;  // How far the foot is away from him
    f32 up;     // How high it is, compared to the head he kicks
    f32 left[3]; // His fists, seen from his waist: up, to the front, to his left
    f32 right[3];
} KickKey;

#define KICK_VALUES ((sizeof(KickKey) / sizeof(f32)) - 1)

// clang-format off
static const KickKey sRoundhouse[] = {
    //      hips   shoulders lean   height foot   reach  up       left fist               right fist
    { 0.0f,  -0.2f, -0.4f,  0.00f, 33.5f, -2.5f,  9.0f, 0.00f, { 16.0f, 11.0f, 3.0f }, { 15.0f,  9.0f,  -3.0f } },
    { 2.0f,  -0.6f, -1.0f, -0.10f, 31.5f, -2.6f, 14.0f, 0.03f, { 17.0f, 12.0f, 1.0f }, { 14.0f,  7.0f,  -6.0f } },
    { 4.0f,   0.5f,  0.0f,  0.15f, 34.0f, -1.6f, 13.0f, 0.62f, { 17.0f, 11.0f, 3.0f }, { 14.0f,  6.0f,  -8.0f } },
    { 5.0f,   1.0f,  0.4f,  0.32f, 35.0f, -0.9f, 21.0f, 0.88f, { 17.0f, 10.0f, 4.0f }, {  8.0f,  1.0f, -12.0f } },
    { 6.0f,   1.4f,  0.8f,  0.46f, 35.5f,  0.0f, 27.0f, 1.00f, { 17.0f, 10.0f, 4.0f }, {  3.0f, -7.0f, -11.0f } },
    { 7.0f,   1.9f,  1.5f,  0.46f, 35.5f,  0.7f, 27.0f, 1.00f, { 16.0f, 10.0f, 4.0f }, {  2.0f, -9.0f, -11.0f } },
    { 8.0f,   2.7f,  2.4f,  0.36f, 35.0f,  1.6f, 24.0f, 0.82f, { 16.0f, 10.0f, 4.0f }, {  4.0f, -5.0f, -12.0f } },
    { 9.0f,   3.6f,  3.4f,  0.20f, 34.0f,  2.5f, 19.0f, 0.50f, { 16.0f, 10.0f, 4.0f }, {  9.0f,  2.0f, -11.0f } },
    { 10.0f,  4.6f,  4.5f,  0.08f, 33.0f,  3.2f, 14.0f, 0.20f, { 16.0f, 11.0f, 3.0f }, { 13.0f,  7.0f,  -7.0f } },
    { 11.0f,  5.4f,  5.3f,  0.00f, 32.5f,  3.6f, 12.0f, 0.00f, { 16.0f, 11.0f, 3.0f }, { 15.0f,  9.0f,  -4.0f } },
    { 13.0f,  6.1f,  5.9f,  0.00f, 33.5f,  3.7f, 10.0f, 0.00f, { 16.0f, 11.0f, 3.0f }, { 15.0f,  9.0f,  -3.0f } },
    { 99.0f,  6.1f,  5.9f,  0.00f, 33.5f,  3.7f, 10.0f, 0.00f, { 16.0f, 11.0f, 3.0f }, { 15.0f,  9.0f,  -3.0f } },
};
// clang-format on

static Vec3f Towards(f32 angle, f32 up) {
    Vec3f dir;

    dir.x = Math_SinF(angle);
    dir.y = up;
    dir.z = Math_CosF(angle);
    Normalize(&dir);
    return dir;
}

// He stands on his left leg and turns around on it, with his back almost straight up, while the other one swings all the
// way from behind him to the head.
static void PoseRoundhouse(Vec3s* joints) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    f32 part = Part(0, 2) * (1.0f - Part(ROUND_DOWN + 1, ROUND_END));
    const KickKey* key = sRoundhouse;
    KickKey now;
    Vec3s posed;
    Frame waist;
    Frame upper;
    Frame first;
    Frame second;
    Frame end;
    Vec3f root;
    Vec3f pole;
    Vec3f from;
    Vec3f to;
    Vec3f dir;
    f32 raised;
    f32 look;
    f32 k;
    s32 i;

    while (sDrop.frame >= key[1].frame) {
        key++;
    }
    k = (sDrop.frame - key->frame) / (key[1].frame - key->frame);
    for (i = 0; i <= (s32)KICK_VALUES; i++) {
        ((f32*)&now)[i] = ((const f32*)key)[i] + ((((const f32*)&key[1])[i] - ((const f32*)key)[i]) * k);
    }
    raised = CLAMP(now.up * 1.6f, 0.0f, 1.0f);

    // Over the foot that he stands on, and a little to the other side of the leg in the air
    root = Towards(now.foot, 0.0f);
    root.x *= -8.0f * now.lean;
    root.z *= -8.0f * now.lean;
    root.y = now.height;

    // The hip of the leg in the air goes up.
    waist.z = Towards(now.hips + 1.5708f, -0.35f * raised);
    waist.x = Towards(now.foot, 0.0f);
    waist.x.x *= Math_SinF(now.lean * 0.4f);
    waist.x.z *= Math_SinF(now.lean * 0.4f);
    waist.x.y = -Math_CosF(now.lean * 0.4f);
    MakeSquare(&waist.x, &waist.z);
    waist.y = Cross(&waist.z, &waist.x);
    upper.x = Towards(now.foot, 0.0f);
    upper.x.x *= -Math_SinF(now.lean);
    upper.x.z *= -Math_SinF(now.lean);
    upper.x.y = Math_CosF(now.lean);
    upper.z = Towards(now.shoulders + 1.5708f, 0.0f);
    MakeSquare(&upper.z, &upper.x);
    upper.y = Cross(&upper.z, &upper.x);

    joints[JOINT_ROOT_POS].x += (s16)(((root.x * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].x) * part);
    joints[JOINT_ROOT_POS].y += (s16)(((root.y * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].y) * part);
    joints[JOINT_ROOT_POS].z += (s16)(((root.z * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].z) * part);
    posed.x = posed.y = posed.z = 0;
    BlendJoint(&joints[JOINT_ROOT], &posed, part);
    BlendJoint(&joints[JOINT_LOWER], &posed, part);
    SetJoint(&posed, &sWorld, &waist);
    BlendJoint(&joints[JOINT_WAIST], &posed, part);
    SetJoint(&posed, &sWorld, &upper);
    BlendJoint(&joints[JOINT_UPPER], &posed, part);

    // His eyes stay on them for as long as his neck can do that.
    look = now.shoulders;
    look = (look > 3.1416f) ? MIN(look + 1.2f, 6.2832f) : MAX(look - 1.2f, 0.0f);
    if (now.shoulders < 0.0f) {
        look = MIN(now.shoulders + 1.2f, 0.0f);
    }
    end.x = Towards(look, -0.05f);
    end.y.x = end.y.z = 0.0f;
    end.y.y = -1.0f;
    MakeSquare(&end.y, &end.x);
    end.z = Cross(&end.x, &end.y);
    SetJoint(&posed, &upper, &end);
    BlendJoint(&joints[JOINT_HEAD], &posed, part);

    for (i = -1; i <= 1; i += 2) {
        f32 side = i;
        s32 arm = (i > 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i > 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        const f32* fist = (i > 0) ? now.left : now.right;

        from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        to = Offset(&root, &upper, fist[0], fist[1], fist[2]);
        pole = upper.z; // Elbows out and down
        pole.x *= side * 0.7f;
        pole.z *= side * 0.7f;
        pole.y = -0.8f;
        Bend(&from, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
        SetJoint(&posed, &upper, &first);
        BlendJoint(&joints[arm], &posed, part);
        SetJoint(&posed, &first, &second);
        BlendJoint(&joints[arm + 1], &posed, part);

        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        if (i > 0) {
            // The foot he turns on, with the toes ahead of the rest
            end.x = Towards(now.hips + (0.6f * raised), 0.0f);
            end.y.x = end.y.z = 0.0f;
            end.y.y = -1.0f;
            to.x = 1.5f - (end.x.x * 2.0f);
            to.y = shape->sole;
            to.z = 1.0f - (end.x.z * 2.0f);
            pole = Towards(now.hips + 0.3f, 0.3f);
        } else {
            Vec3f ahead = Towards(now.foot + 1.5708f, 0.0f); // Where it is going

            dir = Towards(now.foot, 0.0f);
            to = root;
            AddScaled(&to, &dir, now.reach);
            to.y = shape->sole + ((sDrop.kickHeight - shape->sole) * now.up);
            // The knee goes first, and the top of the foot is what hits.
            pole = Towards(now.hips, 0.2f);
            AddScaled(&pole, &pole, -raised);
            AddScaled(&pole, &ahead, raised);
            pole.y += 0.35f;
            dir = to;
            AddScaled(&dir, &from, -1.0f);
            Normalize(&dir);
            end.x = Towards(now.hips, 0.0f);
            AddScaled(&end.x, &end.x, -raised);
            AddScaled(&end.x, &dir, raised);
            Normalize(&end.x);
            end.y.x = -ahead.x * raised;
            end.y.y = raised - 1.0f;
            end.y.z = -ahead.z * raised;
        }
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        Bend(&from, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&posed, &waist, &first);
        BlendJoint(&joints[leg], &posed, part);
        SetJoint(&posed, &first, &second);
        BlendJoint(&joints[leg + 1], &posed, part);
        SetJoint(&posed, &second, &end);
        BlendJoint(&joints[leg + 2], &posed, part);
    }
}

// Where he is, seen from the victim. Zero is where he came from.
static Vec3f GetSpot(s16 angle, f32 dist) {
    Vec3f pos = sDrop.floorPos;

    pos.x -= Math_SinS(sDrop.yaw + angle) * dist;
    pos.z -= Math_CosS(sDrop.yaw + angle) * dist;
    return pos;
}

static void SlashAt(const Vec3f* from, f32 fromUp, const Vec3f* to, f32 toUp, f32 width) {
    Vec3f a = *from;
    Vec3f b = *to;

    a.y += fromUp;
    b.y += toUp;
    Army_AddSlash(&a, &b, width);
}

// So fast that only the light on his blades can be seen
static void Dash(PlayState* play, Player* player, const Vec3f* to, s16 yaw) {
    Vec3f from = player->actor.world.pos;
    CollisionPoly* poly;
    Vec3f pos = *to;
    f32 floorY;

    pos.y += 25.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
    pos.y = (fabsf(floorY - sDrop.floorPos.y) < 25.0f) ? floorY : sDrop.floorPos.y;
    player->actor.world.pos = sDrop.landPos = pos;
    player->actor.shape.rot.y = player->actor.world.rot.y = player->yaw = yaw;
    SlashAt(&from, 30.0f, &pos, 30.0f, 2.2f);
    SlashAt(&from, 20.0f, &pos, 18.0f, 0.8f);
    SlashAt(&from, 41.0f, &pos, 39.0f, 0.8f);
    func_800BBFB0(play, &from, 14.0f, 3, 140, 50, true);
    Actor_PlaySfx(&player->actor, NA_SE_IT_SWORD_SWING_HARD);
}

static void CutApart(PlayState* play, Player* player) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);
    f32 height = sDrop.bodyHeight * (1.0f - (KNEEL_DEPTH * data->kneel));
    s16 side = player->actor.shape.rot.y + 0x4000;
    Vec3f left = victim->world.pos;
    Vec3f right = victim->world.pos;
    Vec3f middle = victim->world.pos;

    left.x -= Math_SinS(side) * 42.0f;
    left.z -= Math_CosS(side) * 42.0f;
    right.x += Math_SinS(side) * 42.0f;
    right.z += Math_CosS(side) * 42.0f;
    middle.y += height * 0.6f;
    if (sDrop.style == STYLE_PASS) {
        SlashAt(&left, height * 0.7f, &right, height * 0.45f, 2.6f);
    } else {
        SlashAt(&left, height * 1.1f, &right, height * 0.1f, 2.6f);
        SlashAt(&left, height * 0.1f, &right, height * 1.1f, 2.6f);
        if (sDrop.style == STYLE_BLINKS) {
            SlashAt(&left, height * 0.6f, &right, height * 0.6f, 2.6f);
        }
    }
    Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE_HARD);
    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    Actor_RequestQuakeAndRumble(&player->actor, play, 6, 8);
    if (data->canBleed) {
        Blood_SpawnHit(play, &middle);
        Splatter_Spray(&middle, 60, 12.0f, 8.0f, 12.0f);
        Splatter_Pool(play, &sDrop.floorPos, 30.0f);
    }
    sDrop.isReleased = true;
    Reactions_DieAs(play, player, victim, DEATH_FALL_BACK);
    if (Dismember_IsEnabled()) {
        data->severRequest = (sDrop.style == STYLE_PASS) ? SEVER_HALF : SEVER_ALL;
    }
}

static void UpdateFins(PlayState* play, Player* player) {
    // Seen from the victim: where he appears, one after the other
    static const s16 sAngles[] = { 0x5400, -0x5C00, 0x1800, -0x2400, (s16)0x8000 };
    static const f32 sParts[] = { 0.6f, 0.75f, 0.6f, 0.8f, 1.0f };
    s32 frame = sDrop.frame;
    s32 lastDash = (sDrop.style == STYLE_PASS)    ? FINS_DASH
                   : (sDrop.style == STYLE_CROSS) ? FINS_CROSS_DASH
                                                  : FINS_LAST_BLINK;
    Vec3f to;

    if (frame < 4) {
        player->actor.world.pos = Between(&sDrop.fromPos, &sDrop.standPos, Part(0, 3));
    }
    if (sDrop.style == STYLE_BLINKS) {
        s32 blink = (frame - FINS_BLINKS) / 2;

        if ((frame >= FINS_BLINKS) && (frame <= FINS_LAST_BLINK) && (((frame - FINS_BLINKS) % 2) == 0)) {
            to = GetSpot(sAngles[blink], sDrop.reach * sParts[blink]);
            // Towards the victim, except for the last time
            Dash(play, player, &to, (blink == 4) ? sDrop.yaw : (s16)(sDrop.yaw + sAngles[blink]));
        }
    } else if (sDrop.style == STYLE_CROSS) {
        if (frame == FINS_DASH) {
            to = GetSpot(0x8000 - 0x1400, sDrop.reach);
            Dash(play, player, &to, sDrop.yaw - 0x1400);
        } else if (frame == (FINS_DASH + 1)) {
            player->actor.shape.rot.y = player->yaw = sDrop.yaw - 0x1400 + 0x7000;
        } else if (frame == FINS_CROSS_DASH) {
            to = GetSpot(0x1400, sDrop.reach);
            Dash(play, player, &to, sDrop.yaw + 0x8000 + 0x1400);
        }
    } else if (frame == FINS_DASH) {
        to = GetSpot(0x8000, sDrop.reach);
        Dash(play, player, &to, sDrop.yaw);
    }
    if (frame == lastDash) {
        PlayVoice(player, NA_SE_VO_LI_SWORD_L);
    }
    if (frame == sDrop.cutFrame) {
        CutApart(play, player);
    }
    sDrop.low = Part(0, 4) * ((frame < lastDash) ? 1.0f : 0.0f);
    sDrop.wide = (frame < lastDash) ? 0.0f : (1.0f - Part(sDrop.cutFrame + 1, sDrop.cutFrame + 6));
    Actor_SetFocus(&player->actor, 40.0f);
}

// From the side, without following him
static void UpdateStillCamera(PlayState* play) {
    f32 dist = (sDrop.style == STYLE_ROUNDHOUSE) ? 125.0f : 175.0f;
    s16 yaw = sDrop.yaw + (sDrop.cameraSide * 0x3400);
    Vec3f at = sDrop.floorPos;
    Vec3f eye;

    at.y += 28.0f;
    eye = at;
    eye.x += Math_SinS(yaw) * dist;
    eye.y += 22.0f;
    eye.z += Math_CosS(yaw) * dist;
    if (sDrop.frame <= 1) {
        Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

        sDrop.at = camera->at;
        sDrop.eye = camera->eye;
    }
    sDrop.at = Between(&sDrop.at, &at, 0.5f);
    sDrop.eye = Between(&sDrop.eye, &eye, 0.5f);
    ModCamera_Set(play, &sDrop.at, &sDrop.eye, 50.0f);
}

// Deep down with his arms crossed in front of him, or both stretched out behind the ones he just went through
static void PoseFins(Vec3s* joints) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    f32 part = MAX(sDrop.low, sDrop.wide);
    s32 isWide = sDrop.wide > 0.0f;
    f32 lean = isWide ? 0.45f : 0.75f;
    Vec3f hip = { 0.0f, 21.0f, -3.0f };
    Vec3s posed;
    Frame waist;
    Frame upper;
    Frame first;
    Frame second;
    Vec3f root;
    s32 i;

    if ((sDrop.victim == NULL) || !IS_FINS(sDrop.style) || (part < 0.01f)) {
        return;
    }
    waist.x.x = 0.0f;
    waist.x.y = -Math_CosF(lean * 0.4f);
    waist.x.z = -Math_SinF(lean * 0.4f);
    waist.z = sWorld.x;
    waist.y = Cross(&waist.z, &waist.x);
    upper.x.x = 0.0f;
    upper.x.y = Math_CosF(lean);
    upper.x.z = Math_SinF(lean);
    upper.z = sWorld.x;
    upper.y = Cross(&upper.z, &upper.x);
    root = Offset(&hip, &waist, -(shape->lower + shape->thigh.x), -shape->thigh.y, 0.0f);

    joints[JOINT_ROOT_POS].x += (s16)(((root.x * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].x) * part);
    joints[JOINT_ROOT_POS].y += (s16)(((root.y * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].y) * part);
    joints[JOINT_ROOT_POS].z += (s16)(((root.z * 100.0f / shape->rootScale) - joints[JOINT_ROOT_POS].z) * part);
    posed.x = posed.y = posed.z = 0;
    BlendJoint(&joints[JOINT_ROOT], &posed, part);
    BlendJoint(&joints[JOINT_LOWER], &posed, part);
    SetJoint(&posed, &sWorld, &waist);
    BlendJoint(&joints[JOINT_WAIST], &posed, part);
    SetJoint(&posed, &sWorld, &upper);
    BlendJoint(&joints[JOINT_UPPER], &posed, part);

    for (i = -1; i <= 1; i += 2) {
        f32 side = i;
        s32 arm = (i > 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i > 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        Vec3f from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to = from;
        Vec3f pole = { 0.0f, -0.6f, 0.4f };

        if (isWide) {
            to.x += side * 21.0f;
            to.y += (side * 7.0f) - 2.0f;
            to.z -= side * 7.0f;
            pole.z = -0.5f;
        } else {
            // Each hand in front of the other shoulder
            to.x = side * -7.0f;
            to.y -= 3.0f + side;
            to.z += 12.0f + (side * 1.5f);
            pole.x = side * 0.9f;
        }
        Bend(&from, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
        SetJoint(&posed, &upper, &first);
        BlendJoint(&joints[arm], &posed, part);
        SetJoint(&posed, &first, &second);
        BlendJoint(&joints[arm + 1], &posed, part);

        // One foot far in front of the other
        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        to.x = side * 7.0f;
        to.y = shape->sole + ((i > 0) ? 0.0f : 1.5f);
        to.z = (i > 0) ? 10.0f : -17.0f;
        pole.x = side * 0.3f;
        pole.y = 0.3f;
        pole.z = 1.0f;
        Bend(&from, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&posed, &waist, &first);
        BlendJoint(&joints[leg], &posed, part);
        SetJoint(&posed, &first, &second);
        BlendJoint(&joints[leg + 1], &posed, part);
    }
}

void Izuna_Pose(Vec3s* joints) {
    if (sDrop.victim == NULL) {
        return;
    }
    if (sDrop.style == STYLE_ROUNDHOUSE) {
        PoseRoundhouse(joints);
    } else {
        PoseFins(joints);
    }
}

static void Finish(PlayState* play, Player* player) {
    if (sDrop.style != STYLE_DROP) {
        if (!sDrop.isReleased && (sDrop.victim->update != NULL)) {
            Reactions_DieAs(play, player, sDrop.victim, DEATH_FALL_BACK); // Something came in between.
        }
        sDrop.victim = NULL;
        player->actor.update = sDrop.playerUpdate;
        player->actor.prevPos = player->actor.world.pos;
        player->actor.world.rot.y = player->yaw = player->actor.shape.rot.y;
        ModCamera_End(play);
        player->invincibilityTimer = -10;
        func_8085B384(player, play); // Stand idle
        return;
    }

    if (sDrop.frame < IMPACT) {
        sDrop.landPos = sDrop.standPos; // Something came in between.
    }
    Release(play, player);
    sDrop.victim = NULL;
    player->actor.update = sDrop.playerUpdate;
    player->actor.world.pos = player->actor.prevPos = sDrop.landPos;
    player->actor.shape.rot.x = player->actor.shape.rot.z = 0;
    player->actor.shape.rot.y = player->actor.world.rot.y = player->yaw = sDrop.yaw + ((sDrop.frame < IMPACT) ? 0 : 0x8000);
    player->invincibilityTimer = -20;
    func_8085B384(player, play); // Stand idle
    ModCamera_End(play);
}

static void Impact(PlayState* play, Player* player) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);
    Vec3f head = sDrop.floorPos;

    head.y += 6.0f;
    Actor_PlaySfx(victim, NA_SE_IT_HAMMER_HIT);
    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    Actor_RequestQuakeAndRumble(&player->actor, play, 12, 12);
    ModCamera_Shake(play, 15, 7, 420, 18);
    if (!Destruction_Slam(play, &sDrop.floorPos, 62.0f)) {
        Vec3f zero = { 0.0f, 0.0f, 0.0f };

        EffectSsBlast_SpawnWhiteCustomScale(play, &head, &zero, &zero, 80, 150, 8);
    }
    Actor_SpawnFloorDustRing(play, &player->actor, &sDrop.floorPos, 40.0f, 12, 8.0f, 420, 80, true);
    if (data->canBleed) {
        Blood_SpawnHit(play, &head);
        Splatter_Spray(&head, 60, 14.0f, 9.0f, 11.0f);
        Splatter_ChunksOf(victim, &head, 12, 8.0f);
        Splatter_Pool(play, &sDrop.floorPos, 32.0f);
        Bloody_Splash(&head, 7, 1.1f);
    }
    if (Dismember_IsEnabled()) {
        data->severRequest = SEVER_HEAD;
    }
    sDrop.hitStop = 3;
}

static void UpdateVictim(PlayState* play, NpcData* data) {
    BodyTurn turn = sDrop.turn;
    Vec3f pos;

    if (sDrop.isReleased) {
        return;
    }
    data->tilt = data->sway = 0;
    data->lift = 0.0f;
    if (sDrop.frame < CATCH) {
        // Up in the air, while they turn their back to him
        f32 up = Line(KICK, CATCH);

        data->kneel = sDrop.kneel * (1.0f - Part(KICK, KICK + 4));
        pos = sDrop.floorPos;
        pos.y += (sDrop.height - (sDrop.bodyHeight * 0.5f)) * (1.0f - SQ(1.0f - up));
        turn.yaw = sDrop.yaw;
        turn.spin = (s16)(Math_SinS((s16)(up * 0x8000)) * 0x1200);
        turn.twist = sDrop.startYaw + (s16)((s16)(sDrop.yaw - sDrop.startYaw) * Part(KICK, CATCH - 1));
        // To where they are held
        sDrop.startPos = pos;
        MoveVictim(&pos, &turn);
        return;
    }
    data->kneel = 0.0f;
    if (sDrop.frame > IMPACT) {
        // Alone on their head, and slowly over
        f32 lean = SQ(Line(TOPPLE, DOWN));
        s16 shiver = (s16)(Math_SinS(sDrop.frame * 0x5A00) * 0x300 * (1.0f - lean));
        Vec3f offset = { 0.0f, 0.0f, 0.0f };

        turn.yaw = sDrop.yaw;
        turn.spin = 0x8000 - (s16)(lean * 0x3800) + shiver;
        turn.twist = sDrop.yaw;
        offset.y = sDrop.bodyHeight;
        BodyTurn_Apply(&turn, &offset);
        pos = sDrop.floorPos;
        AddScaled(&pos, &offset, -1.0f);
        MoveVictim(&pos, &turn);
        return;
    }
    // Right in front of him, with the head a little further down than his
    PutBody(&pos, &turn, MIDDLE - (HEAD + 4.0f - sDrop.bodyHeight), -sDrop.gap);
    pos = Between(&sDrop.startPos, &pos, Part(CATCH - 1, CATCH + 3));
    MoveVictim(&pos, &turn);
}

static void UpdatePlayer(PlayState* play, Player* player) {
    s32 frame = sDrop.frame;
    Vec3f* pos = &player->actor.world.pos;
    Vec3f high = sDrop.floorPos;

    high.y += sDrop.height;
    sDrop.turn.yaw = sDrop.turn.twist = sDrop.yaw;
    sDrop.turn.spin = 0;

    if (frame <= JUMP) {
        *pos = Between(&sDrop.fromPos, &sDrop.standPos, Part(0, 4));
        sDrop.middle = *pos;
        sDrop.middle.y += MIDDLE;
    } else if (frame <= IMPACT) {
        Vec3f from = sDrop.standPos;
        f32 up = Line(JUMP, CATCH);
        f32 down = Line(TURNED, IMPACT);
        f32 middle;

        from.y += MIDDLE;
        sDrop.middle = Between(&from, &high, up);
        sDrop.middle.y = from.y + ((high.y - from.y) * (1.0f - SQ(1.0f - up)));
        // He stays behind them at first. In the end the head of the victim is where they stood.
        middle = sDrop.gap * (1.0f - Part(CATCH, TURNED) - Part(TURNED, IMPACT));
        sDrop.middle.x -= Math_SinS(sDrop.yaw) * middle * up;
        sDrop.middle.z -= Math_CosS(sDrop.yaw) * middle * up;
        // Hangs there for a moment
        sDrop.middle.y += Math_SinS((s16)(Line(CATCH, TURNED) * 0x7FFF)) * 7.0f;
        sDrop.middle.y += (sDrop.floorPos.y + (HEAD + 4.0f - MIDDLE) - high.y) * down * (0.35f + (0.65f * down));
        sDrop.turn.spin = (s16)(s32)(Part(CATCH, TURNED) * 0x8000);
        sDrop.turn.twist += (s16)(s32)(Spin(Line(CATCH + 2, IMPACT)) * (TURNS * 0x10000));
        PutBody(pos, &sDrop.turn, MIDDLE, 0.0f);
    } else {
        // Off again, over backwards, and with half a turn so that he can see what he did
        Vec3f from = sDrop.floorPos;
        Vec3f to = sDrop.landPos;
        f32 k = Line(IMPACT, LANDING);

        from.x += Math_SinS(sDrop.yaw) * sDrop.gap;
        from.z += Math_CosS(sDrop.yaw) * sDrop.gap;
        from.y += HEAD + 4.0f - MIDDLE;
        to.y += MIDDLE;
        sDrop.middle = Between(&from, &to, k);
        sDrop.middle.y += Math_SinS((s16)(k * 0x7FFF)) * 34.0f;
        sDrop.turn.spin = (s16)(s32)(0x8000 + (Ease(k * 1.08f) * 0x8000));
        sDrop.turn.twist += (s16)(s32)(Part(IMPACT + 2, LANDING - 2) * 0x8000);
        PutBody(pos, &sDrop.turn, MIDDLE, 0.0f);
    }
    BodyTurn_ToRot(&sDrop.turn, &player->actor.shape.rot);
    player->actor.world.rot.y = player->yaw = sDrop.turn.twist;
    sDrop.hold = Part(CATCH - 3, CATCH + 1) * (1.0f - Part(IMPACT, IMPACT + 3));
}

static void UpdateCamera(PlayState* play) {
    s16 yaw = sDrop.yaw + (sDrop.cameraSide * (0x3A00 + (sDrop.frame * 0x90)));
    f32 fall = Part(TURNED, IMPACT);
    // Far enough away to see how high they are
    f32 far = 35.0f + (MAX(sDrop.height - 100.0f, 0.0f) * 0.35f);
    f32 dist = 135.0f + (Part(KICK, CATCH) * far) - (fall * (far + 5.0f));
    Vec3f at = sDrop.middle;
    Vec3f eye;
    f32 k;

    at.x = sDrop.floorPos.x + ((at.x - sDrop.floorPos.x) * 0.5f);
    at.z = sDrop.floorPos.z + ((at.z - sDrop.floorPos.z) * 0.5f);
    at.y = MAX(at.y, sDrop.floorPos.y + 24.0f);
    eye = at;
    eye.x += Math_SinS(yaw) * dist;
    eye.z += Math_CosS(yaw) * dist;
    // Stays low, so that they come down past it
    eye.y = sDrop.floorPos.y + 34.0f + ((at.y - sDrop.floorPos.y) * 0.35f);
    if (sDrop.frame <= 1) {
        Camera* camera = Play_GetCamera(play, CAM_ID_MAIN);

        sDrop.at = camera->at;
        sDrop.eye = camera->eye;
    }
    k = 0.35f + (0.35f * Ease(sDrop.frame / 8.0f));
    sDrop.at = Between(&sDrop.at, &at, k);
    sDrop.eye = Between(&sDrop.eye, &eye, k * 0.8f);
    ModCamera_Set(play, &sDrop.at, &sDrop.eye, 55.0f);
}

static void Izuna_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;

    if ((sDrop.victim == NULL) || (sDrop.victim->update == NULL) || (play->csCtx.state != CS_STATE_IDLE) ||
        (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        if (sDrop.victim != NULL) {
            Finish(play, player);
        } else {
            thisx->update = sDrop.playerUpdate;
        }
        return;
    }
    if (sDrop.hitStop > 0) {
        sDrop.hitStop--;
        if (sDrop.style == STYLE_DROP) {
            UpdateCamera(play);
        }
        return;
    }
    sDrop.frame++;
    PlayerAnimation_Update(play, &player->skelAnime);
    if (IS_FINS(sDrop.style)) {
        UpdateFins(play, player);
        UpdateStillCamera(play);
        if (sDrop.frame >= (sDrop.cutFrame + 9)) {
            Finish(play, player);
        }
        return;
    }
    if (sDrop.style == STYLE_ROUNDHOUSE) {
        UpdateRoundhouse(play, player);
        UpdateStillCamera(play);
        if (sDrop.frame >= ROUND_END) {
            Finish(play, player);
        }
        return;
    }

    switch (sDrop.frame) {
        case KICK:
            Actor_PlaySfx(sDrop.victim, NA_SE_IT_HAMMER_HIT);
            Actor_RequestQuakeAndRumble(thisx, play, 3, 5);
            Reactions_CryHurt(sDrop.victim);
            if (GetNpcData(sDrop.victim)->canBleed) {
                Vec3f chest;

                Reactions_GetChestPos(sDrop.victim, &chest);
                Blood_SpawnHit(play, &chest);
            }
            sDrop.hitStop = 1;
            break;
        case JUMP:
            PlayAnim(play, player, &gPlayerAnim_link_normal_jump, 1.5f, 2.0f);
            PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            Actor_PlaySfx(thisx, NA_SE_PL_SKIP);
            break;
        case CATCH:
            Actor_PlaySfx(thisx, NA_SE_PL_CATCH_BOOMERANG);
            break;
        case TURNED:
            PlayVoice(player, NA_SE_VO_LI_SWORD_L);
            Reactions_CryHurt(sDrop.victim);
            break;
        case IMPACT:
            break;
        case LANDING:
            PlayAnim(play, player, &gPlayerAnim_link_normal_landing, 2.0f, 2.0f);
            Player_PlaySfx(player, NA_SE_PL_LAND_GROUND + player->floorSfxOffset);
            break;
        case LANDING + 3:
            PlayAnim(play, player, &gPlayerAnim_pz_wait, 1.0f, 5.0f);
            break;
        default:
            break;
    }
    if ((sDrop.frame > CATCH) && (sDrop.frame < LANDING) && ((sDrop.frame % 2) == 0)) {
        Actor_PlaySfx(thisx, NA_SE_IT_SWORD_SWING_HARD); // The air around them
    }

    UpdatePlayer(play, player);
    UpdateVictim(play, GetNpcData(sDrop.victim));
    if (sDrop.frame == IMPACT) {
        Impact(play, player);
    } else if (sDrop.frame == DOWN) {
        Release(play, player);
    }
    Actor_SetFocus(thisx, 40.0f);
    UpdateCamera(play);
    if (sDrop.frame >= END) {
        Finish(play, player);
    }
}

// Both arms around them. The rest of him does what the animation says.
void Izuna_BeforePlayerDraw(Player* player) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    Vec3s* joints = player->skelAnime.jointTable;
    Frame rootFrame;
    Frame upper;
    Vec3f root;
    s32 i;

    sIsPosed = false;
    if ((sDrop.victim == NULL) || (joints == NULL) || (sDrop.hold < 0.01f)) {
        return;
    }
    sIsPosed = true;
    for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
        sSavedJoints[i] = joints[JOINT_LEFT_SHOULDER + i];
    }
    root.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    root.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    root.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &rootFrame);
    GetJointFrame(&rootFrame, &joints[JOINT_UPPER], &upper);

    for (i = 0; i < 2; i++) {
        s32 arm = (i == HAND_RIGHT) ? JOINT_RIGHT_SHOULDER : JOINT_LEFT_SHOULDER;
        f32 side = (i == HAND_RIGHT) ? -1.0f : 1.0f;
        Vec3f shoulder = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to;
        Vec3f pole;
        Vec3s posed[2];
        Frame first;
        Frame second;

        // One hand over the other, in front of their chest
        to.x = side * -2.0f;
        to.y = 36.0f + (side * 2.5f);
        to.z = sDrop.gap + 7.0f;
        pole.x = side;
        pole.y = -0.2f;
        pole.z = 0.1f;
        Bend(&shoulder, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
        SetJoint(&posed[0], &upper, &first);
        SetJoint(&posed[1], &first, &second);
        BlendJoint(&joints[arm], &posed[0], sDrop.hold);
        BlendJoint(&joints[arm + 1], &posed[1], sDrop.hold);
        posed[0].x = posed[0].y = posed[0].z = 0;
        BlendJoint(&joints[arm + 2], &posed[0], sDrop.hold);
    }
}

void Izuna_AfterPlayerDraw(Player* player) {
    s32 i;

    if (sIsPosed) {
        sIsPosed = false;
        for (i = 0; i < ARRAY_COUNT(sSavedJoints); i++) {
            player->skelAnime.jointTable[JOINT_LEFT_SHOULDER + i] = sSavedJoints[i];
        }
    }
}

static Vec3f Ahead(const Vec3f* from, s16 yaw, f32 dist, f32 up) {
    Vec3f pos = *from;

    pos.x += Math_SinS(yaw) * dist;
    pos.y += up;
    pos.z += Math_CosS(yaw) * dist;
    return pos;
}

static s32 IsFree(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit) {
    CollisionPoly* poly;
    s32 bgId;

    return !BgCheck_EntityLineTest1(&play->colCtx, from, to, hit, &poly, true, true, true, true, &bgId);
}

static s32 CanLandAt(PlayState* play, f32 dist) {
    Vec3f from = Ahead(&sDrop.floorPos, sDrop.yaw, 0.0f, 25.0f);
    Vec3f to = Ahead(&sDrop.floorPos, sDrop.yaw, dist + 14.0f, 25.0f);
    CollisionPoly* poly;
    Vec3f hit;
    f32 floorY;

    if (!IsFree(play, &from, &to, &hit)) {
        return false;
    }
    to = Ahead(&sDrop.floorPos, sDrop.yaw, dist, 25.0f);
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to);
    if (fabsf(floorY - sDrop.floorPos.y) > 20.0f) {
        return false;
    }
    sDrop.landPos = to;
    sDrop.landPos.y = floorY;
    return true;
}

// Whether there is enough room around someone to go through them, and how much
static s32 FindReach(PlayState* play, Style style) {
    static const f32 sReaches[] = { 85.0f, 65.0f, 48.0f };
    s32 i;
    s32 k;

    for (i = 0; i < ARRAY_COUNT(sReaches); i++) {
        s32 isFree = true;

        for (k = 0; (k < 8) && isFree; k++) {
            Vec3f from = Ahead(&sDrop.floorPos, 0, 0.0f, 25.0f);
            Vec3f to = GetSpot(k * 0x2000, sReaches[i] + 14.0f);
            CollisionPoly* poly;
            Vec3f hit;

            // Only those that blink go everywhere.
            if ((style == STYLE_BLINKS) || (k == 0) || (k == 4) || ((style == STYLE_CROSS) && ((k == 1) || (k == 3)))) {
                to.y += 25.0f;
                isFree = IsFree(play, &from, &to, &hit);
                to = GetSpot(k * 0x2000, sReaches[i]);
                to.y += 25.0f;
                isFree = isFree && (fabsf(BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to) - sDrop.floorPos.y) < 25.0f);
            }
        }
        if (isFree) {
            sDrop.reach = sReaches[i];
            return true;
        }
    }
    return false;
}

// The drop always comes first. Only someone who does one after another gets to see the other ones as well, and even then the
// drop stays the most common one.
#define SPREE_TIME (30 * 20)

static s32 sSpreeTime; // Updates that are left for the next one
static s32 sSpree;     // How many there were
static u32 sWasUsed;   // All the others once, in any order, before one comes back

void Izuna_PreUpdate(void) {
    if (sSpreeTime > 0) {
        sSpreeTime--;
    } else {
        sSpree = 0;
    }
}

static Style ChooseStyle(void) {
    Style style;

    if ((sSpree == 0) || (Rand_ZeroOne() < ((sSpree == 1) ? 0.6f : 0.4f))) {
        return STYLE_DROP;
    }
    if (sWasUsed == (((1 << STYLE_MAX) - 1) & ~(1 << STYLE_DROP))) {
        sWasUsed = 0;
    }
    style = STYLE_ROUNDHOUSE + (s32)(Rand_ZeroOne() * (STYLE_MAX - STYLE_ROUNDHOUSE - 0.01f));
    while (sWasUsed & (1 << style)) {
        style = ((style + 1) < STYLE_MAX) ? (style + 1) : STYLE_ROUNDHOUSE;
    }
    return style;
}

s32 Izuna_TryStart(PlayState* play, Player* player, Actor* actor, Collider* attack) {
    NpcData* data = GetNpcData(actor);
    CollisionPoly* poly;
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    f32 room = HIGHEST + 45.0f;
    f32 floorY;
    Style style;

    if ((player->transformation != PLAYER_FORM_ZORA) || !Execution_IsEnabled() || Execution_IsActive() ||
        Vehicle_IsDriving() ||
        ((attack != &player->meleeWeaponQuads[0].base) && (attack != &player->meleeWeaponQuads[1].base)) ||
        !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || (player->rideActor != NULL) ||
        (actor->xzDistToPlayer > STRIKE_DISTANCE) || (fabsf(actor->playerHeightRel) > 25.0f)) {
        return false;
    }
    style = ChooseStyle();
    // Under a low ceiling there is no room to throw someone up.
    from = Ahead(&actor->world.pos, 0, 0.0f, 30.0f);
    to = Ahead(&actor->world.pos, 0, 0.0f, room);
    if (!IsFree(play, &from, &to, &hit)) {
        room = hit.y - actor->world.pos.y;
        if ((room < (LOWEST + 45.0f)) && (style == STYLE_DROP)) {
            style = STYLE_ROUNDHOUSE;
        }
    }

    bzero(&sDrop, sizeof(sDrop));
    sDrop.style = style;
    sDrop.height = room - 45.0f;
    sDrop.playerUpdate = player->actor.update;
    sDrop.yaw = actor->yawTowardsPlayer + 0x8000;
    sDrop.startYaw = actor->shape.rot.y;
    sDrop.bodyHeight = CLAMP(data->dimHeight, 25.0f, 75.0f);
    sDrop.gap = CLAMP(8.0f + (data->dimRadius * 0.3f), 11.0f, 18.0f);
    sDrop.kneel = data->kneel;
    sDrop.fromPos = sDrop.standPos = player->actor.world.pos;
    sDrop.floorPos = actor->world.pos;
    from = Ahead(&sDrop.floorPos, 0, 0.0f, 20.0f);
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    if (fabsf(floorY - sDrop.floorPos.y) < 20.0f) {
        sDrop.floorPos.y = floorY;
    }
    // In front of them, unless something is in the way
    to = Ahead(&sDrop.floorPos, sDrop.yaw + 0x8000, STAND_DISTANCE + 12.0f, 20.0f);
    if (IsFree(play, &from, &to, &hit)) {
        to = Ahead(&sDrop.floorPos, sDrop.yaw + 0x8000, STAND_DISTANCE, 20.0f);
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to);
        if (fabsf(floorY - sDrop.standPos.y) < 15.0f) {
            sDrop.standPos = to;
            sDrop.standPos.y = floorY;
        }
    }
    if (!CanLandAt(play, sDrop.gap + AWAY) && !CanLandAt(play, sDrop.gap + (AWAY * 0.5f))) {
        sDrop.landPos = sDrop.standPos;
    }
    if (IS_FINS(style)) {
        if (FindReach(play, style)) {
            sDrop.standPos = GetSpot(0, sDrop.reach);
            sDrop.standPos.y = sDrop.fromPos.y;
            sDrop.cutFrame = (style == STYLE_PASS) ? 16 : (style == STYLE_CROSS) ? 19 : 22;
        } else {
            sDrop.style = style = STYLE_ROUNDHOUSE;
        }
    }
    if (style != STYLE_DROP) {
        sWasUsed |= 1 << style;
    }
    sSpree++;
    sSpreeTime = SPREE_TIME;
    // Film from the side with the most room.
    from = Ahead(&sDrop.floorPos, 0, 0.0f, 40.0f);
    // His leg comes from the right, so the other side shows more of that kick.
    sDrop.cameraSide = ((style == STYLE_ROUNDHOUSE) || (Rand_ZeroOne() < 0.5f)) ? 1 : -1;
    to = Ahead(&from, sDrop.yaw + (sDrop.cameraSide * 0x4000), 220.0f, 0.0f);
    if (!IsFree(play, &from, &to, &hit)) {
        sDrop.cameraSide = -sDrop.cameraSide;
    }

    sDrop.victim = actor;
    data->state = NPC_STATE_EXECUTED;
    DetachNpcFromPlayer(player, actor);
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Ends the punch
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.update = Izuna_PlayerUpdate;
    Actor_PlaySfx(&player->actor, NA_SE_IT_ZORA_KICK_SWING);
    if (style == STYLE_ROUNDHOUSE) {
        // Up to the head of someone on their knees
        sDrop.kickHeight = CLAMP(sDrop.bodyHeight * (1.0f - (KNEEL_DEPTH * sDrop.kneel)) * 0.86f, 18.0f, 50.0f);
        PlayAnim(play, player, &gPlayerAnim_pz_wait, 1.0f, 2.0f);
        ModCamera_Start(play);
        return true;
    }
    if (IS_FINS(style)) {
        PlayAnim(play, player, &gPlayerAnim_pz_wait, 1.0f, 2.0f);
        ModCamera_Start(play);
        return true;
    }
    PlayAnim(play, player, &gPlayerAnim_pz_attackC, 1.7f, 2.0f);
    PlayVoice(player, NA_SE_VO_LI_SWORD_N);
    ModCamera_Start(play);
    return true;
}
