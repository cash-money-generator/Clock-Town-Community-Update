#ifndef GUN_MOVES_H
#define GUN_MOVES_H

#pragma clang diagnostic ignored "-Wmissing-field-initializers" // Hits that nothing comes off with

#include "gun_pose.h"

// How human Link moves during the executions with a gun, and how the victim does. Frames are updates, 20 in a second.
// Everything is seen from the victim's place on the floor: ahead is where Link looks at first.

typedef enum { MOVE_NO_LOOK, MOVE_FAN, MOVE_CHIN, MOVE_HALVES, MOVE_DANCE, MOVE_JUGGLE, MOVE_DELIVERY, MOVE_CANDLE, MOVE_SKY, MOVE_MAX } Move;
typedef enum { EASE_BOTH, EASE_LINE, EASE_IN, EASE_OUT } EaseType; // How it gets to a key from the one before

typedef struct {
    f32 t;
    f32 ease;
    f32 side, up, ahead;    // Of his feet, when he stands
    f32 yaw, spin, twist;   // In full turns: around the vertical, over his head, and around himself
    f32 hip, hipZ;          // Height and place of his waist
    f32 pelvis, lean;       // Forward, in radians
    f32 turn, roll;         // Shoulders to his left, over to his left
    f32 look, face, tilt;   // Head down, to his left, and over to his left
    f32 left[3], right[3];  // Hands from the middle of his shoulders: left, up, front. The right one is where the grip is.
    f32 leftFoot[3], rightFoot[3]; // Left, up, front
    f32 gunYaw, gunPitch, gunRoll; // To his left, up, over to his left
    f32 twirl;              // Full turns around his finger
    f32 support;            // 0 to 1, his left hand on the gun
    f32 hammer;             // 0 to 1, his left hand slaps the hammer
    f32 stow;               // 0 to 1, the gun is on his back
    f32 palms;              // 0 to 1, both hands bent up at the wrist, with the palms ahead
    f32 pump;
    f32 steps, stride;      // How many he took, and how long they are
} MoveKey;

typedef struct {
    f32 t;
    f32 ease;
    f32 side, up, ahead;
    f32 yaw, spin, twist;
    f32 kneel;
    f32 limp;     // 0 to 1, how much the limbs hang
    f32 struggle; // How much they shake
    f32 hands;    // 0 to 1, up in the air
    f32 bend;     // Forward, in radians
    f32 nod;
    f32 dance, dancePhase; // How high the knees go, and how many steps
    f32 orbit, radius;     // Running around in a circle
} BodyKey;

typedef enum { HIT_KICK, HIT_SHOT, HIT_FLOOR, HIT_POKE, HIT_BOOM, HIT_THUNK, HIT_ASH, HIT_LOB, HIT_CATCH } HitType;
// Limbs that come off
#define PART(n) (1 << (n))
#define PART_HEAD PART(14)
#define PART_ARM_A (PART(8) | PART(9) | PART(10))
#define PART_ARM_B (PART(11) | PART(12) | PART(13))
#define PART_TOP (PART(7) | PART_ARM_A | PART_ARM_B | PART_HEAD)
#define PART_ALL 0x7FFF

typedef struct {
    f32 t;
    f32 freeze; // Updates that everything stands still for
    f32 height;
    f32 power;  // Of the pieces
    f32 type;
    f32 parts;
    f32 whole;  // They stay together
} HitKey;

typedef struct {
    const MoveKey* keys;
    const BodyKey* body;
    const HitKey* hits;
    s32 hitCount;
    s32 gun;
    f32 length;
} MoveData;

#define KEY_VALUES(type) ((s32)(sizeof(type) / sizeof(f32)))
#define END_TIME 999.0f
#define END { .t = END_TIME }

#define FEET .leftFoot = { 4.0f, 0.0f, 3.0f }, .rightFoot = { -4.0f, 0.0f, -4.0f }
#define WIDE .leftFoot = { 5.0f, 0.0f, 6.5f }, .rightFoot = { -5.0f, 0.0f, -7.0f }
#define EVEN .leftFoot = { 3.2f, 0.0f, 0.5f }, .rightFoot = { -3.2f, 0.0f, -0.5f }
#define PISTOL .hip = 21.8f, .lean = 0.05f, .left = { 8.5f, -10.0f, 2.0f }, .right = { -4.0f, -2.5f, 11.5f }
#define RIFLE .hip = 21.4f, .lean = 0.12f, .turn = -0.6f, .face = 0.5f, .support = 1.0f, .right = { -2.5f, -5.0f, 6.5f }, .left = { 6.0f, -6.0f, 9.0f }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winitializer-overrides"
// clang-format off
// Kick to the knee, turns his back, and shoots over his shoulder
static const MoveKey sNoLook[] = {
    { PISTOL, FEET, .t = 0, .ahead = -26 },
    { PISTOL, .t = 3, .ahead = -24, .hip = 20.5f, .lean = -0.1f, .leftFoot = { 3, 0, 1 }, .rightFoot = { -3, 6, -9 }, .right = { -9, -4, 5 }, .gunPitch = 0.9f },
    { PISTOL, .t = 5, .ease = EASE_IN, .ahead = -21, .hip = 21, .lean = -0.35f, .pelvis = -0.2f, .leftFoot = { 2.5f, 0, 0 }, .rightFoot = { -1.5f, 12, 15 }, .right = { -10, -4, -3 }, .left = { 10, -5, 4 }, .gunPitch = 0.6f },
    { PISTOL, FEET, .t = 9, .ahead = -23, .hip = 20.5f, .look = -0.1f, .right = { -8, -6, 8 }, .gunPitch = 0.6f },
    { PISTOL, EVEN, .t = 14, .ahead = -25, .yaw = 0.5f, .hip = 22, .lean = -0.05f, .right = { -9, -5, 8 }, .gunPitch = 0.9f, .twirl = 1.5f },
    { PISTOL, EVEN, .t = 19, .ahead = -25, .yaw = 0.5f, .hip = 22, .lean = -0.05f, .right = { -9.5f, 0, 7 }, .gunPitch = 1.4f, .twirl = 4.0f, .left = { 6, -13, -1 } },
    { PISTOL, EVEN, .t = 23, .ahead = -25, .yaw = 0.5f, .hip = 22, .lean = 0.02f, .right = { -7.5f, 3.6f, 2 }, .gunPitch = 2.95f, .twirl = 4.0f, .left = { 6, -13, -1 }, .look = 0.1f },
    { PISTOL, EVEN, .t = 26, .ahead = -25, .yaw = 0.5f, .hip = 22, .lean = 0.02f, .right = { -7.5f, 3.6f, 2 }, .gunPitch = 2.95f, .twirl = 4.0f, .left = { 6, -13, -1 }, .look = 0.1f },
    { PISTOL, EVEN, .t = 28, .ease = EASE_OUT, .ahead = -25, .yaw = 0.5f, .hip = 21.5f, .lean = 0.12f, .right = { -8, 5.5f, 5 }, .gunPitch = 2.4f, .twirl = 4.0f, .left = { 6, -13, -1 }, .look = 0.15f },
    { PISTOL, EVEN, .t = 34, .ahead = -26, .yaw = 0.5f, .hip = 22, .lean = 0.0f, .right = { -2.0f, -5.0f, 12.0f }, .gunPitch = 1.45f, .twirl = 4.0f, .left = { 6, -13, -1 }, .look = 0.25f },
    { PISTOL, EVEN, .t = 41, .ahead = -26, .yaw = 0.5f, .hip = 22, .lean = 0.06f, .right = { -2.0f, -5.0f, 12.0f }, .gunPitch = 1.45f, .twirl = 4.0f, .left = { 6, -13, -1 }, .look = 0.3f },
    { PISTOL, EVEN, .t = 49, .ahead = -26, .yaw = 0.5f, .hip = 22, .lean = -0.04f, .right = { -8, -11, 4 }, .gunPitch = -1.0f, .twirl = 7.0f, .left = { 6, -13, -1 }, .look = -0.1f },
    END,
};
static const BodyKey sNoLookBody[] = {
    { .t = 0 }, { .t = 5 },
    { .t = 6, .kneel = 0.2f, .bend = 0.5f, .limp = 0.3f, .struggle = 0.5f },
    { .t = 10, .ease = EASE_IN, .kneel = 1, .bend = 0.35f, .limp = 0.3f, .struggle = 0.3f, .nod = 0.3f },
    { .t = 15, .kneel = 1, .bend = 0.0f, .hands = 0.4f, .nod = 0.1f },
    { .t = 19, .kneel = 1, .bend = -0.05f, .hands = 1, .struggle = 0.5f },
    { .t = 26, .kneel = 1, .bend = -0.1f, .hands = 1, .struggle = 0.9f },
    { .t = 28, .ease = EASE_OUT, .kneel = 1, .bend = -0.35f, .hands = 0.6f, .limp = 0.4f },
    { .t = 33, .kneel = 1, .bend = 0.0f, .limp = 1 },
    { .t = 39, .ease = EASE_IN, .kneel = 1, .bend = 1.3f, .limp = 1 },
    END,
};
static const HitKey sNoLookHits[] = { { 5, 2, 16, 0.3f, HIT_KICK }, { 26, 4, 48, 0.8f, HIT_SHOT, PART_HEAD } };

// All five from the hip, and nothing happens. Until he pokes them.
#define FANNING .hip = 19.5f, .lean = -0.12f, .turn = -0.25f, .face = 0.2f, .right = { -5.5f, -9.5f, 7.0f }, .hammer = 1.0f, .gunPitch = 0.42f
static const MoveKey sFan[] = {
    { PISTOL, FEET, .t = 0, .ahead = -40, .right = { -8, -12, 2 }, .gunPitch = -1.0f },
    { PISTOL, WIDE, .t = 5, .ahead = -40, FANNING },
    { PISTOL, WIDE, .t = 15, .ahead = -42, FANNING },
    { PISTOL, WIDE, .t = 18, .ahead = -42, FANNING, .hammer = 0.0f },
    { PISTOL, FEET, .t = 22, .ahead = -42, .hip = 21.8f, .right = { -7, -8, 7 }, .gunPitch = 0.1f, .tilt = 0.0f },
    { PISTOL, FEET, .t = 25, .ahead = -42, .hip = 21.8f, .right = { -7, -8, 7 }, .gunPitch = 0.1f, .tilt = 0.35f, .look = -0.1f },
    { PISTOL, FEET, .t = 31, .ahead = -42, .hip = 21.8f, .right = { -7, -8, 7 }, .gunPitch = 0.0f, .tilt = -0.3f, .look = -0.1f },
    { PISTOL, EVEN, .t = 33, .ahead = -41, .hip = 21.8f, .right = { -8, -11, 4 }, .gunPitch = -0.6f, .stride = 5 },
    { PISTOL, EVEN, .t = 41, .ease = EASE_LINE, .ahead = -17, .hip = 21.8f, .right = { -8, -11, 3 }, .gunPitch = -0.8f, .stride = 5, .steps = 1.5f, .left = { 6, -6, 6 } },
    { PISTOL, FEET, .t = 44, .ahead = -15, .hip = 21.8f, .right = { -8, -11, 3 }, .gunPitch = -0.8f, .left = { 4, 1, 5 }, .steps = 1.5f, .look = -0.2f },
    { PISTOL, FEET, .t = 47, .ahead = -15, .hip = 21.8f, .right = { -8, -11, 3 }, .gunPitch = -0.8f, .left = { 4, 1, 5 }, .steps = 1.5f, .look = -0.2f },
    { PISTOL, FEET, .t = 49, .ease = EASE_IN, .ahead = -13.5f, .hip = 21.4f, .lean = 0.18f, .turn = -0.3f, .right = { -8, -11, 1 }, .gunPitch = -0.8f, .left = { 0, 4, 14 }, .steps = 1.5f, .look = -0.2f },
    { PISTOL, FEET, .t = 53, .ahead = -15, .hip = 21.8f, .lean = -0.15f, .right = { -8, -9, 3 }, .gunPitch = -0.6f, .left = { 6, 0, 6 }, .steps = 1.5f, .look = 0.3f },
    { PISTOL, FEET, .t = 62, .ahead = -15, .hip = 21.8f, .right = { -8, -11, 3 }, .gunPitch = -0.8f, .steps = 1.5f, .look = 0.45f },
    END,
};
static const BodyKey sFanBody[] = {
    { .t = 0 }, { .t = 6 },
    { .t = 7, .ahead = 1, .bend = -0.1f, .limp = 0.3f, .struggle = 1.2f, .twist = 0.04f },
    { .t = 9, .ahead = 2, .bend = 0.1f, .limp = 0.35f, .struggle = 1.4f, .twist = -0.05f },
    { .t = 11, .ahead = 3, .bend = -0.15f, .limp = 0.35f, .struggle = 1.4f, .twist = 0.05f },
    { .t = 14, .ahead = 5, .bend = -0.25f, .limp = 0.35f, .struggle = 1.4f, .twist = -0.03f },
    { .t = 18, .ahead = 5, .bend = 0.0f, .limp = 0.7f, .struggle = 0.1f },
    { .t = 25, .ahead = 5, .bend = 0.12f, .limp = 0.7f, .spin = 0.012f, .struggle = 0.1f },
    { .t = 33, .ahead = 5, .bend = -0.1f, .limp = 0.7f, .spin = -0.012f, .struggle = 0.1f },
    { .t = 41, .ahead = 5, .bend = 0.08f, .limp = 0.7f, .spin = 0.01f, .struggle = 0.1f, .nod = 0.2f },
    { .t = 49, .ahead = 5, .bend = 0.0f, .limp = 0.7f, .nod = 0.4f },
    END,
};
static const HitKey sFanHits[] = {
    { 6.0f, 1, 38, 0.3f, HIT_SHOT }, { 8.0f, 1, 44, 0.3f, HIT_SHOT }, { 10.0f, 1, 34, 0.3f, HIT_SHOT }, { 12.0f, 1, 47, 0.3f, HIT_SHOT }, { 14.0f, 1, 50, 0.4f, HIT_SHOT },
    { 49, 1, 36, 0.12f, HIT_POKE, PART_ALL },
};

// Under the chin, and nothing is left of the head. He looks up at it anyway.
#define CHIN .hip = 21.8f, .lean = -0.1f, .turn = -0.35f, .face = 0.2f, .look = -0.45f, .right = { -2.0f, -4.0f, 9.0f }, .gunPitch = 1.2f
static const MoveKey sChin[] = {
    { RIFLE, FEET, .t = 0, .ahead = -36 },
    { RIFLE, .t = 4, .ahead = -27, .hip = 20.5f, .leftFoot = { 3, 0, 2 }, .rightFoot = { -3, 6, -9 }, .gunPitch = 0.5f, .gunYaw = 0.5f },
    { RIFLE, .t = 6, .ease = EASE_IN, .ahead = -21, .hip = 21, .lean = -0.35f, .pelvis = -0.2f, .leftFoot = { 2.5f, 0, 0 }, .rightFoot = { -1.5f, 9, 15 }, .gunPitch = 0.8f, .gunYaw = 0.7f },
    { RIFLE, FEET, .t = 9, .ahead = -23, .hip = 18, .lean = 0.2f, .gunPitch = 0.6f, .right = { -3, -9, 5 } },
    { RIFLE, WIDE, .t = 12, .ease = EASE_OUT, .ahead = -17.5f, CHIN },
    { RIFLE, WIDE, .t = 16, .ahead = -17.5f, CHIN, .tilt = 0.0f },
    { RIFLE, WIDE, .t = 19, .ahead = -17.5f, CHIN, .tilt = 0.32f },
    { RIFLE, WIDE, .t = 23, .ahead = -17.5f, CHIN, .tilt = 0.32f },
    { RIFLE, WIDE, .t = 25, .ease = EASE_OUT, .ahead = -19, CHIN, .hip = 16.5f, .right = { -2, -11, 7 }, .gunPitch = 1.25f },
    { RIFLE, WIDE, .t = 30, .ahead = -26, .hip = 20.5f, .gunPitch = 0.55f, .look = -0.75f, .face = 0.45f },
    { RIFLE, WIDE, .t = 32, .ahead = -26, .hip = 20.5f, .gunPitch = 0.5f, .look = -0.85f, .face = 0.45f, .pump = 1 },
    { RIFLE, WIDE, .t = 34, .ahead = -26, .hip = 20.5f, .gunPitch = 0.5f, .look = -0.8f, .face = 0.45f },
    { RIFLE, FEET, .t = 40, .ahead = -26, .hip = 21.5f, .gunPitch = 0.1f, .look = -0.35f, .face = 0.45f },
    { RIFLE, FEET, .t = 45, .ahead = -26, .hip = 21.5f, .gunPitch = -0.35f, .look = 0.4f, .face = 0.4f },
    { RIFLE, FEET, .t = 54, .ahead = -26, .hip = 21.5f, .gunPitch = -0.35f, .look = 0.3f, .face = 0.4f },
    END,
};
static const BodyKey sChinBody[] = {
    { .t = 0 }, { .t = 6 },
    { .t = 7.5f, .kneel = 0.15f, .bend = 0.55f, .limp = 0.3f, .struggle = 0.5f },
    { .t = 10, .kneel = 0.3f, .bend = 0.4f, .limp = 0.2f, .struggle = 0.3f },
    { .t = 12.5f, .kneel = 0.2f, .bend = 0.05f, .hands = 0.5f, .nod = -0.3f },
    { .t = 15, .kneel = 0.2f, .bend = 0.05f, .hands = 1, .nod = -0.35f, .struggle = 0.5f },
    { .t = 23, .kneel = 0.2f, .bend = 0.05f, .hands = 1, .nod = -0.35f, .struggle = 1.0f },
    { .t = 25, .ease = EASE_OUT, .hands = 1, .up = 3 },
    { .t = 29, .hands = 0.6f, .limp = 0.4f },
    { .t = 36, .hands = 0.0f, .limp = 1, .spin = 0.015f },
    { .t = 39, .limp = 1, .spin = -0.02f },
    { .t = 46, .ease = EASE_IN, .limp = 1, .spin = -0.25f, .up = -27, .ahead = 27 },
    END,
};
static const HitKey sChinHits[] = { { 6, 2, 14, 0.3f, HIT_KICK }, { 23, 5, 54, 1.0f, HIT_SHOT, PART_HEAD } };

// Only the top half goes along. Then he pushes the rest over.
static const MoveKey sHalves[] = {
    { RIFLE, FEET, .t = 0, .ahead = -44 },
    { RIFLE, WIDE, .t = 5, .ease = EASE_IN, .ahead = -35, .hip = 19.5f, .lean = 0.25f, .right = { -2, -6.5f, 8 }, .gunPitch = 0.28f, .look = -0.2f },
    { RIFLE, WIDE, .t = 10, .ahead = -35, .hip = 19.5f, .lean = 0.25f, .right = { -2, -6.5f, 8 }, .gunPitch = 0.28f, .look = -0.3f },
    { RIFLE, WIDE, .t = 12, .ease = EASE_OUT, .ahead = -40, .hip = 20, .lean = -0.25f, .right = { -3, -5, 4 }, .gunPitch = 0.6f },
    { RIFLE, WIDE, .t = 17, .ahead = -41, .hip = 21, .gunPitch = 0.2f },
    { RIFLE, WIDE, .t = 19, .ahead = -41, .hip = 21, .gunPitch = 0.2f, .pump = 1 },
    { RIFLE, WIDE, .t = 21, .ahead = -41, .hip = 21, .gunPitch = 0.2f },
    { RIFLE, FEET, .t = 25, .ahead = -41, .hip = 21.5f, .gunPitch = -0.3f, .tilt = 0.35f, .look = 0.1f },
    { RIFLE, FEET, .t = 30, .ahead = -41, .hip = 21.5f, .gunPitch = -0.3f, .tilt = 0.35f, .look = 0.1f },
    { RIFLE, FEET, .t = 34, .ahead = -37, .hip = 21.0f, .gunPitch = 0.0f, .right = { -3, -6, 3 } },
    { RIFLE, WIDE, .t = 36, .ease = EASE_IN, .ahead = -35, .hip = 20.5f, .lean = 0.3f, .gunPitch = 0.02f, .right = { -2, -5, 9 } },
    { RIFLE, FEET, .t = 41, .ahead = -37, .hip = 21.5f, .gunPitch = -0.2f, .look = 0.2f },
    { RIFLE, FEET, .t = 50, .ahead = -37, .hip = 21.5f, .gunPitch = -0.45f, .look = 0.3f },
    END,
};
static const BodyKey sHalvesBody[] = {
    { .t = 0 }, { .t = 4 },
    { .t = 5.5f, .bend = 0.3f, .limp = 0.2f },
    { .t = 8, .hands = 1, .bend = 0.05f, .struggle = 0.5f, .nod = 0.4f },
    { .t = 10, .hands = 1, .bend = 0.05f, .struggle = 0.9f, .nod = 0.4f },
    { .t = 12, .spin = -0.03f, .ahead = 1 },
    { .t = 15, .spin = 0.03f, .dance = 0.25f, .dancePhase = 0.3f },
    { .t = 19, .spin = -0.025f, .dance = 0.25f, .dancePhase = 0.8f },
    { .t = 24, .spin = 0.015f }, { .t = 36 },
    { .t = 42, .ease = EASE_IN, .spin = -0.25f, .up = -27, .ahead = 32 },
    END,
};
static const HitKey sHalvesHits[] = { { 10, 5, 34, 1.0f, HIT_SHOT, PART_TOP, 1 }, { 36, 1, 26, 0.1f, HIT_POKE } };

// Dance! Then piece by piece, but the legs don't notice.
#define HIPFIRE .hip = 19.8f, .lean = 0.02f, .right = { -4.0f, -9.0f, 4.0f }
static const MoveKey sDance[] = {
    { RIFLE, FEET, .t = 0, .ahead = -52 },
    { RIFLE, WIDE, .t = 4, .ahead = -52, HIPFIRE, .gunPitch = -0.35f, .look = 0.2f },
    { RIFLE, WIDE, .t = 12, .ahead = -52, HIPFIRE, .gunPitch = -0.35f, .gunYaw = 0.12f, .look = 0.2f, .tilt = 0.2f },
    { RIFLE, WIDE, .t = 21, .ahead = -52, HIPFIRE, .gunPitch = -0.35f, .gunYaw = -0.12f, .look = 0.2f, .tilt = -0.2f },
    { RIFLE, WIDE, .t = 25, .ahead = -52, .hip = 20, .lean = 0.2f, .gunPitch = 0.33f },
    { RIFLE, WIDE, .t = 34, .ahead = -52, .hip = 20, .lean = 0.2f, .gunPitch = 0.4f },
    { RIFLE, WIDE, .t = 38, .ahead = -53, .hip = 21, .lean = 0.05f, .gunPitch = -0.1f },
    { RIFLE, FEET, .t = 42, .ahead = -53, .hip = 21.5f, .lean = 0.0f, .gunPitch = -0.5f, .tilt = 0.35f },
    { RIFLE, FEET, .t = 51, .ahead = -53, .hip = 21.5f, .lean = 0.0f, .gunPitch = -0.5f, .tilt = -0.25f },
    { RIFLE, WIDE, .t = 54, .ahead = -53, .hip = 20.5f, .lean = 0.12f, .gunPitch = 0.0f },
    { RIFLE, WIDE, .t = 56, .ahead = -53, .hip = 20.5f, .lean = 0.12f, .gunPitch = 0.0f },
    { RIFLE, FEET, .t = 66, .ahead = -53, .hip = 21.5f, .gunPitch = -0.5f },
    END,
};
static const BodyKey sDanceBody[] = {
    { .t = 0 }, { .t = 4 },
    { .t = 6, .ease = EASE_LINE, .hands = 1, .dance = 1, .dancePhase = 0.4f, .struggle = 0.5f },
    { .t = 22, .ease = EASE_LINE, .hands = 1, .dance = 1, .dancePhase = 4.4f, .struggle = 0.5f },
    { .t = 25, .ease = EASE_LINE, .hands = 0.7f, .dance = 0.8f, .dancePhase = 5.1f, .struggle = 0.9f },
    { .t = 34, .ease = EASE_LINE, .bend = -0.1f, .hands = 0.4f, .dance = 0.8f, .dancePhase = 7.0f, .struggle = 1.2f, .ahead = 3 },
    { .t = 54, .ease = EASE_LINE, .dance = 0.95f, .dancePhase = 11.5f, .ahead = 3 },
    { .t = 56, .ease = EASE_LINE, .dance = 0.95f, .dancePhase = 12.0f, .ahead = 3 },
    END,
};
#define F(t, x) { t, 0, x, 0.2f, HIT_FLOOR }
#define S(t, h) { t, 0, h, 0.2f, HIT_SHOT }
static const HitKey sDanceHits[] = {
    F(5, -8), F(6.5f, 7), F(8, -5), F(9.5f, 9), F(11, -9), F(12.5f, 5), F(14, -7), F(15.5f, 8), F(17, -4), F(18.5f, 9), F(20, -8),
    S(24.5f, 38), { 26, 1, 44, 0.5f, HIT_SHOT, PART_ARM_A }, S(27, 40), { 28.5f, 1, 44, 0.5f, HIT_SHOT, PART_ARM_B }, S(29.5f, 46), { 31, 2, 54, 0.6f, HIT_SHOT, PART_HEAD }, S(32.2f, 40), { 34, 3, 38, 0.8f, HIT_SHOT, PART(7) },
    { 56, 3, 20, 0.7f, HIT_SHOT, PART_ALL },
};

// Keeps them up in the air
static const MoveKey sJuggle[] = {
    { RIFLE, FEET, .t = 0, .ahead = -36 },
    { RIFLE, .t = 4, .ahead = -26, .hip = 19, .leftFoot = { 3, 0, 2 }, .rightFoot = { -3, 4, -11 }, .gunPitch = 0.6f, .gunYaw = 0.6f },
    { RIFLE, .t = 6, .ease = EASE_IN, .ahead = -18, .hip = 21.5f, .lean = -0.4f, .pelvis = -0.3f, .leftFoot = { 2.5f, 0, 0 }, .rightFoot = { -1.5f, 21, 13 }, .gunPitch = 1.0f, .gunYaw = 0.7f, .look = -0.3f },
    { RIFLE, WIDE, .t = 11, .ahead = -30, .hip = 18.5f, .lean = -0.15f, .gunPitch = 0.9f, .look = -0.6f },
    { RIFLE, WIDE, .t = 18, .ahead = -30, .hip = 18.5f, .lean = -0.15f, .gunPitch = 1.05f, .look = -0.7f },
    { RIFLE, WIDE, .t = 27, .ahead = -30, .hip = 18.5f, .lean = -0.15f, .gunPitch = 0.98f, .look = -0.65f },
    { RIFLE, WIDE, .t = 38, .ahead = -30, .hip = 18.5f, .lean = -0.15f, .gunPitch = 1.08f, .look = -0.7f },
    { RIFLE, WIDE, .t = 41, .ahead = -30, .hip = 21, .lean = 0.0f, .gunPitch = 0.5f, .look = -0.6f },
    { RIFLE, WIDE, .t = 46, .ahead = -30, .hip = 21, .lean = 0.1f, .gunPitch = 0.05f, .look = 0.0f },
    { RIFLE, WIDE, .t = 48, .ahead = -30, .hip = 21, .lean = 0.1f, .gunPitch = 0.0f, .look = 0.05f },
    { RIFLE, FEET, .t = 59, .ahead = -31, .hip = 21.5f, .gunPitch = -0.45f, .look = 0.1f },
    END,
};
static const BodyKey sJuggleBody[] = {
    { .t = 0 }, { .t = 6 },
    { .t = 12, .ease = EASE_OUT, .up = 44, .ahead = 4, .limp = 0.8f, .struggle = 0.6f, .spin = -0.22f },
    { .t = 16, .up = 41, .ahead = 5, .limp = 0.9f, .struggle = 1.2f, .spin = -0.5f, .twist = 0.2f },
    { .t = 20, .up = 49, .ahead = 5, .limp = 0.9f, .struggle = 1.3f, .spin = -0.8f, .twist = 0.45f },
    { .t = 24, .up = 42, .ahead = 6, .limp = 0.9f, .struggle = 1.3f, .spin = -1.1f, .twist = 0.8f },
    { .t = 29, .up = 50, .ahead = 6, .limp = 0.9f, .struggle = 1.3f, .spin = -1.5f, .twist = 1.2f },
    { .t = 34, .up = 43, .ahead = 7, .limp = 0.9f, .struggle = 1.3f, .spin = -1.9f, .twist = 1.6f },
    { .t = 39, .ease = EASE_OUT, .up = 53, .ahead = 7, .limp = 0.9f, .struggle = 1.0f, .spin = -2.2f, .twist = 1.9f },
    { .t = 48, .ease = EASE_IN, .up = -2, .ahead = 7, .limp = 0.9f, .struggle = 0.4f, .spin = -2.5f, .twist = 2.0f },
    END,
};
static const HitKey sJuggleHits[] = {
    { 6, 3, 24, 0.5f, HIT_KICK }, S(12, -1), S(13.5f, -1), S(15, -1), S(16.5f, -1), S(18, -1), S(19.5f, -1), S(21, -1), S(22.5f, -1), S(24, -1), S(25.5f, -1), S(27, -1), S(28.5f, -1), S(30, -1), S(31.5f, -1), S(33, -1), S(34.5f, -1), S(36, -1), S(37.5f, -1),
    { 48, 5, -1, 1.0f, HIT_SHOT, PART_ALL },
};

// A grenade in the belly, and he doesn't look at explosions.
#define STROLL .hip = 21.8f, .right = { -6.0f, 1.0f, 8.5f }, .gunPitch = 2.88f, .gunYaw = -0.05f
static const MoveKey sDelivery[] = {
    { RIFLE, FEET, .t = 0, .ahead = -40 },
    { RIFLE, WIDE, .t = 5, .ease = EASE_IN, .ahead = -30, .hip = 19.5f, .lean = 0.25f, .right = { -2, -6.5f, 8 }, .gunPitch = 0.2f, .look = -0.2f },
    { RIFLE, WIDE, .t = 9, .ahead = -30, .hip = 19.5f, .lean = 0.25f, .right = { -2, -6.5f, 8 }, .gunPitch = 0.2f, .look = -0.2f },
    { RIFLE, WIDE, .t = 11, .ease = EASE_OUT, .ahead = -33, .hip = 20, .lean = -0.15f, .right = { -3, -5, 4 }, .gunPitch = 0.5f },
    { RIFLE, FEET, .t = 16, .ahead = -33, .hip = 21.5f, .gunPitch = -0.2f, .look = -0.2f, .tilt = 0.3f },
    { RIFLE, FEET, .t = 20, .ahead = -33, .hip = 21.5f, .gunPitch = -0.2f, .look = -0.2f, .tilt = 0.3f },
    { PISTOL, EVEN, .t = 25, .ahead = -34, .yaw = 0.5f, STROLL, .stride = 5 },
    { PISTOL, EVEN, .t = 44, .ease = EASE_LINE, .ahead = -76, .yaw = 0.5f, STROLL, .stride = 6, .steps = 3.5f, .left = { 7, -12, -2 } },
    { PISTOL, EVEN, .t = 46, .ease = EASE_LINE, .ahead = -80, .yaw = 0.5f, STROLL, .stride = 6, .steps = 3.85f, .lean = 0.25f, .left = { 11, -7, 2 }, .look = 0.2f },
    { PISTOL, EVEN, .t = 58, .ease = EASE_LINE, .ahead = -106, .yaw = 0.5f, STROLL, .stride = 6, .steps = 6.0f, .left = { 7, -12, -2 }, .look = -0.05f },
    END,
};
static const BodyKey sDeliveryBody[] = {
    { .t = 0 }, { .t = 4 },
    { .t = 5.5f, .bend = 0.3f, .limp = 0.2f },
    { .t = 7, .hands = 0.6f, .bend = 0.05f, .nod = 0.3f, .struggle = 0.5f },
    { .t = 9, .hands = 0.8f, .bend = 0.05f, .nod = 0.3f, .struggle = 0.5f },
    { .t = 11, .ease = EASE_OUT, .ahead = 5, .bend = 0.75f, .limp = 0.4f },
    { .t = 16, .ahead = 5, .bend = 0.1f, .limp = 0.4f, .nod = 0.6f },
    { .t = 24, .ahead = 5, .bend = 0.05f, .limp = 0.4f, .nod = 0.7f },
    { .t = 27, .ahead = 5, .hands = 1, .nod = -0.2f, .struggle = 1, .dance = 0.0f },
    { .t = 30, .ease = EASE_LINE, .ahead = 5, .hands = 1, .nod = 0.1f, .struggle = 1, .dance = 0.9f, .dancePhase = 0.6f },
    { .t = 45, .ease = EASE_LINE, .ahead = 5, .hands = 1, .nod = 0.1f, .struggle = 1, .dance = 1.0f, .dancePhase = 5.6f },
    END,
};
static const HitKey sDeliveryHits[] = { { 9, 2, 36, 0.3f, HIT_THUNK }, { 45, 5, 36, 1.3f, HIT_BOOM, PART_ALL } };

// Lights them, and warms his hands while they run around.
#define WARM .hip = 20.5f, .stow = 1.0f, .palms = 1.0f, .support = 0.0f, .turn = 0.0f, .lean = 0.12f, .right = { -4.8f, -2.2f, 10.2f }, .left = { 4.8f, -2.2f, 10.2f }
static const MoveKey sCandle[] = {
    { RIFLE, FEET, .t = 0, .ahead = -58 },
    { RIFLE, WIDE, .t = 4, .ahead = -58, HIPFIRE, .gunPitch = 0.2f },
    { RIFLE, WIDE, .t = 14, .ahead = -58, HIPFIRE, .gunPitch = 0.25f, .gunYaw = 0.08f },
    { RIFLE, FEET, .t = 18, .ahead = -58, .gunPitch = -0.2f, .tilt = 0.25f },
    { RIFLE, FEET, .t = 23, .ahead = -57, WARM, .palms = 0.0f, .right = { -9, 3, -3 }, .left = { 6, -8, 5 }, .stow = 0.6f, .face = 0.0f },
    { RIFLE, EVEN, .t = 27, .ahead = -54, WARM, .face = 0.2f },
    { RIFLE, EVEN, .t = 30, .ahead = -54, WARM, .face = -0.2f, .left = { 1.3f, -3.5f, 9.2f }, .right = { -1.3f, -3.5f, 9.6f } },
    { RIFLE, EVEN, .t = 32, .ahead = -54, WARM, .face = -0.2f, .left = { 1.1f, -2.4f, 9.6f }, .right = { -1.1f, -4.4f, 8.8f } },
    { RIFLE, EVEN, .t = 34, .ahead = -54, WARM, .face = 0.1f, .left = { 1.1f, -4.4f, 8.8f }, .right = { -1.1f, -2.4f, 9.6f } },
    { RIFLE, EVEN, .t = 36, .ahead = -54, WARM, .face = 0.2f, .left = { 1.1f, -2.4f, 9.6f }, .right = { -1.1f, -4.4f, 8.8f } },
    { RIFLE, EVEN, .t = 39, .ahead = -54, WARM, .face = 0.2f, .lean = 0.2f },
    { RIFLE, EVEN, .t = 54, .ahead = -54, WARM, .face = -0.1f, .lean = 0.2f, .tilt = 0.2f },
    { RIFLE, EVEN, .t = 58, .ahead = -54, WARM, .face = 0.0f, .look = 0.2f, .palms = 0.0f, .right = { -7, -12, 3 }, .left = { 7, -12, 3 } },
    { RIFLE, EVEN, .t = 70, .ahead = -54, WARM, .face = 0.0f, .look = 0.4f, .palms = 0.0f, .right = { -7, -12, 2 }, .left = { 7, -12, 2 } },
    END,
};
static const BodyKey sCandleBody[] = {
    { .t = 0 }, { .t = 6 },
    { .t = 8, .hands = 0.6f, .struggle = 0.5f, .bend = -0.1f },
    { .t = 14, .hands = 1, .struggle = 1.2f, .dance = 0.6f, .dancePhase = 1.5f, .yaw = 0 },
    { .t = 17, .ease = EASE_LINE, .hands = 1, .struggle = 1.2f, .dance = 1, .dancePhase = 2.5f, .yaw = -0.25f, .radius = 20 },
    { .t = 48, .ease = EASE_LINE, .hands = 1, .struggle = 1.4f, .dance = 1, .dancePhase = 13.5f, .yaw = -2.25f, .orbit = 2, .radius = 20 },
    { .t = 51, .hands = 1, .struggle = 0.8f, .dance = 0.3f, .dancePhase = 14.3f, .yaw = -2.0f, .orbit = 2.0f, .radius = 0 },
    { .t = 55, .ease = EASE_IN, .kneel = 1, .hands = 0.3f, .limp = 0.5f, .yaw = -2.0f, .orbit = 2 },
    { .t = 60, .kneel = 1, .limp = 0.8f, .bend = 0.4f, .nod = 0.4f, .yaw = -2.0f, .orbit = 2 },
    END,
};
static const HitKey sCandleHits[] = { { 60, 1, 24, 0.06f, HIT_ASH, PART_ALL } };

// Straight up. He puts his fingers in his ears, and they catch it.
#define PLUG .hip = 20.0f, .stow = 1.0f, .support = 0.0f, .turn = 0.0f, .lean = 0.2f, .right = { -6.6f, 5.2f, 1.5f }, .left = { 6.6f, 5.2f, 1.5f }
static const MoveKey sSky[] = {
    { RIFLE, FEET, .t = 0, .ahead = -46 },
    { RIFLE, WIDE, .t = 5, .ahead = -46, .hip = 19.8f, .lean = -0.15f, .right = { -3.5f, -7, 7 }, .gunPitch = 1.42f, .look = -0.7f },
    { RIFLE, WIDE, .t = 9, .ahead = -46, .hip = 19.4f, .lean = -0.15f, .right = { -3.5f, -8, 7 }, .gunPitch = 1.42f, .look = -0.8f },
    { RIFLE, WIDE, .t = 19, .ahead = -46, .hip = 20.5f, .lean = -0.15f, .right = { -3.5f, -7, 7 }, .gunPitch = 1.30f, .look = -0.9f },
    { RIFLE, FEET, .t = 24, .ahead = -47, .gunPitch = -0.3f, .right = { -4, -9, 6 }, .look = 0.0f, .tilt = 0.3f },
    { RIFLE, FEET, .t = 29, .ahead = -48, .gunPitch = -0.3f, .right = { -4, -9, 6 }, .look = -0.1f, .tilt = -0.2f },
    { RIFLE, EVEN, .t = 32, .ahead = -52, .hip = 21, .support = 0.0f, .turn = 0.0f, .face = 0.0f, .stow = 0.6f, .right = { -9, 3, -3 }, .left = { 7, -10, 3 }, .stride = 4 },
    { RIFLE, EVEN, .t = 42, .ease = EASE_LINE, .ahead = -72, .hip = 21.5f, .support = 0.0f, .turn = 0.0f, .face = 0.0f, .stow = 1.0f, .right = { -7, -11, 2 }, .left = { 7, -11, 2 }, .stride = 5, .steps = -2.0f, .look = -0.3f },
    { RIFLE, WIDE, .t = 47, .ahead = -72, PLUG, .face = 0.0f, .steps = -2.0f },
    { RIFLE, WIDE, .t = 57, .ahead = -72, PLUG, .face = 0.0f, .steps = -2.0f, .lean = 0.35f, .hip = 18.5f, .look = 0.3f },
    { RIFLE, WIDE, .t = 60, .ahead = -72, PLUG, .face = 0.0f, .steps = -2.0f, .lean = 0.4f, .hip = 17.5f, .look = 0.4f },
    { RIFLE, WIDE, .t = 62, .ease = EASE_OUT, .ahead = -75, PLUG, .face = 0.0f, .steps = -2.0f, .lean = -0.2f, .hip = 19.0f, .look = 0.1f },
    { RIFLE, EVEN, .t = 69, .ahead = -75, PLUG, .face = 0.3f, .steps = -2.0f, .lean = 0.05f, .hip = 21.5f, .look = -0.1f },
    { RIFLE, EVEN, .t = 74, .ahead = -75, .stow = 1.0f, .support = 0.0f, .turn = 0.0f, .face = -0.2f, .steps = -2.0f, .right = { -7, -11, 2 }, .left = { 7, -11, 2 }, .hip = 21.8f, .tilt = 0.25f },
    { RIFLE, EVEN, .t = 80, .ahead = -75, .stow = 1.0f, .support = 0.0f, .turn = 0.0f, .face = -0.2f, .steps = -2.0f, .right = { -7, -11, 2 }, .left = { 7, -11, 2 }, .hip = 21.8f, .tilt = 0.25f },
    END,
};
static const BodyKey sSkyBody[] = {
    { .t = 0 },
    { .t = 5, .hands = 0.5f, .struggle = 0.4f, .bend = -0.05f },
    { .t = 8, .hands = 0.7f, .struggle = 0.6f, .bend = -0.1f, .nod = -0.2f },
    { .t = 10, .hands = 1, .struggle = 1.0f, .bend = 0.25f, .nod = 0.3f },
    { .t = 16, .hands = 0.3f, .bend = -0.12f, .nod = -0.6f, .limp = 0.4f },
    { .t = 24, .hands = 0.0f, .bend = -0.12f, .nod = -0.65f, .limp = 0.5f },
    { .t = 28, .nod = 0.1f, .limp = 0.5f },
    { .t = 33, .nod = 0.1f, .limp = 0.5f, .yaw = 0.03f },
    { .t = 38, .bend = -0.12f, .nod = -0.6f, .limp = 0.4f },
    { .t = 44, .side = 3, .bend = -0.12f, .nod = -0.65f, .hands = 0.9f, .dance = 0.3f, .dancePhase = 1.0f },
    { .t = 48, .side = -3, .bend = -0.12f, .nod = -0.65f, .hands = 1, .dance = 0.3f, .dancePhase = 2.0f },
    { .t = 51, .bend = -0.1f, .nod = -0.6f, .hands = 1, .dancePhase = 2.5f },
    { .t = 53, .hands = 1, .bend = 0.12f, .kneel = 0.12f, .nod = 0.1f, .dancePhase = 2.5f },
    { .t = 56, .hands = 1, .bend = -0.05f, .nod = 0.0f, .dancePhase = 2.5f },
    { .t = 60, .hands = 1, .bend = -0.05f, .nod = -0.3f, .struggle = 0.5f, .dancePhase = 2.5f },
    END,
};
static const HitKey sSkyHits[] = { { 9, 1, 36, 0.3f, HIT_LOB }, { 52, 1, 60, 0.1f, HIT_CATCH }, { 61, 5, 56, 1.3f, HIT_BOOM, PART_ALL } };
#undef F
#undef S
// clang-format on
#pragma clang diagnostic pop

#define MOVE_DATA(name, gun, length) { name, name##Body, name##Hits, ARRAY_COUNT(name##Hits), gun, length }
static const MoveData sMoves[MOVE_MAX] = {
    MOVE_DATA(sNoLook, GUN_REVOLVER, 50.0f), MOVE_DATA(sFan, GUN_REVOLVER, 63.0f),  MOVE_DATA(sChin, GUN_SHOTGUN, 55.0f),
    MOVE_DATA(sHalves, GUN_SHOTGUN, 51.0f),  MOVE_DATA(sDance, GUN_AK, 67.0f),      MOVE_DATA(sJuggle, GUN_AK, 60.0f),
    MOVE_DATA(sDelivery, GUN_LAUNCHER, 62.0f), MOVE_DATA(sCandle, GUN_FLAMER, 71.0f),
    MOVE_DATA(sSky, GUN_LAUNCHER, 80.0f),
};

#define MOVE_MIDDLE 20.0f // Of Link, from his feet: what he turns around
#define FULL_TURN 6.2831853f

// The values at a moment in between two keys
static void MixKeys(const f32* keys, s32 count, f32 t, f32* out) {
    const f32* next;
    f32 k;
    s32 i;

    while ((keys[count] < END_TIME) && (t >= keys[count])) {
        keys += count;
    }
    next = keys + count;
    if ((next[0] >= END_TIME) || (t <= keys[0])) {
        next = keys;
    }
    k = (next == keys) ? 0.0f : ((t - keys[0]) / (next[0] - keys[0]));
    switch ((s32)next[1]) {
        case EASE_BOTH:
            k = k * k * (3.0f - (2.0f * k));
            break;
        case EASE_IN:
            k = k * k;
            break;
        case EASE_OUT:
            k = 1.0f - SQ(1.0f - k);
            break;
        default:
            break;
    }
    for (i = 0; i < count; i++) {
        out[i] = keys[i] + ((next[i] - keys[i]) * k);
    }
}

// Around the vertical, then over, then around itself
static void TurnFrame(Frame* frame, f32 yaw, f32 spin, f32 twist) {
    f32 sy = Math_SinF(yaw), cy = Math_CosF(yaw), sx = Math_SinF(spin), cx = Math_CosF(spin), st = Math_SinF(twist), ct = Math_CosF(twist);
    Vec3f side = { cy, 0.0f, -sy };
    Vec3f front = { sy * cx, -sx, cy * cx };
    Vec3f zero = { 0.0f, 0.0f, 0.0f };

    frame->y.x = sy * sx;
    frame->y.y = cx;
    frame->y.z = cy * sx;
    frame->x = zero;
    AddScaled(&frame->x, &side, ct);
    AddScaled(&frame->x, &front, -st);
    frame->z = zero;
    AddScaled(&frame->z, &side, st);
    AddScaled(&frame->z, &front, ct);
}

typedef struct {
    Vec3f pos; // His feet
    Frame turn;
    Vec3f hands[2]; // Left and right, seen from himself
    Vec3f gun;      // The same
    Frame gunTurn;
    f32 scale;
    f32 kick; // Right after a shot
} MovePose;

static const Vec3f sSupport[GUN_MAX] = {
    { 0.0f, 0.1f, 5.0f }, { 0.0f, -0.6f, 6.6f }, { 0.0f, 0.1f, 6.2f }, { 0.9f, -1.2f, 0.1f }, { 0.0f, -1.0f, 6.2f }
};
static const f32 sMuzzle[GUN_MAX][2] = { { 1.4f, 14.8f }, { 2.1f, 11.4f }, { 2.1f, 15.3f }, { 2.94f, 12.6f }, { 1.6f, 15.6f } };
static const f32 sKick[GUN_MAX] = { 0.07f, 0.25f, 0.30f, 0.30f, 0.0f };

static void TurnAxes(Vec3f* a, Vec3f* b, f32 angle) {
    f32 sin = Math_SinF(angle), cos = Math_CosF(angle);
    Vec3f old = *a;

    a->x = (old.x * cos) + (b->x * sin);
    a->y = (old.y * cos) + (b->y * sin);
    a->z = (old.z * cos) + (b->z * sin);
    b->x = (b->x * cos) - (old.x * sin);
    b->y = (b->y * cos) - (old.y * sin);
    b->z = (b->z * cos) - (old.z * sin);
}

static void PoseMove(const MoveData* move, f32 t, const MoveKey* key, Vec3s* joints, MovePose* pose) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_HUMAN];
    Frame waist, upper, first, second, end;
    Vec3f root = { 0.0f, 0.0f, 0.0f };
    Vec3f middle, front, grip;
    f32 pitch;
    s32 gun = move->gun;
    s32 i;

    TurnFrame(&pose->turn, key->yaw * FULL_TURN, key->spin * FULL_TURN, key->twist * FULL_TURN);
    middle.x = key->side;
    middle.y = key->up + MOVE_MIDDLE;
    middle.z = key->ahead;
    pose->pos = Offset(&middle, &pose->turn, 0.0f, -MOVE_MIDDLE, 0.0f);
    pose->kick = 0.0f;
    for (i = 0; i < move->hitCount; i++) {
        s32 type = (s32)move->hits[i].type;
        f32 k = 1.0f - ((t - move->hits[i].t) / ((gun == GUN_AK) ? 1.4f : 4.0f));

        if (((type == HIT_SHOT) || (type == HIT_FLOOR) || (type == HIT_THUNK) || (type == HIT_LOB)) && (t > move->hits[i].t) && (k > 0.0f)) {
            pose->kick = k * k;
        }
    }

    root.y = key->hip - (key->stride * 0.12f * (1.0f - Math_CosF(key->steps * FULL_TURN * 2.0f)));
    root.z = key->hipZ;
    waist.x.x = 0.0f;
    waist.x.y = -Math_CosF(key->pelvis);
    waist.x.z = -Math_SinF(key->pelvis);
    waist.z = sWorld.x;
    waist.y = Cross(&waist.z, &waist.x);
    upper.x.x = Math_SinF(key->roll);
    upper.x.y = Math_CosF(key->lean) * Math_CosF(key->roll);
    upper.x.z = Math_SinF(key->lean) * Math_CosF(key->roll);
    front.x = Math_SinF(key->turn);
    front.y = -Math_SinF(key->lean) * Math_CosF(key->turn);
    front.z = Math_CosF(key->lean) * Math_CosF(key->turn);
    MakeSquare(&front, &upper.x);
    upper.z = Cross(&upper.x, &front);
    upper.y = Cross(&upper.z, &upper.x);

    joints[JOINT_ROOT_POS].x = (s16)(root.x * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].y = (s16)(root.y * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].z = (s16)(root.z * 100.0f / shape->rootScale);
    joints[JOINT_ROOT].x = joints[JOINT_ROOT].y = joints[JOINT_ROOT].z = 0;
    joints[JOINT_LOWER] = joints[JOINT_ROOT];
    SetJoint(&joints[JOINT_WAIST], &sWorld, &waist);
    SetJoint(&joints[JOINT_UPPER], &sWorld, &upper);

    // The head: turned first, then down, then over
    end.x = front;
    end.z = upper.z;
    end.y = upper.x;
    TurnAxes(&end.x, &end.z, key->face);
    TurnAxes(&end.x, &end.y, -key->look);
    TurnAxes(&end.y, &end.z, key->tilt);
    end.y.x = -end.y.x;
    end.y.y = -end.y.y;
    end.y.z = -end.y.z;
    end.z = Cross(&end.x, &end.y);
    SetJoint(&joints[JOINT_HEAD], &upper, &end);

    // The gun: where his right hand should be, not turned along with his shoulders
    pose->scale = 1.5f * ((gun == GUN_REVOLVER) ? 0.78f : 1.0f);
    pitch = key->gunPitch + (pose->kick * sKick[gun]);
    pose->gunTurn.z.x = Math_SinF(key->gunYaw) * Math_CosF(pitch);
    pose->gunTurn.z.y = Math_SinF(pitch);
    pose->gunTurn.z.z = Math_CosF(key->gunYaw) * Math_CosF(pitch);
    pose->gunTurn.x.x = Math_CosF(key->gunYaw);
    pose->gunTurn.x.y = 0.0f;
    pose->gunTurn.x.z = -Math_SinF(key->gunYaw);
    pose->gunTurn.y = Cross(&pose->gunTurn.z, &pose->gunTurn.x);
    TurnAxes(&pose->gunTurn.x, &pose->gunTurn.y, key->gunRoll);
    grip = root;
    AddScaled(&grip, &upper.x, shape->shoulder.x);
    grip.x += key->right[0];
    grip.y += key->right[1];
    grip.z += key->right[2];
    AddScaled(&grip, &pose->gunTurn.z, -pose->kick * ((gun == GUN_AK) ? 1.0f : 2.2f));
    pose->gun = grip;

    for (i = 1; i >= 0; i--) {
        f32 side = (i == 0) ? 1.0f : -1.0f;
        s32 arm = (i == 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i == 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        const f32* foot = (i == 0) ? key->leftFoot : key->rightFoot;
        Vec3f from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to;
        Vec3f pole = { 0.0f, 0.0f, 0.0f };
        f32 held;
        f32 phase;

        AddScaled(&pole, &upper.z, side * 0.8f); // Elbows out and down
        AddScaled(&pole, &upper.x, -0.8f);
        AddScaled(&pole, &front, -0.35f);
        if (i == 1) {
            to = grip;
            held = 1.0f - key->stow;
            end.x = pose->gunTurn.y;
            end.y = pose->gunTurn.z;
        } else {
            Vec3f on;

            to = root;
            AddScaled(&to, &upper.x, shape->shoulder.x);
            to.x += key->left[0];
            to.y += key->left[1];
            to.z += key->left[2];
            held = MAX(key->support, key->hammer);
            on = sSupport[gun];
            on.z -= (gun == GUN_SHOTGUN) ? (key->pump * 2.2f) : 0.0f;
            if (key->hammer > 0.0f) {
                on.x = 0.8f;
                on.y = 4.2f - (pose->kick * 1.0f);
                on.z = 1.0f - (pose->kick * 5.0f);
            }
            on = Offset(&grip, &pose->gunTurn, on.x * pose->scale, on.y * pose->scale, on.z * pose->scale);
            AddScaled(&to, &to, -held);
            AddScaled(&to, &on, held);
            end.x = pose->gunTurn.z;
            end.y = to;
            AddScaled(&end.y, &from, -1.0f);
            Normalize(&end.y);
            AddScaled(&end.y, &pose->gunTurn.y, 0.35f);
        }
        if (held > 0.5f) {
            // To his wrist, and the hand itself is straight on the gun
            MakeSquare(&end.y, &end.x);
            end.z = Cross(&end.x, &end.y);
            AddScaled(&to, &end.y, -shape->hand);
            Bend(&from, &to, shape->upperArm, shape->forearm, &pole, -1.0f, &first, &second);
            SetJoint(&joints[arm + 2], &second, &end);
        } else {
            Vec3f fingers;

            // Fingers go on along the arm, or up when he warms his hands
            Bend(&from, &to, shape->upperArm, shape->forearm + (shape->hand * (1.0f - key->palms)), &pole, -1.0f, &first, &second);
            fingers = second.x;
            AddScaled(&fingers, &fingers, -key->palms);
            AddScaled(&fingers, &sWorld.y, key->palms);
            AddScaled(&fingers, &sWorld.z, key->palms * 0.2f);
            Normalize(&fingers);
            end.y = fingers;
            end.z = sWorld.x; // Palms to each other, or ahead
            AddScaled(&end.z, &end.z, -key->palms);
            AddScaled(&end.z, &sWorld.z, -side * key->palms);
            MakeSquare(&end.z, &end.y);
            end.x = Cross(&end.y, &end.z);
            SetJoint(&joints[arm + 2], &second, &end);
        }
        SetJoint(&joints[arm], &upper, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        pose->hands[i] = from;
        AddScaled(&pose->hands[i], &first.x, shape->upperArm);
        AddScaled(&pose->hands[i], &second.x, shape->forearm);
        AddScaled(&pose->hands[i], &end.y, shape->hand);
        if (i == 1) {
            // Never out of his hand when he can't reach that far
            AddScaled(&grip, &grip, -1.0f);
            AddScaled(&grip, &pose->hands[1], 1.0f);
            pose->gun = grip;
        }

        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        phase = (key->steps + ((i == 0) ? 0.0f : 0.5f)) * FULL_TURN;
        to.x = foot[0];
        to.y = foot[1] + shape->sole + (key->stride * 0.5f * MAX(Math_CosF(phase), 0.0f));
        to.z = foot[2] + (key->stride * Math_SinF(phase));
        pole = waist.y;
        AddScaled(&pole, &pole, -2.0f);
        pole.x += side * 0.25f;
        Bend(&from, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&joints[leg], &waist, &first);
        SetJoint(&joints[leg + 1], &first, &second);
        phase = CLAMP(foot[1] * 0.08f, 0.0f, 0.8f); // Toes up when his foot is
        end.x.x = side * 0.25f;
        end.x.y = phase;
        end.x.z = 1.0f;
        Normalize(&end.x);
        end.y.x = 0.0f;
        end.y.y = -1.0f;
        end.y.z = 0.0f;
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        SetJoint(&joints[leg + 2], &second, &end);
    }
    // Around his finger
    TurnAxes(&pose->gunTurn.y, &pose->gunTurn.z, key->twirl * FULL_TURN);
    if (key->stow > 0.0f) {
        // Across his back
        Frame back;
        Vec3f at = Offset(&root, &upper, 1.5f, (gun == GUN_FLAMER) ? -9.0f : -7.0f, -4.0f);

        back.z = upper.x;
        AddScaled(&back.z, &upper.z, 0.75f);
        Normalize(&back.z);
        back.x = upper.y;
        MakeSquare(&back.x, &back.z);
        AddScaled(&pose->gun, &pose->gun, -key->stow);
        AddScaled(&pose->gun, &at, key->stow);
        AddScaled(&pose->gunTurn.z, &pose->gunTurn.z, -key->stow);
        AddScaled(&pose->gunTurn.z, &back.z, key->stow);
        Normalize(&pose->gunTurn.z);
        AddScaled(&pose->gunTurn.x, &pose->gunTurn.x, -key->stow);
        AddScaled(&pose->gunTurn.x, &back.x, key->stow);
        MakeSquare(&pose->gunTurn.x, &pose->gunTurn.z);
        pose->gunTurn.y = Cross(&pose->gunTurn.z, &pose->gunTurn.x);
    }
}

static Vec3f ToWorld(const MovePose* pose, const Vec3f* point) {
    return Offset(&pose->pos, &pose->turn, point->x, point->y, point->z);
}

static Vec3f TurnOnly(const Frame* turn, const Vec3f* dir) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };

    return Offset(&zero, turn, dir->x, dir->y, dir->z);
}

// Where the victim is. Everything about their body turns around its middle.
static void PoseVictim(const BodyKey* key, f32 height, Vec3f* pos, Frame* turn) {
    Vec3f middle;
    f32 half = height * 0.5f;
    f32 hop = Math_SinF(key->dancePhase * FULL_TURN);

    TurnFrame(turn, (key->yaw + 0.5f) * FULL_TURN, key->spin * FULL_TURN, key->twist * FULL_TURN);
    middle.x = key->side + (key->radius * Math_SinF(key->orbit * FULL_TURN));
    middle.y = key->up + half + (key->dance * 4.0f * SQ(hop));
    middle.z = key->ahead + (key->radius * (1.0f - Math_CosF(key->orbit * FULL_TURN)));
    *pos = Offset(&middle, turn, 0.0f, -half, 0.0f);
}

#endif
