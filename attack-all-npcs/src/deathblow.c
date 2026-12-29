#include "deathblow.h"
#include "vehicle_body.h"

// All of Link's body for a deathblow: one quick stab, up close with the weight behind it, and a kick to get them off the blade.
// The distances are those of human Link, compared to the floor under him: +X left, +Y up, +Z forwards.

#define WAIST_HEIGHT 23.6f

typedef enum {
    EASE_BOTH,
    EASE_IN,  // Faster and faster
    EASE_OUT, // Fast at first
} EaseType;

typedef enum {
    DIST,
    WAIST_Y,
    WAIST_Z,
    LEAN, // Forwards
    HIPS, // The same for the hips
    TWIST, // The left shoulder to the front
    HAND_X, // Of the sword, compared to the waist
    HAND_Y,
    HAND_Z,
    AIM, // How much the blade points at the victim. The rest is up to the next two.
    BLADE_PITCH,
    BLADE_YAW,
    OTHER_X,
    OTHER_Y,
    OTHER_Z,
    BOTH_HANDS,
    LEFT_X,
    LEFT_Y,
    LEFT_Z,
    LEFT_TOES, // Up
    RIGHT_X,
    RIGHT_Y,
    RIGHT_Z,
    RIGHT_TOES,
    HEAD, // Up
    VALUES,
} Value;

typedef struct {
    f32 time;
    s32 ease; // On the way here
    f32 values[VALUES];
} Key;

const DeathblowTimes gDeathblowTimes[DEATHBLOW_MAX] = {
    { 5.0f, 16.0f, 30.0f },
    { 5.5f, 16.5f, 31.0f },
    { 8.0f, 17.0f, 31.0f },
};

// clang-format off
static const Key sLunge[] = {
    //            dist   waist        lean   hips   twist   hand                aim   blade          other hand           both   left foot                   right foot                 head
    { 0.0f, 0, { 40.0f, -2.0f, 0.0f,  0.10f, 0.00f, -0.2f,  7.0f, 0.0f,  5.0f,  0.3f, 0.0f, -0.3f,  -7.0f, 2.0f,  5.0f,  0.0f,  4.0f, 0.0f, -4.0f, 0.0f,  -4.0f, 0.0f, 4.0f, 0.0f,  0.0f } },
    { 2.6f, 2, { 41.0f, -5.0f, -3.0f, 0.22f, 0.10f, -0.8f,  8.0f, 6.0f, -4.0f,  1.0f, 0.0f,  0.0f,  -5.0f, 7.0f, 10.0f,  0.0f,  4.5f, 0.0f, -8.0f, 0.0f,  -3.5f, 0.0f, 5.0f, 0.0f,  0.1f } },
    { 5.0f, 1, { 35.0f, -5.0f, 4.0f,  0.42f, 0.25f,  0.9f,  2.0f, 7.5f, 17.5f,  1.0f, 0.0f,  0.0f,  -8.0f, 3.0f, -5.0f,  0.0f,  4.5f, 1.0f, -12.0f, -0.7f, -3.5f, 0.0f, 11.0f, 0.0f, 0.2f } },
    { 8.0f, 2, { 20.0f, -3.5f, 5.0f,  0.34f, 0.15f,  1.1f,  2.5f, 7.0f, 10.0f,  1.0f, 0.0f,  0.0f,  -5.0f, 8.0f, 11.0f,  0.0f,  4.0f, 0.5f, -7.0f, -0.5f,  -4.0f, 0.0f, 9.0f, 0.0f,  0.15f } },
    { 12.5f, 0, { 19.0f, -3.8f, 5.8f, 0.42f, 0.18f,  1.15f, 2.5f, 6.6f, 9.6f,   1.0f, 0.0f,  0.0f,  -5.0f, 8.0f, 11.0f,  0.0f,  4.0f, 0.5f, -7.0f, -0.5f,  -4.0f, 0.0f, 9.0f, 0.0f,  0.2f } },
    { 14.6f, 0, { 23.0f, -1.5f, -0.5f, 0.05f, -0.1f, 0.7f,  4.0f, 7.0f, 11.0f,  1.0f, 0.0f,  0.0f,  -7.0f, 5.0f, 6.0f,   0.0f,  2.0f, 17.0f, 8.0f, 0.8f,  -3.0f, 0.0f, 1.0f, 0.0f,  0.1f } },
    { 16.0f, 1, { 25.0f, -1.5f, -2.0f, -0.28f, -0.4f, 0.3f, 6.0f, 6.5f, 7.0f,   1.0f, 0.0f,  0.0f,  -9.0f, 4.0f, 1.0f,   0.0f,  2.0f, 21.0f, 16.0f, 1.1f, -3.0f, 0.0f, 0.0f, 0.0f,  0.3f } },
    { 19.0f, 2, { 25.5f, -1.8f, -2.0f, -0.30f, -0.4f, -0.1f, 9.0f, 5.0f, 2.0f,  0.3f, 0.1f,  0.5f,  -9.0f, 3.0f, 2.0f,   0.0f,  2.0f, 20.0f, 16.0f, 1.0f, -3.0f, 0.0f, 0.0f, 0.0f,  0.3f } },
    { 23.0f, 0, { 24.0f, -4.5f, 2.0f,  0.35f, 0.10f, 0.2f,  10.0f, 0.0f, 3.0f,  0.0f, -0.6f, 0.9f,  -7.0f, 2.0f, 0.0f,   0.0f,  4.0f, 0.0f, 9.0f, 0.0f,   -4.0f, 0.0f, -4.0f, 0.0f, 0.1f } },
    { 30.0f, 0, { 24.0f, -2.5f, 1.0f,  0.18f, 0.05f, 0.0f,  9.0f, 0.0f, 4.0f,   0.0f, -0.4f, 0.5f,  -7.0f, 2.0f, 4.0f,   0.0f,  4.0f, 0.0f, 6.0f, 0.0f,   -4.0f, 0.0f, -4.0f, 0.0f, 0.0f } },
};
static const Key sRising[] = {
    { 0.0f, 0, { 38.0f, -2.0f, 0.0f,  0.10f, 0.00f, -0.2f,  7.0f, 0.0f,  5.0f,  0.3f, 0.0f, -0.3f,  -7.0f, 2.0f,  5.0f,  0.0f,  4.0f, 0.0f, -4.0f, 0.0f,  -4.0f, 0.0f, 4.0f, 0.0f,  0.0f } },
    { 3.0f, 2, { 38.0f, -10.0f, -2.0f, 0.55f, 0.30f, -0.8f, 7.5f, 1.0f, -5.0f,  1.0f, 0.0f,  0.0f,  -5.0f, 3.0f, 9.0f,   0.0f,  5.0f, 0.5f, -9.0f, -0.4f, -4.5f, 0.0f, 7.0f, 0.0f,  0.4f } },
    { 5.5f, 1, { 32.0f, -8.0f, 4.0f,  0.38f, 0.20f,  0.9f,  2.5f, 1.0f, 15.5f,  1.0f, 0.0f,  0.0f,  -8.0f, 3.0f, -4.0f,  0.0f,  5.0f, 1.0f, -12.0f, -0.7f, -4.0f, 0.0f, 10.0f, 0.0f, 0.5f } },
    { 9.0f, 2, { 16.5f, -1.0f, 4.0f,  0.14f, 0.00f,  1.2f,  3.0f, 0.5f, 8.0f,   1.0f, 0.0f,  0.0f,  -5.0f, 9.0f, 10.0f,  0.0f,  4.0f, 1.0f, -5.0f, -0.6f, -4.0f, 0.0f, 7.0f, 0.0f,  0.35f } },
    { 13.0f, 0, { 16.0f, 0.0f, 4.6f,  0.20f, 0.00f,  1.25f, 3.0f, 1.0f, 7.6f,   1.0f, 0.0f,  0.0f,  -5.0f, 9.0f, 10.0f,  0.0f,  4.0f, 1.0f, -5.0f, -0.6f, -4.0f, 0.0f, 7.0f, 0.0f,  0.4f } },
    { 15.0f, 0, { 22.0f, -2.0f, -1.0f, 0.05f, -0.1f, 0.7f,  4.5f, 2.5f, 10.5f,  1.0f, 0.0f,  0.0f,  -7.0f, 5.0f, 6.0f,   0.0f,  1.5f, 17.0f, 8.0f, 0.8f, -3.0f, 0.0f, 0.0f, 0.0f,  0.2f } },
    { 16.5f, 1, { 25.0f, -2.0f, -2.0f, -0.32f, -0.4f, 0.2f, 7.0f, 3.5f, 6.0f,   0.9f, 0.0f,  0.0f,  -9.0f, 4.0f, 1.0f,   0.0f,  1.5f, 22.0f, 16.0f, 1.1f, -3.0f, 0.0f, 0.0f, 0.0f, 0.3f } },
    { 19.5f, 2, { 25.5f, -2.0f, -2.0f, -0.30f, -0.4f, -0.4f, 10.0f, 7.0f, -1.0f, 0.0f, 0.5f, 1.2f,  -8.0f, 3.0f, 5.0f,   0.0f,  1.5f, 20.0f, 16.0f, 1.0f, -3.0f, 0.0f, 0.0f, 0.0f, 0.3f } },
    { 24.0f, 0, { 24.0f, -5.0f, 2.0f,  0.35f, 0.10f, -0.3f, 10.0f, 0.0f, -2.0f, 0.0f, -0.4f, 1.9f,  -6.0f, 3.0f, 7.0f,   0.0f,  4.0f, 0.0f, 9.0f, 0.0f,   -4.0f, 0.0f, -4.0f, 0.0f, 0.1f } },
    { 31.0f, 0, { 24.0f, -2.5f, 1.0f,  0.18f, 0.05f, 0.0f,  9.0f, 0.0f, 3.0f,   0.0f, -0.4f, 0.7f,  -7.0f, 2.0f, 4.0f,   0.0f,  4.0f, 0.0f, 6.0f, 0.0f,   -4.0f, 0.0f, -4.0f, 0.0f, 0.0f } },
};
static const Key sPounce[] = {
    { 0.0f, 0, { 38.0f, -2.0f, 0.0f,  0.10f, 0.00f, -0.2f,  7.0f, 0.0f,  5.0f,  0.0f, 0.3f, -0.3f,  -7.0f, 2.0f,  5.0f,  0.0f,  4.0f, 0.0f, -4.0f, 0.0f,  -4.0f, 0.0f, 4.0f, 0.0f,  0.0f } },
    { 2.6f, 2, { 38.0f, -9.0f, 0.0f,  0.60f, 0.30f, -0.4f,  7.0f, 2.0f, 2.0f,   0.0f, 0.5f,  0.2f,  -6.0f, 1.0f, 6.0f,   0.0f,  4.5f, 0.0f, -6.0f, -0.2f, -4.0f, 0.0f, 5.0f, 0.0f,  0.4f } },
    { 6.0f, 2, { 25.0f, 15.0f, -1.0f, -0.15f, 0.0f, 0.1f,   3.0f, 15.0f, 5.0f,  0.0f, -0.5f, 0.0f,  -3.0f, 14.0f, 5.0f,  1.0f,  4.0f, 17.0f, 5.0f, 0.3f,  -4.0f, 13.0f, 1.0f, -0.4f, -0.3f } },
    { 8.0f, 1, { 17.0f, 13.0f, 0.0f,  0.60f, 0.10f, 0.1f,   1.0f, 6.0f, 12.0f,  0.0f, -1.15f, 0.0f, -1.0f, 6.0f, 11.0f,  1.0f,  4.0f, 19.0f, 9.0f, 0.8f,  -4.0f, 14.0f, 9.0f, 0.7f, -0.5f } },
    { 9.5f, 2, { 15.5f, 10.5f, 0.0f,  0.70f, 0.10f, 0.1f,   1.0f, 2.5f, 12.0f,  0.0f, -1.2f, 0.0f,  -1.0f, 2.5f, 11.0f,  1.0f,  4.0f, 18.0f, 8.0f, 0.8f,  -4.0f, 13.0f, 8.0f, 0.7f, -0.5f } },
    { 13.5f, 0, { 15.5f, 9.5f, 0.0f,  0.80f, 0.10f, 0.1f,   1.0f, 1.0f, 12.0f,  0.0f, -1.2f, 0.0f,  -1.0f, 1.0f, 11.0f,  1.0f,  4.0f, 18.0f, 8.0f, 0.8f,  -4.0f, 13.0f, 8.0f, 0.7f, -0.5f } },
    { 15.4f, 0, { 17.0f, 11.0f, -2.0f, 0.35f, 0.0f, 0.1f,   2.5f, 5.0f, 11.0f,  0.0f, -1.0f, 0.0f,  -7.0f, 5.0f, 6.0f,   0.0f,  3.5f, 20.0f, 8.0f, 0.9f,  -3.5f, 16.0f, 8.0f, 0.8f, -0.2f } },
    { 17.0f, 1, { 21.0f, 13.0f, -3.0f, -0.20f, -0.4f, 0.0f, 5.0f, 9.0f, 7.0f,   0.0f, -0.6f, 0.0f,  -9.0f, 6.0f, 3.0f,   0.0f,  3.0f, 24.0f, 14.0f, 1.0f, -3.0f, 20.0f, 14.0f, 0.9f, 0.1f } },
    { 21.0f, 2, { 32.0f, 7.0f, 0.0f,  0.10f, 0.1f,  -0.2f,  10.0f, 6.0f, 2.0f,  0.0f, 0.3f,  0.8f,  -10.0f, 6.0f, 2.0f,  0.0f,  4.0f, 10.0f, 5.0f, 0.2f,  -4.0f, 9.0f, 0.0f, -0.4f, 0.1f } },
    { 23.5f, 1, { 36.0f, -8.0f, 1.0f, 0.55f, 0.25f, -0.3f,  10.0f, 1.0f, -2.0f, 0.0f, -0.2f, 1.7f,  -8.0f, 0.0f, 5.0f,   0.0f,  4.5f, 0.0f, 7.0f, 0.0f,   -4.5f, 0.0f, -5.0f, -0.3f, 0.4f } },
    { 31.0f, 0, { 36.0f, -2.5f, 1.0f, 0.18f, 0.05f, 0.0f,   9.0f, 0.0f, 3.0f,   0.0f, -0.4f, 0.7f,  -7.0f, 2.0f, 4.0f,   0.0f,  4.5f, 0.0f, 5.0f, 0.0f,   -4.5f, 0.0f, -4.0f, 0.0f, 0.0f } },
};
// clang-format on

static const struct {
    const Key* keys;
    s32 count;
} sSequences[DEATHBLOW_MAX] = {
    { sLunge, ARRAY_COUNT(sLunge) },
    { sRising, ARRAY_COUNT(sRising) },
    { sPounce, ARRAY_COUNT(sPounce) },
};

f32 Deathblow_GetScale(s32 form) {
    const FormShape* shape = &sShapes[form];
    const FormShape* human = &sShapes[PLAYER_FORM_HUMAN];

    return (shape->thighLength + shape->shinLength + shape->sole) / (human->thighLength + human->shinLength + human->sole);
}

static f32 GetValue(s32 type, f32 time, s32 value) {
    const Key* keys = sSequences[type].keys;
    s32 count = sSequences[type].count;
    f32 k;
    s32 i;

    for (i = 1; i < count; i++) {
        if (time < keys[i].time) {
            break;
        }
    }
    if (i == count) {
        return keys[count - 1].values[value];
    }
    k = MAX((time - keys[i - 1].time) / (keys[i].time - keys[i - 1].time), 0.0f);
    k = (keys[i].ease == EASE_IN)    ? (k * k)
        : (keys[i].ease == EASE_OUT) ? (1.0f - SQ(1.0f - k))
                                     : (k * k * (3.0f - (2.0f * k)));
    return keys[i - 1].values[value] + ((keys[i].values[value] - keys[i - 1].values[value]) * k);
}

f32 Deathblow_GetDistance(s32 type, s32 form, f32 time) {
    return GetValue(type, time, DIST) * ((Deathblow_GetScale(form) * 0.7f) + 0.3f);
}

void Deathblow_GetHand(s32 type, s32 form, f32 time, Vec3f* hand) {
    f32 scale = Deathblow_GetScale(form);

    hand->x = GetValue(type, time, HAND_X) * scale;
    hand->y = (WAIST_HEIGHT + GetValue(type, time, WAIST_Y) + GetValue(type, time, HAND_Y)) * scale;
    hand->z = (GetValue(type, time, WAIST_Z) + GetValue(type, time, HAND_Z)) * scale;
}

// A spine that leans forwards and turns. `down` is for the hips, whose own axis points at the legs.
static void GetSpine(f32 lean, f32 twist, s32 down, Frame* frame) {
    f32 sign = down ? -1.0f : 1.0f;

    frame->x.x = 0.0f;
    frame->x.y = Math_CosF(lean) * sign;
    frame->x.z = Math_SinF(lean) * sign;
    frame->z.x = Math_CosF(twist);
    frame->z.y = 0.0f;
    frame->z.z = Math_SinF(twist);
    MakeSquare(&frame->z, &frame->x);
    frame->y = Cross(&frame->z, &frame->x);
}

void Deathblow_Apply(const DeathblowPose* pose, Vec3s* joints) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    static Vec3s sFrom[POSE_JOINT_COUNT];
    static f32 v[VALUES];
    const FormShape* shape = &sShapes[pose->form];
    f32 scale = Deathblow_GetScale(pose->form);
    f32 pitch;
    f32 yaw;
    Frame waist;
    Frame upper;
    Frame first;
    Frame second;
    Frame end;
    Vec3f root;
    Vec3f blade;
    Vec3f sword;
    Vec3f pole;
    s32 i;

    for (i = 0; i < VALUES; i++) {
        v[i] = GetValue(pose->type, pose->time, i);
    }
    for (i = 0; i < POSE_JOINT_COUNT; i++) {
        sFrom[i] = joints[i];
    }
    v[LEAN] += Math_SinF(pose->time * 1.1f) * 0.05f * pose->strain;

    root.x = 0.0f;
    root.y = (WAIST_HEIGHT + v[WAIST_Y]) * scale;
    root.z = v[WAIST_Z] * scale;
    GetSpine(v[HIPS], v[TWIST] * 0.35f, true, &waist);
    GetSpine(v[LEAN], v[TWIST], false, &upper);

    joints[JOINT_ROOT_POS].x = 0;
    joints[JOINT_ROOT_POS].y = (s16)(s32)(root.y * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].z = (s16)(s32)(root.z * 100.0f / shape->rootScale);
    joints[JOINT_ROOT].x = joints[JOINT_ROOT].y = joints[JOINT_ROOT].z = 0;
    joints[JOINT_LOWER] = joints[JOINT_COLLAR] = joints[JOINT_TORSO] = joints[JOINT_ROOT];
    SetJoint(&joints[JOINT_WAIST], &sWorld, &waist);
    SetJoint(&joints[JOINT_UPPER], &sWorld, &upper);

    // Looking at the victim
    end.x.x = 0.0f;
    end.x.y = Math_SinF(v[HEAD]);
    end.x.z = Math_CosF(v[HEAD]);
    end.y.x = end.y.z = 0.0f;
    end.y.y = -1.0f;
    MakeSquare(&end.y, &end.x);
    end.z = Cross(&end.x, &end.y);
    SetJoint(&joints[JOINT_HEAD], &upper, &end);

    pitch = (pose->pitch * v[AIM]) + (v[BLADE_PITCH] * (1.0f - v[AIM]));
    yaw = v[BLADE_YAW] * (1.0f - v[AIM]);
    blade.x = Math_SinF(yaw) * Math_CosF(pitch);
    blade.y = Math_SinF(pitch);
    blade.z = Math_CosF(yaw) * Math_CosF(pitch);
    sword.x = v[HAND_X] * scale;
    sword.y = root.y + (v[HAND_Y] * scale);
    sword.z = root.z + (v[HAND_Z] * scale);
    // Towards the middle, where the victim is
    AddScaled(&blade, &sWorld.x, -v[HAND_X] * 0.03f * v[AIM]);
    Normalize(&blade);

    for (i = 0; i < 2; i++) { // Right, left
        f32 side = i ? 1.0f : -1.0f;
        s32 arm = i ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = i ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        const f32* foot = &v[i ? LEFT_X : RIGHT_X];
        Vec3f from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to = sword;

        if (i == 0) {
            Vec3f free = root;

            AddScaled(&to, &blade, -3.4f * scale); // Below the other one
            AddScaled(&free, (const Vec3f*)&v[OTHER_X], scale);
            AddScaled(&to, &to, -(1.0f - v[BOTH_HANDS]));
            AddScaled(&to, &free, 1.0f - v[BOTH_HANDS]);
        }
        end.y = to;
        AddScaled(&end.y, &from, -1.0f);
        Normalize(&end.y);
        if (i || (v[BOTH_HANDS] > 0.5f)) {
            // The blade is in line with the arm for a stab, with the fist closed around it from above.
            end.x = blade;
            end.y.y -= 0.7f;
        } else {
            // Upright, with the thumb up
            end.x.x = 0.35f;
            end.x.y = 1.0f;
            end.x.z = 0.0f;
            Normalize(&end.x);
        }
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        AddScaled(&to, &end.y, -shape->hand);
        pole.x = side * 0.7f;
        pole.y = -0.75f;
        pole.z = -0.45f;
        Bend(&from, &to, shape->upperArm, shape->forearm, &pole, -1.0f, &first, &second);
        SetJoint(&joints[arm], &upper, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        SetJoint(&joints[arm + 2], &second, &end);

        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        to.x = foot[0] * scale;
        to.y = foot[1] * scale;
        to.z = foot[2] * scale;
        end.x.x = side * 0.15f;
        end.x.y = Math_SinF(foot[3]);
        end.x.z = Math_CosF(foot[3]);
        Normalize(&end.x);
        end.y.x = 0.0f;
        end.y.y = -Math_CosF(foot[3]);
        end.y.z = Math_SinF(foot[3]);
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        // On tiptoe the ball of the foot stays where it is. The others are measured at the heel.
        if (foot[3] < 0.0f) {
            to.z += shape->toes;
            AddScaled(&to, &end.x, -shape->toes);
        }
        AddScaled(&to, &end.y, -shape->sole);
        pole.x = side * 0.25f;
        pole.y = 0.35f;
        pole.z = 1.0f;
        Bend(&from, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&joints[leg], &waist, &first);
        SetJoint(&joints[leg + 1], &first, &second);
        SetJoint(&joints[leg + 2], &second, &end);
    }

    if (pose->mix < 1.0f) {
        for (i = 0; i < POSE_JOINT_COUNT; i++) {
            Vec3s posed = joints[i];

            joints[i] = sFrom[i];
            if (i == JOINT_ROOT_POS) {
                joints[i].x += (s16)((posed.x - sFrom[i].x) * pose->mix);
                joints[i].y += (s16)((posed.y - sFrom[i].y) * pose->mix);
                joints[i].z += (s16)((posed.z - sFrom[i].z) * pose->mix);
            } else {
                BlendJoint(&joints[i], &posed, pose->mix);
            }
        }
    }
}
