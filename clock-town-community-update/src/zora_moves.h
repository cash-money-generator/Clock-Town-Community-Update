#ifndef ZORA_MOVES_H
#define ZORA_MOVES_H

#include "vehicle_body.h"

// How the Zora moves during the executions, and how the victim does. Frames are updates, of which there are 20 in a second.
// Everything is seen from the victim's place on the floor: ahead is where the Zora looks at first.

typedef enum { MOVE_DRILL, MOVE_UPPERCUT, MOVE_SUPLEX, MOVE_SKY_KICK, MOVE_GUITAR, MOVE_ELECTRIC, MOVE_MAX } Move;
typedef enum { EASE_LINE, EASE_BOTH, EASE_IN, EASE_OUT } EaseType; // How it gets to a key from the one before

typedef struct {
    f32 t;
    f32 ease;
    f32 side, up, ahead;    // Of his feet, when he stands
    f32 yaw, spin, twist;   // In full turns: around the vertical, over his head, and around himself
    f32 hip, hipZ;          // Height and place of his waist
    f32 pelvis, lean;       // Forward, in radians
    f32 turn, roll, look;   // Shoulders to his left, over to his left, head down
    f32 left[3], right[3];  // Hands from the middle of his shoulders: left, up, front
    f32 leftFoot[3], rightFoot[3]; // Left, up, front
    f32 point;              // 0 to 1, his toes
    f32 fins;               // 0 folded, 1 open
} MoveKey;

typedef struct {
    f32 t;
    f32 ease;
    f32 side, up, ahead;
    f32 yaw, spin, twist;
    f32 kneel;
    f32 limp;     // 0 to 1, how much the limbs hang
    f32 struggle; // How much they shake
    f32 hold;     // 0 to 1, how much he has them
    f32 grip;     // How far up on him
} BodyKey;

typedef struct {
    f32 t;
    f32 freeze; // Updates that everything stands still for
    f32 height;
    f32 power;  // 1 is the last one: everything comes off
} HitKey;

typedef struct {
    const MoveKey* keys;
    const BodyKey* body;
    const HitKey* hits;
    s32 hitCount;
    f32 length;
} MoveData;

#define KEY_VALUES(type) ((s32)(sizeof(type) / sizeof(f32)))
#define END_TIME 999.0f

// clang-format off
#define GUARD_ARMS { 9.0f, -8.0f, 13.0f }, { -8.0f, -9.0f, 11.0f }
#define GUARD_LEGS { 6.0f, 0.0f, 5.0f }, { -6.0f, 0.0f, -5.0f }
#define CROSSED_ARMS { -6.0f, -9.0f, 10.0f }, { 6.0f, -7.0f, 11.5f }

static const MoveKey sDrill[] = {
    //  t     ease       side up     ahead    yaw   spin   twist  hip    hipZ  pelv.  lean   turn   roll  look   hands                                          feet                                           toes  fins
    {  0.0f, EASE_LINE,  0, 0.0f,  -30.0f,  0.0f, 0.0f,  0.0f,  34.0f, 0.0f, 0.05f, 0.15f, 0.0f,  0.0f, 0.1f,  GUARD_ARMS,                                     GUARD_LEGS,                                     0.0f, 0.0f },
    {  3.0f, EASE_OUT,   0, 0.0f,  -30.0f,  0.0f, 0.0f,  0.0f,  21.0f, -5.0f, 0.5f, 0.85f, 0.0f,  0.0f, -0.5f, { 13.0f, -14.0f, -13.0f }, { -13.0f, -14.0f, -13.0f }, { 6.0f, 0.0f, 2.0f }, { -6.0f, 0.0f, -2.0f }, 0.0f, 0.3f },
    {  5.0f, EASE_IN,    0, 10.0f, -26.0f,  0.0f, 0.02f, 0.0f,  36.0f, 0.0f, 0.0f, -0.1f, 0.0f,  0.0f, -0.4f, { 8.0f, 20.0f, 8.0f }, { -8.0f, 20.0f, 8.0f }, { 4.0f, 0.0f, -2.0f }, { -4.0f, 1.0f, -6.0f }, 1.0f, 0.6f },
    {  8.0f, EASE_LINE,  0, 72.0f, -11.0f,  0.0f, 0.20f, 0.0f,  32.0f, -3.0f, 0.5f, 0.5f, 0.0f,  0.0f, 0.4f,  { 16.0f, 4.0f, 14.0f }, { -16.0f, 4.0f, 14.0f }, { 5.0f, 12.0f, 8.0f }, { -5.0f, 12.0f, 8.0f }, 1.0f, 1.0f },
    { 11.0f, EASE_OUT,   0, 104.0f, 0.0f,   0.0f, 0.50f, 0.0f,  35.0f, 0.0f, 0.0f, 0.0f, 0.0f,  0.0f, -0.6f, { 28.0f, 3.0f, 3.0f }, { -28.0f, 3.0f, 3.0f }, { 3.0f, 0.0f, 0.0f }, { -3.0f, 0.0f, 0.0f }, 1.0f, 1.3f },
    { 13.0f, EASE_LINE,  0, 106.0f, 0.0f,   0.0f, 0.50f, 0.25f, 35.5f, 0.0f, 0.0f, 0.0f, 0.0f,  0.0f, -0.6f, { 25.0f, 14.0f, 2.0f }, { -25.0f, 14.0f, 2.0f }, { 2.5f, 0.0f, 0.0f }, { -2.5f, 0.0f, 0.0f }, 1.0f, 1.4f },
    { 17.0f, EASE_IN,    0, 58.0f,  0.0f,   0.0f, 0.50f, 1.50f, 36.0f, 0.0f, 0.0f, 0.0f, 0.0f,  0.0f, -0.3f, { 5.0f, 23.0f, 1.0f }, { -5.0f, 23.0f, 1.0f }, { 2.2f, 0.0f, 0.0f }, { -2.2f, 0.0f, 0.0f }, 1.0f, 1.5f },
    { 25.0f, EASE_LINE,  0, 14.0f,  0.0f,   0.0f, 0.50f, 4.50f, 36.0f, 0.0f, 0.0f, 0.0f, 0.0f,  0.0f, -0.3f, { 5.0f, 23.0f, 1.0f }, { -5.0f, 23.0f, 1.0f }, { 2.2f, 0.0f, 0.0f }, { -2.2f, 0.0f, 0.0f }, 1.0f, 1.5f },
    { 27.0f, EASE_OUT,   0, 6.0f,   1.0f,   0.0f, 0.52f, 4.50f, 34.0f, 0.0f, 0.2f, 0.1f, 0.0f,  0.0f, -0.3f, { 11.0f, 16.0f, 4.0f }, { -11.0f, 16.0f, 4.0f }, { 4.0f, 5.0f, 6.0f }, { -4.0f, 6.0f, 2.0f }, 1.0f, 1.2f },
    { 31.0f, EASE_LINE,  0, 34.0f, 26.0f,   0.0f, 0.76f, 4.50f, 31.0f, -2.0f, 0.5f, 0.5f, 0.0f,  0.0f, 0.3f, { 18.0f, 0.0f, 10.0f }, { -18.0f, 0.0f, 10.0f }, { 5.0f, 12.0f, 7.0f }, { -5.0f, 12.0f, 7.0f }, 1.0f, 0.6f },
    { 35.0f, EASE_IN,    0, 0.0f,  44.0f,   0.0f, 1.00f, 4.50f, 25.0f, -4.0f, 0.3f, 0.5f, 0.0f,  0.0f, -0.3f, { 21.0f, -8.0f, 2.0f }, { -21.0f, -8.0f, 2.0f }, { 8.0f, 0.0f, 6.0f }, { -8.0f, 0.0f, -6.0f }, 0.0f, 0.3f },
    { 40.0f, EASE_BOTH,  0, 0.0f,  44.0f,   0.0f, 1.00f, 4.50f, 34.0f, 0.0f, 0.05f, 0.1f, 0.0f,  0.0f, 0.1f, GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sDrillBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0, 0 },
    { 17.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.1f, 0, 0 },
    { 18.0f, EASE_LINE, 0, 0, 0, 0, -0.02f, 0, 1.0f, 0.8f, 1.0f, 0, 0 },
    { 25.0f, EASE_LINE, 0, -9.0f, 0, 0, -0.03f, 0.1f, 1.0f, 0.8f, 1.4f, 0, 0 },
    { END_TIME },
};
static const HitKey sDrillHits[] = {
    { 17.5f, 2.0f, 44.0f, 0.3f }, { 19.5f, 2.0f, 36.0f, 0.4f }, { 21.5f, 2.0f, 26.0f, 0.5f }, { 23.5f, 2.0f, 16.0f, 0.6f }, { 25.0f, 5.0f, 8.0f, 1.0f },
};

static const MoveKey sUpper[] = {
    {  0.0f, EASE_LINE,  0, 0.0f, -30.0f,  0.0f, 0.0f, 0.0f,   34.0f, 0.0f, 0.05f, 0.15f, 0.0f, 0.0f, 0.1f,   GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    {  4.0f, EASE_OUT,   0, 0.0f, -17.0f,  0.0f, 0.0f, -0.12f, 15.0f, -4.0f, 0.5f, 0.75f, -0.8f, 0.0f, -0.7f, { 1.0f, -12.0f, 15.0f }, { -15.0f, -13.0f, -9.0f }, { 8.0f, 0.0f, 9.0f }, { -8.0f, 1.0f, -10.0f }, 0.0f, 0.8f },
    {  5.5f, EASE_IN,    0, 0.0f, -16.0f,  0.0f, 0.0f, 0.25f,  20.0f, -2.0f, 0.3f, 0.4f, 0.0f, 0.0f, -0.4f,   { 25.0f, -12.0f, 6.0f }, { -25.0f, -9.0f, 4.0f }, { 7.0f, 0.0f, 3.0f }, { -7.0f, 0.0f, -4.0f }, 0.3f, 1.3f },
    {  8.0f, EASE_LINE,  0, 8.0f, -15.0f,  0.0f, 0.0f, 1.15f,  34.0f, 0.0f, 0.0f, 0.1f, 0.0f, 0.1f, -0.3f,    { 28.0f, -4.0f, 3.0f }, { -28.0f, 0.0f, 3.0f }, { 3.0f, 0.0f, 1.0f }, { -3.0f, 2.0f, -2.0f }, 1.0f, 1.4f },
    { 16.0f, EASE_OUT,   0, 66.0f, -13.0f, 0.0f, 0.0f, 4.0f,   36.0f, 0.0f, 0.0f, -0.1f, 0.0f, 0.2f, -0.5f,   { 26.0f, -7.0f, 4.0f }, { -9.0f, 22.0f, 5.0f }, { 2.5f, 0.0f, 0.0f }, { -2.5f, 8.0f, 4.0f }, 1.0f, 1.5f },
    { 19.0f, EASE_OUT,   0, 71.0f, -14.0f, 0.0f, 0.0f, 4.15f,  35.0f, 0.0f, 0.0f, -0.15f, 0.0f, 0.2f, -0.5f,  { 26.0f, -5.0f, 0.0f }, { -9.0f, 22.0f, 5.0f }, { 4.0f, 3.0f, -3.0f }, { -4.0f, 12.0f, 8.0f }, 1.0f, 1.4f },
    { 25.0f, EASE_IN,    0, 0.0f, -18.0f,  0.0f, 0.0f, 4.0f,   21.0f, -4.0f, 0.4f, 0.75f, 0.0f, 0.0f, 0.2f,   { 25.0f, -4.0f, -8.0f }, { -25.0f, -4.0f, -8.0f }, { 9.0f, 0.0f, 9.0f }, { -9.0f, 0.0f, -10.0f }, 0.0f, 1.0f },
    { 30.0f, EASE_LINE,  0, 0.0f, -18.0f,  0.0f, 0.0f, 4.0f,   21.0f, -4.0f, 0.4f, 0.70f, 0.0f, 0.0f, 0.3f,   { 25.0f, -5.0f, -8.0f }, { -25.0f, -5.0f, -8.0f }, { 9.0f, 0.0f, 9.0f }, { -9.0f, 0.0f, -10.0f }, 0.0f, 0.8f },
    { 36.0f, EASE_BOTH,  0, 0.0f, -18.0f,  0.0f, 0.0f, 4.0f,   34.0f, 0.0f, 0.05f, 0.1f, 0.0f, 0.0f, 0.1f,    GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sUpperBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0, 0 },
    {  6.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.2f, 0, 0 },
    {  9.0f, EASE_LINE, 0, 6.0f, 2.0f, 0, -0.04f, 0.1f, 0.4f, 0.6f, 0.9f, 0, 0 },
    { 16.0f, EASE_OUT,  0, 58.0f, 3.0f, 0, -0.08f, 0.7f, 0.0f, 0.8f, 1.0f, 0, 0 },
    { 18.0f, EASE_OUT,  0, 64.0f, 4.0f, 0, -0.10f, 0.8f, 0.0f, 0.8f, 0.8f, 0, 0 },
    { END_TIME },
};
static const HitKey sUpperHits[] = {
    { 6.5f, 2.0f, 12.0f, 0.3f }, { 9.0f, 2.0f, 34.0f, 0.4f }, { 11.5f, 2.0f, 66.0f, 0.5f }, { 14.0f, 2.0f, 92.0f, 0.6f }, { 16.5f, 5.0f, 104.0f, 1.0f },
};

static const MoveKey sSuplex[] = {
    {  0.0f, EASE_LINE,  0, 0.0f, -30.0f,      0.0f,  0.0f, 0.0f, 34.0f, 0.0f, 0.05f, 0.15f, 0.0f, 0.0f, 0.1f,   GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    {  2.0f, EASE_OUT,   6.0f, 0.0f, -27.0f,   0.05f, 0.0f, 0.0f, 26.0f, -2.0f, 0.3f, 0.7f, 0.0f, 0.2f, -0.2f,   { 12.0f, -10.0f, 10.0f }, { -12.0f, -10.0f, 6.0f }, { 9.0f, 0.0f, 9.0f }, { -6.0f, 1.0f, -11.0f }, 0.0f, 0.0f },
    {  4.5f, EASE_LINE,  27.0f, 0.0f, -2.0f,  -0.10f, 0.0f, 0.0f, 25.0f, -2.0f, 0.3f, 0.7f, -0.3f, -0.3f, 0.0f,  { 14.0f, -8.0f, 8.0f }, { -14.0f, -8.0f, 10.0f }, { 6.0f, 1.0f, -11.0f }, { -9.0f, 0.0f, 9.0f }, 0.0f, 0.0f },
    {  7.0f, EASE_OUT,   0.0f, 0.0f, 16.0f,   -0.50f, 0.0f, 0.0f, 28.0f, -3.0f, 0.3f, 0.5f, 0.0f, 0.0f, 0.2f,    { 15.0f, -13.0f, 13.0f }, { -15.0f, -13.0f, 13.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, -3.0f }, 0.0f, 0.0f },
    {  9.0f, EASE_BOTH,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 24.0f, -4.0f, 0.3f, 0.35f, 0.0f, 0.0f, 0.3f,   { 2.0f, -14.0f, 19.0f }, { -2.0f, -17.0f, 19.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.0f, 0.0f },
    { 11.0f, EASE_IN,    0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 35.0f, 2.0f, -0.2f, -0.35f, 0.0f, 0.0f, -0.3f, { 2.0f, -12.0f, 19.0f }, { -2.0f, -15.0f, 19.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.0f, 0.0f },
    { 13.0f, EASE_LINE,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 32.0f, 1.0f, -0.7f, -1.35f, 0.0f, 0.0f, -0.6f, { 2.0f, -12.0f, 19.0f }, { -2.0f, -15.0f, 19.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.2f, 0.0f },
    { 15.0f, EASE_LINE,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 22.0f, -7.0f, -1.2f, -2.55f, 0.0f, 0.0f, -0.6f, { 2.0f, -12.0f, 19.0f }, { -2.0f, -15.0f, 19.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.3f, 0.0f },
    { 20.0f, EASE_LINE,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 22.0f, -7.0f, -1.2f, -2.50f, 0.0f, 0.0f, -0.6f, { 13.0f, 5.0f, 17.0f }, { -13.0f, 5.0f, 17.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.3f, 0.0f },
    { 25.0f, EASE_BOTH,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 27.0f, -1.0f, -0.2f, 0.3f, 0.0f, 0.0f, 0.1f,   { 17.0f, -5.0f, 12.0f }, { -17.0f, -5.0f, 12.0f }, { 9.0f, 0.0f, 3.0f }, { -9.0f, 0.0f, 0.0f }, 0.0f, 0.0f },
    { 31.0f, EASE_BOTH,  0.0f, 0.0f, 15.0f,   -0.50f, 0.0f, 0.0f, 34.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,     { 11.0f, -20.0f, 5.0f }, { -11.0f, -20.0f, 5.0f }, { 7.0f, 0.0f, 3.0f }, { -7.0f, 0.0f, -2.0f }, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sSuplexBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0.0f, -4.0f },
    {  7.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.2f, 0.0f, -4.0f },
    {  9.0f, EASE_BOTH, 0, 0, 0, 0, 0, 0, 0.2f, 0.3f, 0.6f, 1.0f, 2.0f },
    { 11.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 0.0f, 0.3f, 0.8f, 1.0f, 3.0f },
    { 15.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 0.0f, 0.3f, 0.6f, 1.0f, 7.0f },
    { END_TIME },
};
static const HitKey sSuplexHits[] = { { 15.0f, 6.0f, 6.0f, 1.0f } };

static const MoveKey sSky[] = {
    {  0.0f, EASE_LINE,  0, 0.0f, -30.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.05f, 0.15f, 0.0f, 0.0f, 0.1f,    GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    {  2.5f, EASE_OUT,   0, 0.0f, -21.0f,  0.0f, 0.0f, 0.0f, 25.0f, -2.0f, 0.2f, 0.5f, 0.2f, 0.0f, 0.0f,     { 6.0f, -8.0f, 14.0f }, { -17.0f, -9.0f, -7.0f }, { 5.0f, 0.0f, 4.0f }, { -6.0f, 3.0f, -17.0f }, 0.3f, 0.0f },
    {  4.0f, EASE_IN,    0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 33.0f, -2.0f, -0.4f, -0.45f, 0.0f, 0.0f, 0.0f,  { 18.0f, -10.0f, 0.0f }, { -18.0f, -12.0f, -4.0f }, { 4.0f, 0.0f, 0.0f }, { -2.0f, 41.0f, 17.0f }, 0.3f, 0.0f },
    {  6.0f, EASE_OUT,   0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 35.0f, -3.0f, -0.7f, -0.75f, 0.0f, 0.0f, 0.0f,  { 18.0f, -12.0f, -3.0f }, { -18.0f, -14.0f, -5.0f }, { 3.0f, 0.0f, -1.0f }, { -2.0f, 59.0f, 7.0f }, 0.8f, 0.0f },
    { 10.0f, EASE_BOTH,  0, 0.0f, -20.0f,  0.05f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.4f,    { 12.0f, -17.0f, 6.0f }, { -12.0f, -17.0f, 6.0f }, { 5.0f, 0.0f, 0.0f }, { -5.0f, 0.0f, 3.0f }, 0.0f, 0.0f },
    { 13.5f, EASE_BOTH,  0, 0.0f, -20.0f,  0.5f, 0.0f, 0.0f, 35.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,      CROSSED_ARMS, { 6.0f, 0.0f, 1.0f }, { -6.0f, 0.0f, -1.0f }, 0.0f, 0.0f },
    { 21.0f, EASE_LINE,  0, 0.0f, -20.0f,  0.5f, 0.0f, 0.0f, 35.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.15f,     CROSSED_ARMS, { 6.0f, 0.0f, 1.0f }, { -6.0f, 0.0f, -1.0f }, 0.0f, 0.0f },
    { 22.5f, EASE_OUT,   0, 0.0f, -20.0f,  0.57f, 0.0f, 0.0f, 30.0f, 0.0f, 0.1f, 0.2f, 0.7f, 0.0f, 0.1f,     { 12.0f, -9.0f, 10.0f }, { -13.0f, -9.0f, 9.0f }, { 5.0f, 0.0f, 1.0f }, { -6.0f, 1.0f, -7.0f }, 0.0f, 0.0f },
    { 25.0f, EASE_IN,    0, 0.0f, -20.0f,  0.98f, 0.0f, 0.0f, 34.5f, -2.0f, -0.3f, -0.5f, 0.3f, -0.35f, 0.3f, { 20.0f, -8.0f, -5.0f }, { -20.0f, -8.0f, 0.0f }, { 3.0f, 0.0f, 0.0f }, { -1.0f, 50.0f, 22.0f }, 0.9f, 0.0f },
    { 26.0f, EASE_LINE,  0, 0.0f, -20.0f,  1.15f, 0.0f, 0.0f, 34.5f, -2.0f, -0.3f, -0.45f, 0.3f, -0.35f, 0.3f, { 20.0f, -8.0f, -5.0f }, { -20.0f, -8.0f, 0.0f }, { 3.0f, 0.0f, 0.0f }, { -1.0f, 47.0f, 22.0f }, 0.9f, 0.0f },
    { 29.0f, EASE_OUT,   0, 0.0f, -20.0f,  1.5f, 0.0f, 0.0f, 31.0f, 0.0f, 0.05f, 0.1f, 0.0f, 0.0f, 0.1f,      { 14.0f, -14.0f, 7.0f }, { -14.0f, -14.0f, 7.0f }, { 7.0f, 0.0f, 3.0f }, { -7.0f, 0.0f, -3.0f }, 0.0f, 0.0f },
    { 33.0f, EASE_BOTH,  0, 0.0f, -20.0f,  1.5f, 0.0f, 0.0f, 35.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.1f,      CROSSED_ARMS, { 6.0f, 0.0f, 1.0f }, { -6.0f, 0.0f, -1.0f }, 0.0f, 0.0f },
    { 40.0f, EASE_LINE,  0, 0.0f, -20.0f,  1.5f, 0.0f, 0.0f, 35.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.1f,      CROSSED_ARMS, { 6.0f, 0.0f, 1.0f }, { -6.0f, 0.0f, -1.0f }, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sSkyBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0, 0 },
    {  4.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.2f, 0, 0 },
    {  5.0f, EASE_LINE, 0, 32.0f, 0, 0, -0.10f, 0.0f, 0.3f, 0.7f, 0.5f, 0, 0 },
    { 14.0f, EASE_OUT,  0, 250.0f, 0, 0, -1.10f, 0.3f, 0.0f, 0.8f, 0.7f, 0, 0 },
    { 25.0f, EASE_IN,   0, 24.0f, 2.0f, 0, -2.25f, 0.7f, 0.0f, 0.8f, 0.9f, 0, 0 },
    { END_TIME },
};
static const HitKey sSkyHits[] = { { 4.0f, 3.0f, 40.0f, 0.4f }, { 25.0f, 7.0f, 54.0f, 1.0f } };

static const MoveKey sGuitar[] = {
    {  0.0f, EASE_LINE,  0, 0.0f, -32.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.05f, 0.15f, 0.0f, 0.0f, 0.1f,    GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    {  2.0f, EASE_OUT,   0, 0.0f, -35.0f,  0.0f, 0.0f, 0.0f, 33.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.4f,      { 19.0f, -9.0f, 12.0f }, { -7.0f, -13.0f, 14.0f }, { 9.0f, 0.0f, 5.0f }, { -9.0f, 0.0f, -4.0f }, 0.0f, 0.0f },
    {  4.0f, EASE_LINE,  0, 0.0f, -35.0f,  0.0f, 0.0f, 0.0f, 30.0f, 2.0f, -0.25f, -0.4f, 0.1f, 0.1f, -0.4f,  { 19.0f, -6.0f, 12.0f }, { -6.0f, -20.0f, 12.0f }, { 11.0f, 0.0f, 7.0f }, { -10.0f, 0.0f, -5.0f }, 0.0f, 0.0f },
    {  5.5f, EASE_LINE,  0, 0.0f, -35.0f,  0.0f, 0.0f, 0.0f, 31.0f, 2.0f, -0.25f, -0.35f, 0.1f, 0.1f, -0.2f, { 18.0f, -6.0f, 12.0f }, { -7.0f, -12.0f, 13.0f }, { 11.0f, 0.0f, 7.0f }, { -10.0f, 0.0f, -5.0f }, 0.0f, 0.0f },
    {  7.0f, EASE_LINE,  0, 0.0f, -35.0f,  0.0f, 0.0f, 0.0f, 30.0f, 2.0f, -0.25f, -0.45f, 0.1f, 0.1f, -0.5f, { 19.0f, -5.0f, 12.0f }, { -6.0f, -20.0f, 12.0f }, { 11.0f, 0.0f, 7.0f }, { -10.0f, 0.0f, -5.0f }, 0.0f, 0.0f },
    {  9.5f, EASE_BOTH,  0, 0.0f, -36.0f,  0.0f, 0.0f, 0.0f, 29.0f, 0.0f, 0.0f, -0.1f, -0.5f, 0.0f, 0.0f,    { 3.0f, 4.0f, 17.0f }, { -6.0f, 9.0f, 14.0f }, { 9.0f, 0.0f, 8.0f }, { -9.0f, 0.0f, -7.0f }, 0.0f, 0.0f },
    { 12.0f, EASE_OUT,   0, 5.0f, -37.0f,  0.0f, 0.0f, 0.0f, 36.0f, 2.0f, -0.2f, -0.5f, 0.0f, 0.0f, 0.2f,    { 2.0f, 19.0f, 3.0f }, { -3.0f, 20.0f, -5.0f }, { 6.0f, 0.0f, 7.0f }, { -6.0f, 2.0f, -9.0f }, 0.7f, 0.0f },
    { 13.5f, EASE_LINE,  0, 8.0f, -36.0f,  0.0f, 0.0f, 0.0f, 35.0f, 2.0f, -0.2f, -0.5f, 0.0f, 0.0f, 0.3f,    { 2.0f, 19.0f, 2.0f }, { -3.0f, 19.0f, -6.0f }, { 6.0f, 2.0f, 8.0f }, { -6.0f, 5.0f, -9.0f }, 0.7f, 0.0f },
    { 16.0f, EASE_IN,    0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 30.0f, -2.0f, 0.25f, 0.35f, 0.0f, 0.0f, 0.0f,    { 2.0f, 3.0f, 15.0f }, { -3.0f, 8.0f, 20.0f }, { 9.0f, 0.0f, 10.0f }, { -9.0f, 0.0f, -9.0f }, 0.0f, 0.0f },
    { 17.5f, EASE_OUT,   0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 22.0f, -5.0f, 0.6f, 0.95f, 0.0f, 0.0f, -0.5f,   { 2.0f, -14.0f, 12.0f }, { -3.0f, -13.0f, 19.0f }, { 9.0f, 0.0f, 10.0f }, { -9.0f, 0.0f, -9.0f }, 0.0f, 0.0f },
    { 22.0f, EASE_LINE,  0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 23.0f, -5.0f, 0.6f, 0.85f, 0.0f, 0.0f, -0.4f,   { 2.0f, -14.0f, 12.0f }, { -3.0f, -13.0f, 19.0f }, { 9.0f, 0.0f, 10.0f }, { -9.0f, 0.0f, -9.0f }, 0.0f, 0.0f },
    { 26.0f, EASE_BOTH,  0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f,      { 7.0f, -7.0f, 15.0f }, { -13.0f, -19.0f, 4.0f }, { 7.0f, 0.0f, 4.0f }, { -7.0f, 0.0f, -4.0f }, 0.0f, 0.0f },
    { 30.0f, EASE_LINE,  0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.4f,      { 7.0f, -6.0f, 15.0f }, { -13.0f, -19.0f, 4.0f }, { 7.0f, 0.0f, 4.0f }, { -7.0f, 0.0f, -4.0f }, 0.0f, 0.0f },
    { 32.5f, EASE_IN,    0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, -0.05f, 0.3f, 0.0f, 0.0f,    { 13.0f, 14.0f, -5.0f }, { -13.0f, -19.0f, 4.0f }, { 7.0f, 0.0f, 4.0f }, { -7.0f, 0.0f, -4.0f }, 0.0f, 0.0f },
    { 39.0f, EASE_BOTH,  0, 0.0f, -34.0f,  0.0f, 0.0f, 0.0f, 34.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,      { 11.0f, -20.0f, 4.0f }, { -11.0f, -20.0f, 4.0f }, { 7.0f, 0.0f, 3.0f }, { -7.0f, 0.0f, -3.0f }, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sGuitarBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0, 0 },
    { 16.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.3f, 0, 0 },
    { 17.0f, EASE_LINE, 0, -10.0f, 0, 0, 0.05f, 0, 1.0f, 0.8f, 0.6f, 0, 0 },
    { END_TIME },
};
static const HitKey sGuitarHits[] = { { 16.0f, 7.0f, 40.0f, 1.0f } };

static const MoveKey sElectric[] = {
    {  0.0f, EASE_LINE,  0, 0.0f, -30.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.05f, 0.15f, 0.0f, 0.0f, 0.1f,    GUARD_ARMS, GUARD_LEGS, 0.0f, 0.0f },
    {  3.0f, EASE_IN,    0, 0.0f, -22.0f,  0.0f, 0.0f, 0.0f, 29.0f, 0.0f, 0.2f, 0.4f, 0.5f, 0.0f, -0.1f,     { 15.0f, -12.0f, -5.0f }, { -3.0f, -5.0f, 20.0f }, { 7.0f, 0.0f, 9.0f }, { -7.0f, 0.0f, -8.0f }, 0.0f, 0.0f },
    {  5.0f, EASE_LINE,  0, 0.0f, -22.0f,  0.0f, 0.0f, 0.0f, 28.0f, 0.0f, 0.2f, 0.35f, 0.5f, 0.0f, -0.1f,    { 15.0f, -12.0f, -5.0f }, { -3.0f, -5.0f, 20.0f }, { 7.0f, 0.0f, 9.0f }, { -7.0f, 0.0f, -8.0f }, 0.0f, 0.0f },
    {  9.0f, EASE_BOTH,  0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 34.5f, 0.0f, -0.05f, -0.1f, 0.5f, 0.0f, -0.5f,  { 17.0f, -13.0f, -6.0f }, { -4.0f, 14.0f, 16.0f }, { 8.0f, 0.0f, 6.0f }, { -8.0f, 0.0f, -7.0f }, 0.0f, 0.2f },
    { 25.0f, EASE_LINE,  0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 32.0f, 0.0f, -0.05f, -0.15f, 0.55f, 0.0f, -0.6f, { 22.0f, -8.0f, -8.0f }, { -4.0f, 16.0f, 15.0f }, { 10.0f, 0.0f, 7.0f }, { -10.0f, 0.0f, -8.0f }, 0.0f, 1.0f },
    { 29.0f, EASE_LINE,  0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 33.0f, 0.0f, -0.05f, -0.1f, 0.5f, 0.0f, -0.5f,  { 20.0f, -10.0f, -7.0f }, { -4.0f, 16.0f, 15.0f }, { 10.0f, 0.0f, 7.0f }, { -10.0f, 0.0f, -8.0f }, 0.0f, 0.5f },
    { 33.0f, EASE_BOTH,  0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, 0.0f, 0.2f, 0.0f, 0.3f,      { 13.0f, -17.0f, 0.0f }, { -5.0f, -7.0f, 16.0f }, { 8.0f, 0.0f, 5.0f }, { -8.0f, 0.0f, -5.0f }, 0.0f, 0.0f },
    { 34.5f, EASE_IN,    0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 34.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.2f,      { 13.0f, -18.0f, 1.0f }, { -19.0f, -14.0f, 9.0f }, { 8.0f, 0.0f, 5.0f }, { -8.0f, 0.0f, -5.0f }, 0.0f, 0.0f },
    { 39.0f, EASE_BOTH,  0, 0.0f, -20.0f,  0.0f, 0.0f, 0.0f, 34.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,      { 11.0f, -20.0f, 4.0f }, { -11.0f, -20.0f, 4.0f }, { 7.0f, 0.0f, 3.0f }, { -7.0f, 0.0f, -3.0f }, 0.0f, 0.0f },
    { END_TIME },
};
static const BodyKey sElectricBody[] = {
    {  0.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.0f, 0.0f, 0 },
    {  3.5f, EASE_LINE, 0, 0, 0, 0, 0, 0, 1.0f, 0.3f, 0.2f, 0.0f, 0 },
    {  5.0f, EASE_BOTH, 0, 0, 0, 0, 0, 0, 0.8f, 0.4f, 0.8f, 1.0f, 0 },
    {  9.0f, EASE_BOTH, 0, 0, 0, 0, 0, 0, 0.0f, 0.7f, 0.9f, 1.0f, 0 },
    { 12.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 0.0f, 0.7f, 1.0f, 1.0f, 0 },
    { 25.0f, EASE_LINE, 0, 0, 0, 0, 0, 0, 0.0f, 0.5f, 2.2f, 1.0f, 0 },
    { END_TIME },
};
static const HitKey sElectricHits[] = { { 25.0f, 6.0f, 60.0f, 1.0f } };
// clang-format on

#define MOVE_DATA(name, length) { name, name##Body, name##Hits, ARRAY_COUNT(name##Hits), length }
static const MoveData sMoves[MOVE_MAX] = {
    MOVE_DATA(sDrill, 40.0f), MOVE_DATA(sUpper, 36.0f),  MOVE_DATA(sSuplex, 31.0f),
    MOVE_DATA(sSky, 40.0f),   MOVE_DATA(sGuitar, 39.0f), MOVE_DATA(sElectric, 39.0f),
};

#define MOVE_MIDDLE 30.0f        // Of the Zora, from his feet: what he turns around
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
    Vec3f root;      // His waist, seen from himself
    Frame upper;     // Up, front and left of his chest, seen from himself
    Vec3f hands[2];  // Left and right, seen from himself
    f32 fins;
} MovePose;

static void PoseMove(const MoveKey* key, Vec3s* joints, MovePose* pose) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[PLAYER_FORM_ZORA];
    Frame waist;
    Frame upper;
    Frame first;
    Frame second;
    Frame end;
    Vec3f root = { 0.0f, 0.0f, 0.0f };
    Vec3f middle;
    Vec3f front;
    s32 i;

    TurnFrame(&pose->turn, key->yaw * FULL_TURN, key->spin * FULL_TURN, key->twist * FULL_TURN);
    middle.x = key->side;
    middle.y = key->up + MOVE_MIDDLE;
    middle.z = key->ahead;
    pose->pos = Offset(&middle, &pose->turn, 0.0f, -MOVE_MIDDLE, 0.0f);
    pose->fins = key->fins;

    root.y = key->hip;
    root.z = key->hipZ;
    waist.x.x = 0.0f;
    waist.x.y = -Math_CosF(key->pelvis);
    waist.x.z = -Math_SinF(key->pelvis);
    waist.z = sWorld.x;
    waist.y = Cross(&waist.z, &waist.x);
    // Leans first, and then turns and rolls around his own axes
    upper.x.x = Math_SinF(key->roll);
    upper.x.y = Math_CosF(key->lean) * Math_CosF(key->roll);
    upper.x.z = Math_SinF(key->lean) * Math_CosF(key->roll);
    front.x = Math_SinF(key->turn);
    front.y = -Math_SinF(key->lean) * Math_CosF(key->turn);
    front.z = Math_CosF(key->lean) * Math_CosF(key->turn);
    MakeSquare(&front, &upper.x);
    upper.z = Cross(&upper.x, &front); // His left
    upper.y = Cross(&upper.z, &upper.x);
    pose->root = root;
    pose->upper = upper;

    joints[JOINT_ROOT_POS].x = (s16)(root.x * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].y = (s16)(root.y * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].z = (s16)(root.z * 100.0f / shape->rootScale);
    joints[JOINT_ROOT].x = joints[JOINT_ROOT].y = joints[JOINT_ROOT].z = 0;
    joints[JOINT_LOWER] = joints[JOINT_ROOT];
    SetJoint(&joints[JOINT_WAIST], &sWorld, &waist);
    SetJoint(&joints[JOINT_UPPER], &sWorld, &upper);

    end.x = front;
    AddScaled(&end.x, &front, Math_CosF(key->look) - 1.0f);
    AddScaled(&end.x, &upper.x, -Math_SinF(key->look));
    Normalize(&end.x);
    end.y = upper.x;
    end.y.x = -end.y.x;
    end.y.y = -end.y.y;
    end.y.z = -end.y.z;
    MakeSquare(&end.y, &end.x);
    end.z = Cross(&end.x, &end.y);
    SetJoint(&joints[JOINT_HEAD], &upper, &end);

    for (i = 0; i < 2; i++) {
        f32 side = (i == 0) ? 1.0f : -1.0f;
        s32 arm = (i == 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i == 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        const f32* hand = (i == 0) ? key->left : key->right;
        const f32* foot = (i == 0) ? key->leftFoot : key->rightFoot;
        Vec3f from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to = root;
        Vec3f pole = { 0.0f, 0.0f, 0.0f };

        AddScaled(&to, &upper.x, shape->shoulder.x + hand[1]);
        AddScaled(&to, &front, hand[2]);
        AddScaled(&to, &upper.z, hand[0]);
        AddScaled(&pole, &upper.z, side * 0.8f); // Elbows out and down
        AddScaled(&pole, &upper.x, -0.6f);
        AddScaled(&pole, &front, -0.35f);
        Bend(&from, &to, shape->upperArm, shape->forearm + shape->hand, &pole, -1.0f, &first, &second);
        SetJoint(&joints[arm], &upper, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        joints[arm + 2].x = joints[arm + 2].y = joints[arm + 2].z = 0;
        pose->hands[i] = from;
        AddScaled(&pose->hands[i], &first.x, shape->upperArm);
        AddScaled(&pose->hands[i], &second.x, shape->forearm + shape->hand);

        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        to.x = foot[0];
        to.y = foot[1] + shape->sole;
        to.z = foot[2];
        // Knees to the front of the hips
        pole = waist.y;
        AddScaled(&pole, &pole, -2.0f);
        pole.x += side * 0.25f;
        Bend(&from, &to, shape->thighLength, shape->shinLength, &pole, 1.0f, &first, &second);
        SetJoint(&joints[leg], &waist, &first);
        SetJoint(&joints[leg + 1], &first, &second);
        end.x.x = side * 0.25f;
        end.x.y = 0.0f;
        end.x.z = 1.0f;
        AddScaled(&end.x, &end.x, -key->point);
        AddScaled(&end.x, &second.x, key->point);
        Normalize(&end.x);
        end.y.x = 0.0f;
        end.y.y = key->point - 1.0f;
        end.y.z = -key->point;
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        SetJoint(&joints[leg + 2], &second, &end);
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
static void PoseVictim(Move move, const BodyKey* key, const MovePose* pose, f32 height, f32 neck, Vec3f* pos, Frame* turn) {
    Vec3f middle;
    f32 half = height * 0.5f;

    TurnFrame(turn, (key->yaw + 0.5f) * FULL_TURN, key->spin * FULL_TURN, key->twist * FULL_TURN);
    middle.x = key->side;
    middle.y = key->up + half;
    middle.z = key->ahead;
    if (key->hold > 0.0f) {
        Frame held;
        Vec3f point;
        Vec3f front = { 0.0f, 0.0f, 0.0f };

        if (move == MOVE_SUPLEX) {
            // Their back against his chest
            front = pose->upper.y;
            point = pose->root;
            AddScaled(&point, &pose->upper.x, key->grip);
            AddScaled(&point, &front, 12.0f);
            held.y = TurnOnly(&pose->turn, &pose->upper.x);
            held.z = TurnOnly(&pose->turn, &front);
            held.x = Cross(&held.y, &held.z);
            point = ToWorld(pose, &point);
        } else {
            // By the throat, below his right hand
            held = *turn;
            point = ToWorld(pose, &pose->hands[1]);
            point.y += half - neck + (height * 0.24f * key->kneel);
            point.z += 4.0f;
        }
        AddScaled(&middle, &middle, -key->hold);
        AddScaled(&middle, &point, key->hold);
        AddScaled(&turn->y, &turn->y, -key->hold);
        AddScaled(&turn->y, &held.y, key->hold);
        AddScaled(&turn->z, &turn->z, -key->hold);
        AddScaled(&turn->z, &held.z, key->hold);
        Normalize(&turn->y);
        MakeSquare(&turn->z, &turn->y);
        turn->x = Cross(&turn->y, &turn->z);
    }
    *pos = Offset(&middle, turn, 0.0f, -half, 0.0f);
}

// The neck of the guitar is in his left hand, and the other end is on the side of the right one.
static void PoseGuitar(f32 t, const MovePose* pose, Vec3f* pos, Frame* turn) {
    f32 swing = CLAMP((t - 7.0f) / 4.0f, 0.0f, 1.0f);
    Vec3f from = ToWorld(pose, &pose->hands[0]);
    Vec3f to = ToWorld(pose, &pose->hands[1]);
    Vec3f face = { 0.0f, 0.0f, 0.0f };

    *pos = from;
    turn->x = from;
    AddScaled(&turn->x, &to, -1.0f);
    Normalize(&turn->x);
    AddScaled(&face, &pose->turn.z, 1.0f - swing);
    AddScaled(&face, &pose->turn.x, swing);
    MakeSquare(&face, &turn->x);
    turn->z = face;
    turn->y = Cross(&turn->z, &turn->x);
}

#endif
