#include "base.h"
#include "brawl.h"
#include "corpses.h"
#include "gun_sound.h"
#include "zora_moves.h"
#include "zora_show.h"

// What a Zora does with someone who is down on their knees: kicked up high, caught in the air, turned over, and then
// both come down head first while they spin around. Or one of the others: a roundhouse kick, or what is in zora_moves.h.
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

typedef enum { STYLE_DROP, STYLE_ROUNDHOUSE, STYLE_MOVES, STYLE_MAX = STYLE_MOVES + MOVE_MAX } Style;

#define IS_MOVE(style) ((style) >= STYLE_MOVES)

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
    Move move;
    s32 nextHit;
    f32 skyHeight;
    Vec3s joints[JOINT_TORSO + 1];
    MovePose pose;
    Vec3f bodyPos; // Of the victim's feet
    Vec3f bodyUp;
    Vec3f blades[2];
    s32 hasTrail;
    f32 speed;
    Vec3f at;
    Vec3f eye;
} sDrop;

static Vec3s sSavedJoints[6];
static s32 sIsPosed;
static s32 sHasSpeed;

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

// From the side, without following him
static void UpdateStillCamera(PlayState* play) {
    f32 dist = 125.0f;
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

// ---- The ones of zora_moves.h ----

// Where he films from: degrees to the left of straight ahead, how far away, and how high it looks at
static const f32 sMoveCameras[MOVE_MAX][3] = {
    { 78.0f, 232.0f, 44.0f }, { 100.0f, 211.0f, 42.0f }, { 105.0f, 176.0f, 34.0f },
    { 75.0f, 202.0f, 42.0f }, { -62.0f, 163.0f, 38.0f }, { 62.0f, 159.0f, 40.0f },
};
#define MODEL_HEIGHT 64.0f // Of whoever the poses were made for
#define SKY_HEIGHT 250.0f

static Vec3f TurnToWorld(const Vec3f* v) {
    f32 sin = Math_SinS(sDrop.yaw);
    f32 cos = Math_CosS(sDrop.yaw);
    Vec3f result;

    result.x = (v->x * cos) + (v->z * sin);
    result.y = v->y;
    result.z = (v->z * cos) - (v->x * sin);
    return result;
}

static Vec3f FromFloor(const Vec3f* v) {
    Vec3f result = TurnToWorld(v);

    AddScaled(&result, &sDrop.floorPos, 1.0f);
    return result;
}

static void FrameToRot(const Frame* frame, s16 extra, Vec3s* rot) {
    Vec3f x = TurnToWorld(&frame->x);
    Vec3f y = TurnToWorld(&frame->y);
    Vec3f z = TurnToWorld(&frame->z);
    MtxF turned;
    MtxF mtx;

    bzero(&mtx, sizeof(mtx));
    mtx.xx = x.x;
    mtx.yx = x.y;
    mtx.zx = x.z;
    mtx.xy = y.x;
    mtx.yy = y.y;
    mtx.zy = y.z;
    mtx.xz = z.x;
    mtx.yz = z.y;
    mtx.zz = z.z;
    mtx.ww = 1.0f;
    Matrix_Push();
    Matrix_RotateYS(extra, MTXMODE_NEW);
    Matrix_Mult(&mtx, MTXMODE_APPLY);
    Matrix_Get(&turned);
    Matrix_MtxFToYXZRot(&turned, rot, false);
    Matrix_Pop();
}

static f32 GetFloorBelow(PlayState* play, const Vec3f* pos) {
    CollisionPoly* poly;
    Vec3f from = *pos;
    f32 floorY;

    from.y = sDrop.floorPos.y + 25.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    return (fabsf(floorY - sDrop.floorPos.y) < 22.0f) ? floorY : sDrop.floorPos.y;
}

// Both of his hands, a bit further out than they are: the ends of his blades
static void GetBlades(const MovePose* pose, Vec3f* ends) {
    Vec3f chest = { 0.0f, 49.0f, 0.0f };
    s32 i;

    chest = ToWorld(pose, &chest);
    for (i = 0; i < 2; i++) {
        Vec3f hand = ToWorld(pose, &pose->hands[i]);
        Vec3f end = chest;

        AddScaled(&end, &hand, 1.25f);
        AddScaled(&end, &chest, -1.25f);
        ends[i] = FromFloor(&end);
    }
}

// The light that the blades leave behind while he spins
static void TrailBlades(PlayState* play, const MoveKey* now) {
    MovePose pose;
    Vec3s joints[ARRAY_COUNT(sDrop.joints)];
    Vec3f ends[2];
    MoveKey key;
    s32 i;
    s32 k;

    for (k = 0; k < 2; k++) {
        if (k == 0) {
            MixKeys((const f32*)sMoves[sDrop.move].keys, KEY_VALUES(MoveKey), sDrop.frame - 0.5f, (f32*)&key);
        } else {
            key = *now;
        }
        Lib_MemCpy(joints, sDrop.joints, sizeof(joints));
        PoseMove(&key, joints, &pose);
        GetBlades(&pose, ends);
        for (i = 0; i < 2; i++) {
            if (sDrop.hasTrail) {
                Army_AddSlash(&sDrop.blades[i], &ends[i], 2.4f);
            }
            sDrop.blades[i] = ends[i];
        }
        sDrop.hasTrail = true;
    }
}

static Vec3f GetVictimPoint(f32 up) {
    Vec3f pos = sDrop.bodyPos;

    AddScaled(&pos, &sDrop.bodyUp, up);
    return pos;
}

// One of the cuts on the way
static void Strike(PlayState* play, Player* player, const HitKey* hit) {
    static const Vec3f sZero;
    Actor* victim = sDrop.victim;
    Vec3f at = GetVictimPoint(0.0f);
    Vec3f from;
    Vec3f to;
    s16 side = sDrop.yaw + 0x4000;
    f32 tilt = Rand_CenteredFloat(26.0f);

    at.y = sDrop.floorPos.y + (hit->height * (sDrop.bodyHeight / MODEL_HEIGHT));
    if (sDrop.move == MOVE_SKY_KICK) {
        // The kick that sends them up
        EffectSsHitmark_SpawnCustomScale(play, 0, 300, &at);
        Actor_PlaySfx(victim, NA_SE_IT_HAMMER_HIT);
        ModCamera_Shake(play, 6, 3, 200, 10);
    } else {
        from = at;
        to = at;
        from.x -= Math_SinS(side) * 40.0f;
        from.y -= tilt;
        from.z -= Math_CosS(side) * 40.0f;
        to.x += Math_SinS(side) * 40.0f;
        to.y += tilt;
        to.z += Math_CosS(side) * 40.0f;
        Army_AddSlash(&from, &to, 2.6f);
        EffectSsBlast_SpawnWhiteCustomScale(play, &at, (Vec3f*)&sZero, (Vec3f*)&sZero, 25, 60, 5);
        Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE_HARD);
        Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
        ModCamera_Shake(play, 4, 2, 120, 6);
    }
    if (sDrop.nextHit == 0) {
        Reactions_CryHurt(victim);
    }
    Rumble_Request(0.0f, 180, 8, 100);
    if (GetNpcData(victim)->canBleed) {
        Blood_SpawnHit(play, &at);
        Splatter_Spray(&at, 22, 9.0f, 6.0f, 9.0f);
        Bloody_Splash(&at, 2, 0.9f);
    }
    if (!FreezeFrames_OnStrike(play, victim, (s32)hit->freeze)) {
        sDrop.hitStop = 1;
    }
}

// The last one: nothing stays together.
static void Destroy(PlayState* play, Player* player, const HitKey* hit) {
    static const Vec3f sZero;
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);
    Vec3f middle = GetVictimPoint(sDrop.bodyHeight * 0.5f);
    Vec3f ground = middle;
    s32 isLow = (sDrop.move == MOVE_DRILL) || (sDrop.move == MOVE_SUPLEX) || (sDrop.move == MOVE_GUITAR);

    if (sDrop.move == MOVE_SUPLEX) {
        ground = GetVictimPoint(sDrop.bodyHeight); // Their head
        middle = ground;
        middle.y = sDrop.floorPos.y + 8.0f;
    }
    ground.y = GetFloorBelow(play, &ground);
    if (isLow) {
        Destruction_Slam(play, &ground, (sDrop.move == MOVE_GUITAR) ? 48.0f : 62.0f);
        Brawl_ShowImpact(play, &player->actor, &ground, true);
    } else {
        GunSound_PlaySlam(0.9f, sDrop.move != MOVE_ELECTRIC);
        EffectSsBlast_SpawnWhiteCustomScale(play, &middle, (Vec3f*)&sZero, (Vec3f*)&sZero, 60, 150, 7);
        ModCamera_Shake(play, 11, 6, 380, 18);
        Rumble_Request(0.0f, 255, 20, 120);
    }
    if (sDrop.move == MOVE_ELECTRIC) {
        Actor_PlaySfx(victim, NA_SE_EV_LIGHTNING_HARD);
    } else if (sDrop.move == MOVE_SKY_KICK) {
        EffectSsHitmark_SpawnCustomScale(play, 0, 380, &middle);
        PlayCrunch(&victim->projectedPos);
    } else if (sDrop.move <= MOVE_UPPERCUT) {
        Actor_PlaySfx(victim, NA_SE_IT_SWORD_STRIKE_HARD);
    }
    Actor_PlaySfx(victim, NA_SE_IT_HAMMER_HIT);
    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    if (data->canBleed) {
        Blood_SpawnHit(play, &middle);
        Splatter_Spray(&middle, 60, 14.0f, 9.0f, 11.0f);
        Splatter_ChunksOf(victim, &middle, 12, 8.0f);
        Splatter_Pool(play, &ground, 32.0f);
        Bloody_Splash(&middle, 6, 1.1f);
    }
    sDrop.isReleased = true;
    Dismember_EndGrip();
    Reactions_DieAs(play, player, victim, DEATH_BLOWN_AWAY);
    victim->world.rot.y = sDrop.yaw;
    victim->speed = (sDrop.move == MOVE_SKY_KICK) ? 9.0f : 2.0f;
    victim->velocity.y = isLow ? 1.0f : 5.0f;
    if ((sDrop.move == MOVE_DRILL) || (sDrop.move == MOVE_UPPERCUT) || (sDrop.move == MOVE_SKY_KICK)) {
        if (Dismember_IsEnabled()) {
            data->severRequest = SEVER_ALL;
        }
    } else {
        Corpse_Smash(play, victim);
    }
    if (!FreezeFrames_OnStrike(play, victim, (s32)hit->freeze)) {
        sDrop.hitStop = 1;
    }
    victim->freezeTimer = 2;
}

static void PlayMoveSounds(PlayState* play, Player* player) {
    Actor* actor = &player->actor;
    s32 frame = sDrop.frame;
    u16 step = NA_SE_PL_WALK_GROUND + player->floorSfxOffset;
    u16 land = NA_SE_PL_LAND_GROUND + player->floorSfxOffset;

    switch (sDrop.move) {
        case MOVE_DRILL:
            if (frame == 4) {
                Actor_PlaySfx(actor, NA_SE_PL_SKIP);
                PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            } else if (frame == 13) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_L);
            } else if (frame == 35) {
                Player_PlaySfx(player, land);
            }
            if ((frame >= 12) && (frame < 26) && !(frame & 1)) {
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
            }
            break;
        case MOVE_UPPERCUT:
            if (frame == 5) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_L);
            } else if (frame == 25) {
                Player_PlaySfx(player, land);
            }
            if ((frame >= 4) && (frame < 19) && !(frame & 1)) {
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
            }
            break;
        case MOVE_SUPLEX:
            if ((frame == 3) || (frame == 5) || (frame == 7)) {
                Player_PlaySfx(player, step);
            } else if (frame == 8) {
                Actor_PlaySfx(actor, NA_SE_PL_CATCH_BOOMERANG);
                Reactions_CryHurt(sDrop.victim);
            } else if (frame == 11) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_L);
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
            }
            break;
        case MOVE_SKY_KICK:
            if ((frame == 3) || (frame == 23)) {
                Actor_PlaySfx(actor, NA_SE_IT_ZORA_KICK_SWING);
                PlayVoice(player, (frame == 3) ? NA_SE_VO_LI_SWORD_N : NA_SE_VO_LI_SWORD_L);
            } else if ((frame == 9) || (frame == 12) || (frame == 28)) {
                Player_PlaySfx(player, step);
            }
            break;
        case MOVE_GUITAR:
            if (frame == 11) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_L);
            } else if ((frame == 14) || (frame == 31)) {
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
            }
            break;
        case MOVE_ELECTRIC:
            if (frame == 4) {
                Actor_PlaySfx(actor, NA_SE_PL_CATCH_BOOMERANG);
            }
            if ((frame == 4) || (frame == 12) || (frame == 19)) {
                Reactions_CryHurt(sDrop.victim);
            }
            if ((frame > 9) && (frame <= 25)) {
                Actor_PlaySfx(actor, NA_SE_PL_ZORA_SPARK_BARRIER - SFX_FLAG);
            }
            break;
        default:
            break;
    }
}

// What he has in his hands
static void ShowMove(PlayState* play, Player* player) {
    f32 t = sDrop.frame;
    ZoraShow show;

    bzero(&show, sizeof(show));
    show.fins = sDrop.pose.fins;
    if ((sDrop.move == MOVE_GUITAR) && (sDrop.frame >= 1) && (sDrop.frame < 32)) {
        Vec3f pos;
        Frame turn;

        PoseGuitar(t, &sDrop.pose, &pos, &turn);
        show.guitar = sDrop.isReleased ? GUITAR_BROKEN : GUITAR_WHOLE;
        show.grown = CLAMP((t - 0.5f) / 1.5f, 0.0f, 1.0f);
        AddScaled(&pos, &sDrop.pose.pos, -1.0f);
        show.guitarPos = TurnToWorld(&pos);
        show.guitarX = TurnToWorld(&turn.x);
        show.guitarZ = TurnToWorld(&turn.z);
    } else if ((sDrop.move == MOVE_ELECTRIC) && (sDrop.frame > 9) && !sDrop.isReleased) {
        Vec3f hand = ToWorld(&sDrop.pose, &sDrop.pose.hands[1]);

        show.power = CLAMP((t - 9.0f) / 16.0f, 0.05f, 1.0f);
        AddScaled(&hand, &sDrop.pose.pos, -1.0f);
        show.hand = TurnToWorld(&hand);
        show.middle = GetVictimPoint(sDrop.bodyHeight * 0.5f);
        AddScaled(&show.middle, &player->actor.world.pos, -1.0f);
        Actor_SetColorFilter(sDrop.victim, COLORFILTER_COLORFLAG_BLUE, (sDrop.frame & 1) ? 255 : 120,
                             COLORFILTER_BUFFLAG_OPA, 2);
        ModCamera_Shake(play, 1 + (s32)(show.power * 2.0f), 1, 40, 2);
    }
    ZoraShow_Set(play, &show);
}

static void UpdateMoveVictim(PlayState* play) {
    Actor* victim = sDrop.victim;
    NpcData* data = GetNpcData(victim);
    BodyKey key;
    Vec3f pos;
    Vec3f last = sDrop.bodyPos;
    Vec3f hang = { 0.0f, -1.0f, 0.0f };
    Vec3f move;
    Frame turn;
    f32 speed;

    MixKeys((const f32*)sMoves[sDrop.move].body, KEY_VALUES(BodyKey), sDrop.frame, (f32*)&key);
    if (sDrop.move == MOVE_SKY_KICK) {
        key.up *= (sDrop.frame < 24) ? (sDrop.skyHeight / SKY_HEIGHT) : 1.0f;
        // His foot comes by at the height of someone grown up.
        key.up += (MODEL_HEIGHT - sDrop.bodyHeight) * 0.5f * Line(14, 25);
    }
    PoseVictim(sDrop.move, &key, &sDrop.pose, sDrop.bodyHeight, sDrop.bodyHeight * 0.81f, &pos, &turn);
    if ((sDrop.move == MOVE_ELECTRIC) && (sDrop.frame > 9)) {
        f32 shake = (sDrop.frame - 9) * 0.2f;

        pos.x += Rand_CenteredFloat(shake);
        pos.y += Rand_CenteredFloat(shake * 0.6f);
        pos.z += Rand_CenteredFloat(shake);
    }
    data->tilt = data->sway = 0;
    data->lift = 0.0f;
    data->kneel = MIN(key.kneel, sDrop.kneel + (sDrop.frame * 0.2f));
    sDrop.bodyPos = FromFloor(&pos);
    sDrop.bodyUp = TurnToWorld(&turn.y);
    victim->world.pos = sDrop.bodyPos;
    // From the way they were turned to where he wants them
    FrameToRot(&turn, (s16)((s16)(sDrop.startYaw - (s16)(sDrop.yaw + 0x8000)) * (1.0f - Part(0, 3))), &victim->shape.rot);
    victim->shape.yOffset = data->saved.yOffset * turn.y.y;
    if (victim->scale.y > 0.0001f) {
        victim->shape.yOffset -= (sDrop.bodyHeight * KNEEL_DEPTH * data->kneel) / victim->scale.y;
    }

    // Limbs trail behind.
    if (sDrop.frame > 1) {
        move = sDrop.bodyPos;
        AddScaled(&move, &last, -1.0f);
        speed = Normalize(&move);
        AddScaled(&hang, &move, -MIN(speed / 11.0f, 1.6f));
        Normalize(&hang);
    }
    Dismember_SetLoose(victim, key.limp, key.struggle, &hang);
}

static void UpdateMove(PlayState* play, Player* player) {
    const MoveData* data = &sMoves[sDrop.move];
    Actor* actor = &player->actor;
    MoveKey key;
    Vec3f pos;

    MixKeys((const f32*)data->keys, KEY_VALUES(MoveKey), sDrop.frame, (f32*)&key);
    Lib_MemCpy(sDrop.joints, player->skelAnime.jointTable, sizeof(sDrop.joints));
    PoseMove(&key, sDrop.joints, &sDrop.pose);
    pos = FromFloor(&sDrop.pose.pos);
    if (key.up < 40.0f) {
        // The floor isn't always flat.
        pos.y += (GetFloorBelow(play, &pos) - sDrop.floorPos.y) * (1.0f - (MAX(key.up, 0.0f) / 40.0f));
    }
    if (sDrop.frame <= 1) {
        sDrop.startPos = sDrop.fromPos;
        AddScaled(&sDrop.startPos, &pos, -1.0f);
    }
    AddScaled(&pos, &sDrop.startPos, 1.0f - Part(0, 3));
    actor->world.pos = pos;
    FrameToRot(&sDrop.pose.turn, 0, &actor->shape.rot);
    actor->world.rot.y = player->yaw = sDrop.yaw;
    sDrop.middle = TurnToWorld(&sDrop.pose.turn.y);
    AddScaled(&sDrop.middle, &sDrop.middle, MIDDLE - 1.0f);
    AddScaled(&sDrop.middle, &pos, 1.0f);

    if (!sDrop.isReleased) {
        UpdateMoveVictim(play);
    }
    if (((sDrop.move == MOVE_DRILL) && (sDrop.frame > 12) && (sDrop.frame < 26)) ||
        ((sDrop.move == MOVE_UPPERCUT) && (sDrop.frame > 4) && (sDrop.frame < 19))) {
        TrailBlades(play, &key);
    }
    PlayMoveSounds(play, player);
    if ((sDrop.nextHit < data->hitCount) && (sDrop.frame >= data->hits[sDrop.nextHit].t)) {
        const HitKey* hit = &data->hits[sDrop.nextHit];

        if (hit->power >= 1.0f) {
            Destroy(play, player, hit);
        } else {
            Strike(play, player, hit);
        }
        sDrop.nextHit++;
    }
    ShowMove(play, player);
    Actor_SetFocus(actor, 40.0f);
}

static void UpdateMoveCamera(PlayState* play) {
    const f32* camera = sMoveCameras[sDrop.move];
    s16 yaw = sDrop.yaw + (s16)(s32)(camera[0] * sDrop.cameraSide * (32768.0f / 180.0f));
    f32 up = sDrop.middle.y - sDrop.floorPos.y;
    Vec3f at = sDrop.middle;
    Vec3f eye;

    // Halfway between the two
    at.x = sDrop.floorPos.x + ((at.x - sDrop.floorPos.x) * 0.5f);
    at.y = sDrop.floorPos.y + camera[2] + (MAX(up - 34.0f, 0.0f) * 0.8f);
    at.z = sDrop.floorPos.z + ((at.z - sDrop.floorPos.z) * 0.5f);
    eye = at;
    eye.x += Math_SinS(yaw) * camera[1];
    eye.y += camera[1] * 0.13f;
    eye.z += Math_CosS(yaw) * camera[1];
    if (sDrop.frame <= 1) {
        Camera* main = Play_GetCamera(play, CAM_ID_MAIN);

        sDrop.at = main->at;
        sDrop.eye = main->eye;
    }
    sDrop.at = Between(&sDrop.at, &at, 0.45f);
    sDrop.eye = Between(&sDrop.eye, &eye, 0.45f);
    ModCamera_Set(play, &sDrop.at, &sDrop.eye, 42.0f);
}

static void BlendMove(Vec3s* joints) {
    s32 length = (s32)sMoves[sDrop.move].length;
    f32 part = Part(0, 2) * (1.0f - Part(length - 3, length));
    s32 i;

    if (sDrop.frame < 1) {
        return;
    }
    joints[JOINT_ROOT_POS].x += (s16)((sDrop.joints[JOINT_ROOT_POS].x - joints[JOINT_ROOT_POS].x) * part);
    joints[JOINT_ROOT_POS].y += (s16)((sDrop.joints[JOINT_ROOT_POS].y - joints[JOINT_ROOT_POS].y) * part);
    joints[JOINT_ROOT_POS].z += (s16)((sDrop.joints[JOINT_ROOT_POS].z - joints[JOINT_ROOT_POS].z) * part);
    for (i = JOINT_ROOT; i <= JOINT_RIGHT_HAND; i++) {
        if ((i != JOINT_HAT) && (i != JOINT_COLLAR)) {
            BlendJoint(&joints[i], &sDrop.joints[i], part);
        }
    }
}

void Izuna_Pose(Vec3s* joints) {
    if (sDrop.victim == NULL) {
        return;
    }
    if (sDrop.style == STYLE_ROUNDHOUSE) {
        PoseRoundhouse(joints);
    } else if (IS_MOVE(sDrop.style)) {
        BlendMove(joints);
    }
}

static void Finish(PlayState* play, Player* player) {
    if (IS_MOVE(sDrop.style)) {
        s16 turned = sDrop.pose.turn.z.z < 0.0f ? 0x8000 : 0;

        Dismember_EndGrip();
        ZoraShow_End(play);
        if (!sDrop.isReleased) { // Something came in between.
            NpcData* data = GetNpcData(sDrop.victim);

            player->actor.world.pos = sDrop.standPos;
            turned = 0;
            if (sDrop.victim->update != NULL) {
                sDrop.victim->world.pos = sDrop.floorPos;
                sDrop.victim->shape.yOffset = data->saved.yOffset;
                data->baseRot.y = sDrop.yaw + 0x8000;
                data->kneel = 0.0f;
            }
        } else {
            player->actor.world.pos.y = GetFloorBelow(play, &player->actor.world.pos);
        }
        player->actor.shape.rot.x = player->actor.shape.rot.z = 0;
        player->actor.shape.rot.y = sDrop.yaw + turned;
    }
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
    Destruction_Slam(play, &sDrop.floorPos, 62.0f);
    Brawl_ShowImpact(play, &player->actor, &sDrop.floorPos, true);
    if (data->canBleed) {
        Blood_SpawnHit(play, &head);
        Splatter_Spray(&head, 60, 14.0f, 9.0f, 11.0f);
        Splatter_ChunksOf(victim, &head, 12, 8.0f);
        Splatter_Pool(play, &sDrop.floorPos, 32.0f);
        Bloody_Splash(&head, 7, 1.1f);
    }
    // Nothing is left of them. They stay the way they came down for as long as the world stands still.
    if (!sDrop.isReleased && (victim->update != NULL)) {
        sDrop.isReleased = true;
        Reactions_DieAs(play, player, victim, DEATH_BLOWN_AWAY);
        victim->speed = 2.0f;
        victim->velocity.y = 1.0f;
        Corpse_Smash(play, victim);
        FreezeFrames_OnImpact(play, victim);
        victim->freezeTimer = 2;
    }
    sDrop.hitStop = 1;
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
        } else if (IS_MOVE(sDrop.style)) {
            UpdateMoveCamera(play);
        }
        return;
    }
    sDrop.frame++;
    PlayerAnimation_Update(play, &player->skelAnime);
    if (IS_MOVE(sDrop.style)) {
        UpdateMove(play, player);
        UpdateMoveCamera(play);
        if (sDrop.frame >= sMoves[sDrop.move].length) {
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
    if ((sDrop.victim != NULL) && IS_MOVE(sDrop.style) && !((sDrop.move == MOVE_ELECTRIC) && (sDrop.frame > 2) && (sDrop.frame < 34))) {
        // That is how the game decides that his hands are fists.
        sHasSpeed = true;
        sDrop.speed = player->actor.speed;
        player->actor.speed = 3.0f;
    }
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

    if (sHasSpeed) {
        sHasSpeed = false;
        player->actor.speed = sDrop.speed;
    }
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

// Whether he can stand or land in this direction, seen from the victim. Zero is where he came from.
static s32 HasRoom(PlayState* play, s16 angle, f32 dist) {
    Vec3f from = Ahead(&sDrop.floorPos, 0, 0.0f, 25.0f);
    Vec3f to = GetSpot(angle, dist + 14.0f);
    CollisionPoly* poly;
    Vec3f hit;

    to.y += 25.0f;
    if (!IsFree(play, &from, &to, &hit)) {
        return false;
    }
    to = GetSpot(angle, dist);
    to.y += 25.0f;
    return fabsf(BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to) - sDrop.floorPos.y) < 22.0f;
}

static s32 sLastStyle = -1;

static s32 IsPossible(PlayState* play, s32 style, f32 room) {
    if (style == STYLE_DROP) {
        return room >= (LOWEST + 45.0f); // Under a low ceiling there is no room to throw someone up.
    }
    if (IS_MOVE(style)) {
        static const f32 sRooms[MOVE_MAX] = { 185.0f, 150.0f, 80.0f, 160.0f, 95.0f, 95.0f }; // Up to the ceiling
        // Behind the victim. A suplex also needs the way around them.
        static const f32 sAhead[MOVE_MAX] = { 44.0f, 0.0f, 55.0f, 0.0f, 0.0f, 0.0f };
        Move move = style - STYLE_MOVES;

        return (room >= sRooms[move]) && HasRoom(play, 0, 32.0f) &&
               ((sAhead[move] == 0.0f) || HasRoom(play, 0x8000, sAhead[move])) &&
               ((move != MOVE_SUPLEX) || HasRoom(play, -0x4000, 27.0f));
    }
    return true;
}

// All of them have the same chance, but never the same one twice in a row, also when there is no room for the others: then the
// result is STYLE_MAX.
static Style ChooseStyle(PlayState* play, f32 room) {
    u32 left = (1 << STYLE_MAX) - 1;

    if (sLastStyle >= 0) {
        left &= ~(1 << sLastStyle);
    }
    while (left != 0) {
        s32 style = (s32)(Rand_ZeroOne() * (STYLE_MAX - 0.01f));

        if (!(left & (1 << style))) {
            continue;
        }
        if (IsPossible(play, style, room)) {
            return style;
        }
        left &= ~(1 << style);
    }
    return STYLE_MAX;
}

// How much is in the way of the camera of a move when it films from this side: a wall counts more than all people together.
static s32 GetViewBlock(PlayState* play, Actor* victim, Move move, s32 side) {
    static const u8 sCategories[] = { ACTORCAT_NPC, ACTORCAT_ENEMY, ACTORCAT_PLAYER, ACTORCAT_BG };
    s16 yaw = sDrop.yaw + (s16)(s32)(sMoveCameras[move][0] * side * (32768.0f / 180.0f));
    f32 dist = sMoveCameras[move][1];
    Vec3f from = Ahead(&sDrop.floorPos, 0, 0.0f, 40.0f);
    Vec3f to = Ahead(&from, yaw, dist, dist * 0.13f);
    Vec3f hit;
    s32 count = IsFree(play, &from, &to, &hit) ? 0 : 100;
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sCategories); i++) {
        Actor* actor = play->actorCtx.actorLists[sCategories[i]].first;

        for (; actor != NULL; actor = actor->next) {
            f32 x = actor->world.pos.x - from.x;
            f32 z = actor->world.pos.z - from.z;
            f32 ahead = (x * Math_SinS(yaw)) + (z * Math_CosS(yaw));
            f32 aside = fabsf((x * Math_CosS(yaw)) - (z * Math_SinS(yaw)));

            if ((actor == victim) || (actor == &GET_PLAYER(play)->actor) || (actor->update == NULL) || (actor->draw == NULL) ||
                (fabsf(actor->world.pos.y - sDrop.floorPos.y) > 80.0f)) {
                continue;
            }
            // Someone right in front of the camera hides the most.
            if ((ahead > 30.0f) && (ahead < (dist + 25.0f)) && (aside < 55.0f)) {
                count += (ahead > (dist * 0.5f)) ? 3 : 1;
            }
        }
    }
    return count;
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
    // How far it is to the ceiling
    from = Ahead(&actor->world.pos, 0, 0.0f, 30.0f);
    to = Ahead(&actor->world.pos, 0, 0.0f, room);
    if (!IsFree(play, &from, &to, &hit)) {
        room = hit.y - actor->world.pos.y;
    }

    bzero(&sDrop, sizeof(sDrop));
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
    style = ChooseStyle(play, room);
    if (style == STYLE_MAX) {
        return false; // They just die.
    }
    sDrop.style = sLastStyle = style;
    if (IS_MOVE(style)) {
        sDrop.move = style - STYLE_MOVES;
        sDrop.skyHeight = CLAMP(room - 90.0f, 60.0f, SKY_HEIGHT);
        sDrop.bodyPos = sDrop.floorPos;
        sDrop.bodyUp.y = 1.0f;
    }
    // Film from the side with the most room.
    from = Ahead(&sDrop.floorPos, 0, 0.0f, 40.0f);
    // His leg comes from the right, so the other side shows more of that kick.
    sDrop.cameraSide = ((style != STYLE_DROP) || (Rand_ZeroOne() < 0.5f)) ? 1 : -1;
    if (IS_MOVE(style)) {
        if (GetViewBlock(play, actor, sDrop.move, 1) > GetViewBlock(play, actor, sDrop.move, -1)) {
            sDrop.cameraSide = -1;
        }
    } else {
        to = Ahead(&from, sDrop.yaw + (sDrop.cameraSide * 0x4000), 220.0f, 0.0f);
        if (!IsFree(play, &from, &to, &hit)) {
            sDrop.cameraSide = -sDrop.cameraSide;
        }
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
    if (IS_MOVE(style)) {
        PlayAnim(play, player, &gPlayerAnim_pz_wait, 1.0f, 2.0f);
        ModCamera_Start(play);
        return true;
    }
    PlayAnim(play, player, &gPlayerAnim_pz_attackC, 1.7f, 2.0f);
    PlayVoice(player, NA_SE_VO_LI_SWORD_N);
    ModCamera_Start(play);
    return true;
}
