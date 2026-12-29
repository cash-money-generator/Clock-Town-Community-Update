#include "vehicle_engine.h"

#define MIN_GEAR_TIME 9

// The game squares these.
#define VOLUME_GAS 1.0f
#define VOLUME_IDLE 0.78f
#define VOLUME_SHIFT 0.8f

// The speed at which each gear runs out of revs. The last one never does.
// For the car and the bike
static const s32 sGearCounts[2] = { 7, 4 };
static const s32 sShiftFrames[2] = { 5, 4 }; // The gas is off for this long.
static const f32 sSpeedups[2] = { 0.0038f, 0.012f }; // How fast the speed that the engine follows can climb
static const f32 sGearSpeeds[2][ENGINE_MAX_GEARS] = {
    { 0.19f, 0.34f, 0.49f, 0.64f, 0.79f, 0.92f, 1.2f },
    { 0.32f, 0.55f, 0.79f, 1.06f },
};

void VehicleEngine_Reset(VehicleEngine* engine) {
    engine->gear = 0;
    engine->shiftTimer = 0;
    engine->gearTime = 0;
    engine->speed = 0.0f;
    engine->revs = 0.0f;
    engine->volume = VOLUME_IDLE;
}

void VehicleEngine_Update(VehicleEngine* engine, s32 isBike, f32 speed, f32 gas, s32 onGround) {
    const f32* speeds = sGearSpeeds[isBike ? 1 : 0];
    f32 target;
    f32 volume = VOLUME_IDLE + ((VOLUME_GAS - VOLUME_IDLE) * gas);
    f32 rate = 0.45f;

    engine->gearTime++;
    engine->speed = speed = MIN(speed, MAX(engine->speed, 0.0f) + sSpeedups[isBike ? 1 : 0]);
    if (speed < 0.0f) {
        // Reverse is a single short gear.
        engine->gear = 0;
        engine->shiftTimer = 0;
        target = MIN(speed * -2.4f, 0.8f);
        volume = 0.9f;
    } else {
        while ((engine->gear > 0) && (speed < (speeds[engine->gear - 1] * 0.75f))) {
            engine->gear--;
            engine->gearTime = 0;
            engine->shiftTimer = 0;
        }
        if (onGround && (gas > 0.0f) && (engine->shiftTimer == 0) && (engine->gear < (sGearCounts[isBike ? 1 : 0] - 1)) &&
            (engine->gearTime >= MIN_GEAR_TIME) && (speed > (speeds[engine->gear] * 0.97f))) {
            engine->gear++;
            engine->gearTime = 0;
            engine->shiftTimer = sShiftFrames[isBike ? 1 : 0];
        }
        target = MIN(speed / speeds[engine->gear], 1.0f);
        if (engine->gear == 0) {
            target = MAX(target, 0.35f * gas); // The clutch slips while setting off.
        }
        if ((gas > 0.0f) && !onGround) {
            target = MAX(target, gas); // Nothing holds the engine back in the air.
            rate = 0.25f;
        }
    }

    if (engine->shiftTimer > 0) {
        // Off the gas: it gets a little quieter and the revs fall, until the next gear takes hold.
        engine->shiftTimer--;
        target *= 0.75f;
        volume = VOLUME_SHIFT;
        rate = 0.4f;
    }
    engine->revs += (target - engine->revs) * rate;
    engine->volume += (volume - engine->volume) * 0.6f;
}
