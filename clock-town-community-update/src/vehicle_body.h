#ifndef VEHICLE_BODY_H
#define VEHICLE_BODY_H

#include "vehicle_pose.h"

// The proportions of each of Link's forms, and the math for turning positions into joints

// Limbs, as numbered in the joint table
enum {
    JOINT_ROOT_POS,
    JOINT_ROOT,
    JOINT_WAIST,
    JOINT_LOWER,
    JOINT_RIGHT_THIGH,
    JOINT_RIGHT_SHIN,
    JOINT_RIGHT_FOOT,
    JOINT_LEFT_THIGH,
    JOINT_LEFT_SHIN,
    JOINT_LEFT_FOOT,
    JOINT_UPPER,
    JOINT_HEAD,
    JOINT_HAT,
    JOINT_COLLAR,
    JOINT_LEFT_SHOULDER,
    JOINT_LEFT_FOREARM,
    JOINT_LEFT_HAND,
    JOINT_RIGHT_SHOULDER,
    JOINT_RIGHT_FOREARM,
    JOINT_RIGHT_HAND,
    JOINT_SHEATH,
    JOINT_TORSO,
};

// The directions of a limb's own axes. For most limbs X points along the bone.
typedef struct {
    Vec3f x;
    Vec3f y;
    Vec3f z;
} Frame;

typedef struct {
    f32 rootScale; // The game multiplies the root position with this
    f32 lower;     // From the waist down to the hips
    Vec3f thigh;   // From there, for the left leg
    f32 thighLength;
    f32 shinLength;
    f32 sole;       // How far the sole is below the ankle
    f32 toes;       // How far the ball of the foot is in front of it
    Vec3f shoulder; // From the waist up, for the left arm
    f32 upperArm;
    f32 forearm;
    f32 hand; // From the wrist to the middle of the fist
    f32 seat; // From the hip joints down to what they sit on
} FormShape;

static const FormShape sShapes[] = {
    // Fierce Deity
    { 1.0f, 9.45f, { -3.96f, 0.72f, 2.56f }, 13.05f, 12.57f, 5.0f, 5.0f, { 10.39f, -1.72f, 6.8f }, 9.19f, 7.54f, 4.0f, 3.4f },
    // Goron
    { 0.74f, 9.45f, { -8.35f, 2.18f, 7.99f }, 11.55f, 10.56f, 4.0f, 5.0f, { 23.85f, -4.76f, 12.0f }, 20.2f, 16.05f, 5.0f, 5.0f },
    // Zora
    { 1.0f, 9.45f, { -4.42f, -0.05f, 3.5f }, 11.0f, 15.0f, 4.8f, 6.0f, { 13.5f, -1.0f, 6.3f }, 10.19f, 11.04f, 2.6f, 3.4f },
    // Deku
    { 0.3f, 9.45f, { -8.0f, 0.0f, 2.5f }, 4.56f, 3.1f, 1.4f, 2.5f, { 3.7f, 0.0f, 3.5f }, 4.15f, 3.46f, 1.4f, 2.2f },
    // Human
    { 11.0f / 17.0f, 6.07f, { -1.71f, 0.53f, 1.91f }, 6.96f, 8.21f, 3.1f, 3.0f, { 6.96f, -1.75f, 4.66f }, 5.79f, 5.2f, 2.9f, 2.6f },
    // Soldier, only for the ragdoll
    { 1.0f, 0.0f, { 4.79f, -0.81f, 4.17f }, 11.52f, 15.34f, 3.0f, 4.0f, { 13.0f, 0.0f, 8.6f }, 13.5f, 9.0f, 3.4f, 3.0f },
};

static inline f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static inline Vec3f Cross(const Vec3f* a, const Vec3f* b) {
    Vec3f result;

    result.x = (a->y * b->z) - (a->z * b->y);
    result.y = (a->z * b->x) - (a->x * b->z);
    result.z = (a->x * b->y) - (a->y * b->x);
    return result;
}

static inline void AddScaled(Vec3f* dest, const Vec3f* add, f32 scale) {
    dest->x += add->x * scale;
    dest->y += add->y * scale;
    dest->z += add->z * scale;
}

static inline f32 Normalize(Vec3f* v) {
    f32 length = sqrtf(Dot(v, v));

    if (length > 0.0001f) {
        v->x /= length;
        v->y /= length;
        v->z /= length;
    }
    return length;
}

static inline Vec3f Offset(const Vec3f* pos, const Frame* frame, f32 x, f32 y, f32 z) {
    Vec3f result = *pos;

    AddScaled(&result, &frame->x, x);
    AddScaled(&result, &frame->y, y);
    AddScaled(&result, &frame->z, z);
    return result;
}

// Takes away the part of a direction that goes along another one.
static inline void MakeSquare(Vec3f* v, const Vec3f* to) {
    AddScaled(v, to, -Dot(v, to));
    Normalize(v);
}

static inline s16 ToAngle(f32 x, f32 y) {
    return (s16)(s32)(Math_Atan2F_XY(x, y) * (32768.0f / 3.14159265f));
}

// The rotation that turns the parent's directions into the limb's
static inline void SetJoint(Vec3s* joint, const Frame* parent, const Frame* frame) {
    f32 sinY = -Dot(&parent->z, &frame->x);

    joint->x = ToAngle(Dot(&parent->z, &frame->z), Dot(&parent->z, &frame->y));
    joint->y = ToAngle(sqrtf(MAX(1.0f - SQ(sinY), 0.0f)), sinY);
    joint->z = ToAngle(Dot(&parent->x, &frame->x), Dot(&parent->y, &frame->x));
}

// The other way around: the limb's directions from its rotation
static inline void GetJointFrame(const Frame* parent, const Vec3s* rot, Frame* frame) {
    f32 sinX = Math_SinS(rot->x);
    f32 cosX = Math_CosS(rot->x);
    f32 sinY = Math_SinS(rot->y);
    f32 cosY = Math_CosS(rot->y);
    f32 sinZ = Math_SinS(rot->z);
    f32 cosZ = Math_CosS(rot->z);
    Vec3f zero = { 0.0f, 0.0f, 0.0f };

    frame->x = Offset(&zero, parent, cosZ * cosY, sinZ * cosY, -sinY);
    frame->y = Offset(&zero, parent, (cosZ * sinY * sinX) - (sinZ * cosX), (sinZ * sinY * sinX) + (cosZ * cosX), cosY * sinX);
    frame->z = Offset(&zero, parent, (cosZ * sinY * cosX) + (sinZ * sinX), (sinZ * sinY * cosX) - (cosZ * sinX), cosY * cosX);
}

// Moves a rotation towards another one, along the way between them instead of angle by angle.
static inline void BlendJoint(Vec3s* joint, const Vec3s* to, f32 k) {
    static const Frame sParent = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Frame a;
    Frame b;

    if (k <= 0.0f) {
        return;
    }
    if (k >= 1.0f) {
        *joint = *to;
        return;
    }
    GetJointFrame(&sParent, joint, &a);
    GetJointFrame(&sParent, to, &b);
    AddScaled(&a.x, &a.x, -k);
    AddScaled(&a.x, &b.x, k);
    AddScaled(&a.y, &a.y, -k);
    AddScaled(&a.y, &b.y, k);
    if ((Normalize(&a.x) < 0.05f) || (Normalize(&a.y) < 0.05f)) {
        *joint = *to; // Exactly the other way around
        return;
    }
    MakeSquare(&a.y, &a.x);
    a.z = Cross(&a.x, &a.y);
    SetJoint(joint, &sParent, &a);
}

// Bends an elbow or knee so that the end of the limb gets where it has to be, as far as it can reach.
static inline void Bend(const Vec3f* from, const Vec3f* to, f32 upper, f32 lower, const Vec3f* pole, f32 side, Frame* first,
                 Frame* second) {
    Vec3f dir = *to;
    Vec3f out = *pole;
    Vec3f middle = *from;
    f32 dist;
    f32 along;
    f32 height;

    AddScaled(&dir, from, -1.0f);
    dist = Normalize(&dir);
    dist = CLAMP(dist, fabsf(upper - lower) + 0.5f, (upper + lower) * 0.995f);
    MakeSquare(&out, &dir);
    along = (SQ(upper) - SQ(lower) + SQ(dist)) / (2.0f * dist);
    height = sqrtf(MAX(SQ(upper) - SQ(along), 0.0f));
    AddScaled(&middle, &dir, along);
    AddScaled(&middle, &out, height);

    first->x = middle;
    AddScaled(&first->x, from, -1.0f);
    Normalize(&first->x);
    second->x = *from;
    AddScaled(&second->x, &dir, dist);
    AddScaled(&second->x, &middle, -1.0f);
    Normalize(&second->x);

    // Knees bend one way and elbows the other.
    first->y = second->x;
    MakeSquare(&first->y, &first->x);
    first->y.x *= side;
    first->y.y *= side;
    first->y.z *= side;
    first->z = Cross(&first->x, &first->y);
    second->z = first->z;
    second->y = Cross(&second->z, &second->x);
}

#endif
