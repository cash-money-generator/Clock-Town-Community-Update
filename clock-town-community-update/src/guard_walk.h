#ifndef GUARD_WALK_H
#define GUARD_WALK_H

#include "vehicle_body.h"

// How a soldier walks and runs. The game has no animation for that, so the steps are worked out here: a foot stays exactly
// where it landed until it is lifted again, in any direction, and the legs and hips follow from where the feet are.

#define WALK_JOINTS 9 // Position, root, pelvis and legs
#define FOOT_TOES 11.3f // From the ankle to the toes
#define FOOT_HEIGHT 6.85f
#define STEP_TURN 65536.0f

typedef struct {
    f32 dirX; // Where he goes, compared to where he faces. +X is his left
    f32 dirZ;
    f32 speed;
    f32 straight; // 0 when he goes sideways
    f32 ahead;    // 0 when he goes sideways or backwards
    f32 run;      // 0 is walking
    f32 duty;     // The part of a step in which the foot is on the ground
    f32 travel;   // How far he gets during that
} Gait;

static inline f32 Mix(f32 from, f32 to, f32 k) {
    return from + ((to - from) * k);
}

static inline f32 Ease(f32 from, f32 to, f32 value) {
    f32 k = CLAMP((value - from) / (to - from), 0.0f, 1.0f);

    return k * k * (3.0f - (2.0f * k));
}

static inline void GetGait(f32 aside, f32 ahead, Gait* gait) {
    f32 speed = sqrtf(SQ(aside) + SQ(ahead));

    gait->speed = speed;
    gait->dirX = aside / MAX(speed, 0.01f);
    gait->dirZ = ahead / MAX(speed, 0.01f);
    gait->straight = SQ(gait->dirZ);
    gait->ahead = MAX(gait->dirZ, 0.0f) * gait->straight;
    gait->run = Ease(2.0f, 5.2f, speed) * gait->ahead;
    gait->duty = Mix(0.52f, Mix(0.6f, 0.42f, gait->run), gait->straight);
    gait->travel = Mix(16.0f, Mix(20.0f, 34.0f, gait->run), gait->straight) * Mix(0.6f, 1.0f, CLAMP(speed / 2.5f, 0.0f, 1.0f));
}

// How far the phase of the steps moves on in one frame
static inline s16 GetStepSpeed(const Gait* gait) {
    return (s16)(s32)(gait->speed * gait->duty / gait->travel * STEP_TURN);
}

static inline void Rotate(Vec3f* a, Vec3f* b, f32 sin, f32 cos) {
    Vec3f old = *a;

    a->x = (old.x * cos) + (b->x * sin);
    a->y = (old.y * cos) + (b->y * sin);
    a->z = (old.z * cos) + (b->z * sin);
    b->x = (b->x * cos) - (old.x * sin);
    b->y = (b->y * cos) - (old.y * sin);
    b->z = (b->z * cos) - (old.z * sin);
}

static inline s16 Radians(f32 angle) {
    return (s16)(s32)(angle * (32768.0f / 3.14159265f));
}

// Turns a direction around the vertical axis (positive is to the left) and leans it to the side.
static inline void TurnHips(Vec3f* v, s16 yaw, s16 roll) {
    Vec3f old = *v;

    v->x = (old.x * Math_CosS(yaw)) + (old.z * Math_SinS(yaw));
    v->z = (old.z * Math_CosS(yaw)) - (old.x * Math_SinS(yaw));
    old = *v;
    v->x = (old.x * Math_CosS(roll)) - (old.y * Math_SinS(roll));
    v->y = (old.y * Math_CosS(roll)) + (old.x * Math_SinS(roll));
}

// Where a foot is. time is 0 when it lands and 1 when it lands again. The directions are those of the foot's own axes.
static inline Vec3f GetFoot(const Gait* gait, f32 time, f32 side, Frame* foot) {
    Vec3f ankle;
    Vec3f toes;
    f32 half = gait->travel * 0.5f;
    f32 toesUp = Mix(0.04f, 0.26f, gait->ahead);                                    // When it lands
    f32 pushOff = Mix(0.22f, Mix(0.5f, 0.72f, gait->run), gait->ahead);             // Just before it's lifted
    f32 behind = Mix(0.25f, Mix(0.62f, 1.15f, gait->run), gait->ahead);             // While it swings forward
    s16 outward = Radians(Mix(0.32f, 0.16f, gait->run) * side);
    f32 along;
    f32 lift = 0.0f;
    f32 pitch;
    f32 sin;
    f32 cos;

    if (time < gait->duty) {
        f32 k = time / gait->duty;

        along = half - (gait->travel * k);
        pitch = (Ease(0.45f, 1.05f, k) * pushOff) - ((1.0f - Ease(0.0f, 0.22f, k)) * toesUp);
    } else {
        f32 k = (time - gait->duty) / (1.0f - gait->duty);
        // It's still going back when it's lifted, and is going back again when it lands.
        f32 slope = -gait->travel / gait->duty * (1.0f - gait->duty) * 0.4f;

        along = (half * ((SQ(k) * 6.0f) - (SQ(k) * k * 4.0f) - 1.0f)) + (slope * ((2.0f * SQ(k) * k) - (3.0f * SQ(k)) + k));
        pitch = Mix(pushOff, behind, Ease(-0.1f, 0.3f, k));
        pitch = Mix(pitch, -toesUp, Ease(0.3f, 0.92f, k));
        lift = Math_SinS((s16)(s32)(k * 32767.0f)) * Mix(3.5f, Mix(3.0f, 5.5f, gait->run), gait->straight);
    }

    // The toes stay down when the heel comes up, and the other way around.
    ankle.x = 1.14f + (side * Mix(9.5f, Mix(6.5f, 4.6f, gait->run), gait->straight)) + (gait->dirX * along);
    ankle.y = FOOT_HEIGHT + lift;
    ankle.z = Mix(0.8f, -4.0f, gait->run) + (gait->dirZ * along);
    foot->x.x = Math_SinS(outward);
    foot->x.y = 0.0f;
    foot->x.z = Math_CosS(outward);
    foot->y.x = 0.0f;
    foot->y.y = -1.0f;
    foot->y.z = 0.0f;
    toes = Offset(&ankle, foot, FOOT_TOES, FOOT_HEIGHT, 0.0f);
    sin = Math_SinS(Radians(pitch));
    cos = Math_CosS(Radians(pitch));
    Rotate(&foot->x, &foot->y, sin, cos);
    foot->z = Cross(&foot->x, &foot->y);
    if (pitch > 0.0f) {
        ankle = Offset(&toes, foot, -FOOT_TOES, -FOOT_HEIGHT, 0.0f);
    }
    return ankle;
}

// phase is 0 when the left foot lands and half a turn when the right one does.
static inline void GetWalkPose(const Gait* gait, u16 phase, const Vec3s* pelvisJoint, Vec3s* joints) {
    static const Frame sBody = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[5];
    f32 effort = CLAMP(gait->speed / 3.0f, 0.0f, 1.0f);
    s16 middle = (s16)(s32)(gait->duty * 0.5f * STEP_TURN); // When he stands on his left leg
    f32 swing = Math_CosS(phase);
    f32 weight = Math_CosS(phase - middle);
    s16 yaw = Radians(-swing * gait->dirZ * gait->straight * effort * 0.2f);
    s16 roll = Radians(weight * effort * 0.07f);
    f32 bounce = Math_CosS((s16)((phase - middle) * 2)); // 1 when one leg carries him
    Frame pelvis;
    Vec3f root;
    s32 i;

    root.x = 1.14f + (weight * Mix(1.1f, 0.6f, gait->run) * effort);
    root.y = Mix(30.0f, Mix(31.8f, 33.4f, gait->run), gait->ahead) + (bounce * Mix(0.7f, -1.5f, gait->run) * effort);
    root.z = 0.0f;
    GetJointFrame(&sBody, pelvisJoint, &pelvis);
    TurnHips(&pelvis.x, yaw, roll);
    TurnHips(&pelvis.y, yaw, roll);
    TurnHips(&pelvis.z, yaw, roll);

    joints[0].x = (s16)(s32)(root.x * 100.0f);
    joints[0].y = (s16)(s32)(root.y * 100.0f);
    joints[0].z = 0;
    joints[1].x = joints[1].y = joints[1].z = 0;
    SetJoint(&joints[2], &sBody, &pelvis);

    for (i = 0; i < 2; i++) {
        f32 side = (i == 0) ? 1.0f : -1.0f;
        u16 time = phase + (i * 0x8000);
        Vec3f hip = Offset(&root, &pelvis, shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        Vec3f ankle;
        Vec3f knee;
        Frame thigh;
        Frame shin;
        Frame foot;

        ankle = GetFoot(gait, time / STEP_TURN, side, &foot);
        knee.x = side * 0.22f; // Where the knee points
        knee.y = 0.0f;
        knee.z = 1.0f;
        Bend(&hip, &ankle, shape->thighLength, shape->shinLength, &knee, 1.0f, &thigh, &shin);
        SetJoint(&joints[3 + (i * 3)], &pelvis, &thigh);
        SetJoint(&joints[4 + (i * 3)], &thigh, &shin);
        SetJoint(&joints[5 + (i * 3)], &shin, &foot);
    }
}

#endif
