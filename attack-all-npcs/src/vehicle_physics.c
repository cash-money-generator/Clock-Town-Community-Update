#include "vehicle_physics.h"

// The driving: a solid body on springs. The engine, the brakes and the tires only push where the wheels touch the ground,
// so leaning into corners, diving under braking, wheelies, stoppies, slides and flips all follow from that.

#define STEP_HEIGHT 26.0f

static const Vec3f sCarPoints[] = {
    { 30.0f, 7.0f, 74.0f },  { -30.0f, 7.0f, 74.0f },  { 31.0f, 9.0f, -70.0f },  { -31.0f, 9.0f, -70.0f },
    { 33.0f, 28.0f, 45.0f }, { -33.0f, 28.0f, 45.0f }, { 34.0f, 34.0f, -60.0f }, { -34.0f, 34.0f, -60.0f },
    { 21.0f, 42.0f, 3.0f },  { -21.0f, 42.0f, 3.0f },
};

// The last one is the rider's head.
#define BALANCE_HEIGHT 0.8f // As a sine. Beyond this, gravity does the rest.

static const Vec3f sBikePoints[] = {
    { 12.0f, 34.0f, 11.0f }, { -12.0f, 34.0f, 11.0f }, { 8.0f, 12.0f, -6.0f }, { -8.0f, 12.0f, -6.0f },
    { 0.0f, 29.0f, 20.0f },  { 0.0f, 29.0f, -21.0f },  { 0.0f, 48.0f, -4.0f },
};

const VehiclePhysicsSpec gVehiclePhysics[2] = {
    {
        4, 45.5f, -44.0f, 29.6f, 11.6f, 31.0f, 10.0f, 0.95f, 0.35f, 1.7f, 0.62f, 1.12f, 0.42f, 0.6f, 1.29f, 0.2f, 0.0f, 0.05f, 13.0f,
        { 1900.0f, 2100.0f, 520.0f }, 5.0f, 10.0f, 0.0f, 0.007f, 0.007f, sCarPoints, 10,
    },
    {
        2, 19.8f, -19.8f, 0.0f, 7.9f, 29.0f, 4.0f, 0.85f, 0.0f, 1.45f, 0.65f, 1.9f, 0.5f, 0.6f, 1.2f, 0.082f, 0.3f, 0.6f, 19.0f,
        { 330.0f, 300.0f, 130.0f }, 2.8f, 6.0f, 15.0f, 0.019f, 0.007f, sBikePoints, 7,
    },
};

static f32 Dot(const Vec3f* a, const Vec3f* b) {
    return (a->x * b->x) + (a->y * b->y) + (a->z * b->z);
}

static Vec3f Cross(const Vec3f* a, const Vec3f* b) {
    Vec3f result;

    result.x = (a->y * b->z) - (a->z * b->y);
    result.y = (a->z * b->x) - (a->x * b->z);
    result.z = (a->x * b->y) - (a->y * b->x);
    return result;
}

static void AddScaled(Vec3f* dest, const Vec3f* add, f32 scale) {
    dest->x += add->x * scale;
    dest->y += add->y * scale;
    dest->z += add->z * scale;
}

static void Normalize(Vec3f* v) {
    f32 length = sqrtf(Dot(v, v));

    if (length > 0.0001f) {
        v->x /= length;
        v->y /= length;
        v->z /= length;
    }
}

static f32 Limit(f32 value, f32 limit) {
    return CLAMP(value, -limit, limit);
}

// From the body's directions to the world's
static Vec3f ToWorld(const VehicleBody* body, f32 x, f32 y, f32 z) {
    Vec3f result = { 0.0f, 0.0f, 0.0f };

    AddScaled(&result, &body->left, x);
    AddScaled(&result, &body->up, y);
    AddScaled(&result, &body->forward, z);
    return result;
}

void VehiclePhysics_Place(VehicleBody* body, const Vec3f* pos, f32 yaw) {
    f32 sinYaw = Math_SinF(yaw);
    f32 cosYaw = Math_CosF(yaw);

    bzero(body, sizeof(*body));
    body->pos = *pos;
    body->up.y = 1.0f;
    body->forward.x = sinYaw;
    body->forward.z = cosYaw;
    body->left.x = cosYaw;
    body->left.z = -sinYaw;
}

Vec3f VehiclePhysics_GetCenter(const VehicleBody* body, const VehiclePhysicsSpec* spec) {
    Vec3f center = body->pos;

    AddScaled(&center, &body->up, spec->centerY);
    return center;
}

static f32 RemoveDeadZone(f32 value, f32 zone) {
    f32 size = CLAMP((fabsf(value) - zone) / (1.0f - zone), 0.0f, 1.0f);

    return (value < 0.0f) ? -size : size;
}

void VehiclePhysics_ReadStick(const VehicleBody* body, f32 x, f32 y, DriveInput* input) {
    f32 steer = RemoveDeadZone(CLAMP(x, -1.0f, 1.0f), 0.12f);

    // Small movements steer gently.
    input->steer = steer * (0.55f + (0.45f * fabsf(steer)));
    // Pushing the stick up while riding along is a habit, so on the ground only a clear push or pull counts as leaning.
    // How far decides how high the wheel comes up, and all the way takes the bike over.
    y = CLAMP(y, -1.0f, 1.0f);
    if (body->airTime > 1) {
        input->pull = RemoveDeadZone(y, 0.3f);
    } else {
        input->pull = (fabsf(y) > fabsf(x)) ? RemoveDeadZone(y, 0.5f) : 0.0f;
    }
}

void VehiclePhysics_BeginFrame(VehicleBody* body, const VehiclePhysicsSpec* spec, const DriveInput* input) {
    f32 speed = fabsf(Dot(&body->velocity, &body->forward));
    f32 length = spec->frontAxle - spec->rearAxle;
    // Turn the wheels no further than the tires can follow. That's full lock at walking pace.
    f32 maxSteer = Math_Atan2F_XY(MAX(speed * speed, 0.1f), length * spec->cornering * VEHICLE_GRAVITY);

    // Nor quicker than anyone could react to
    maxSteer = MIN(maxSteer, Math_Atan2F_XY(MAX(speed, 0.1f), length * spec->maxTurn));
    maxSteer = MIN(maxSteer, spec->maxSteer);
    if (input->handbrake) {
        maxSteer = MIN(maxSteer * 2.2f, spec->maxSteer);
    }
    // Countersteering in a slide
    if ((fabsf(body->slip) > 3.0f) && ((body->slip * input->steer) > 0.0f)) {
        maxSteer = MIN(maxSteer * 2.5f, spec->maxSteer);
    }
    body->steer += ((input->steer * maxSteer) - body->steer) * 0.35f;
    body->throttle += (input->gas - body->throttle) * 0.45f;
    body->lean += (input->pull - body->lean) * 0.3f;
    body->landing = 0.0f;

    if (spec->wheelCount == 2) {
        speed = Dot(&body->velocity, &body->forward);
        if (body->riderless || input->gas || (body->airTime > 2) || (speed > 3.0f)) {
            body->feetDown = false;
        } else if ((speed < 1.0f) && (fabsf(Dot(&body->velocity, &body->left)) < 2.0f)) {
            // Coming to a halt, but not in the middle of a slide
            body->feetDown = true;
        }
        if (!body->feetDown) {
            body->walk = 0.0f;
        } else if (input->brake) {
            // Two steps, each as long as the bike moves
            body->walk += CLAMP(-speed / (input->stride * 2.0f), 0.015f, 0.1f);
            if (body->walk >= 1.0f) {
                body->walk -= 1.0f;
            }
        } else {
            // Rest on the foot that is down.
            body->walk += (((body->walk < 0.5f) ? 0.25f : 0.75f) - body->walk) * 0.25f;
        }
    }
}

void VehiclePhysics_Step(VehicleBody* body, const VehiclePhysicsSpec* spec, const DriveInput* input,
                         VehicleGroundFunc getGround, void* arg, f32 dt) {
    s32 isBike = spec->wheelCount == 2;
    f32 perWheel = 1.0f / spec->wheelCount;
    f32 spring = (VEHICLE_GRAVITY / spec->sag) * perWheel;
    f32 damper = 1.1f * sqrtf(VEHICLE_GRAVITY / spec->sag) * perWheel;
    f32 hold = (0.4f / dt) * perWheel; // Takes away unwanted speed within a few steps
    f32 forwardSpeed = Dot(&body->velocity, &body->forward);
    f32 ratio = CLAMP(fabsf(forwardSpeed) / spec->maxSpeed, 0.0f, 1.0f);
    Vec3f center = VehiclePhysics_GetCenter(body, spec);
    Vec3f force = { 0.0f, -VEHICLE_GRAVITY, 0.0f };
    Vec3f torque = { 0.0f, 0.0f, 0.0f };
    Vec3f normal = { 0.0f, 0.0f, 0.0f }; // Of the ground under the wheels
    VehicleGround ground;
    f32 load = 0.0f;
    f32 rearSlip = 0.0f;
    f32 startSpeed = sqrtf(SQ(body->velocity.x) + SQ(body->velocity.z));
    f32 ease = 1.0f;
    f32 over = 0.0f; // 0 to 1, how much the rider lets it go past the balance point
    f32 roll; // How much it slows down by itself
    f32 local;
    f32 turn;
    s32 touches = 0;
    s32 hitStops = false;
    s32 onRamp = false;
    Vec3f rampDir = { 0.0f, 0.0f, 0.0f };
    s32 i;

    if (isBike && !body->riderless) {
        // Good riders ease off before going over, unless they lean so far that they're asking for it.
        over = CLAMP((fabsf(body->lean) - 0.75f) * 5.0f, 0.0f, 1.0f);
        if ((body->lean * body->wheelie) < 0.0f) {
            over = 0.0f;
        }
        if (body->wheelie > 0.0f) {
            ease = CLAMP(1.0f - ((body->wheelie - 0.55f) * 4.0f), 0.0f, 1.0f);
        } else {
            ease = CLAMP(1.0f - ((-body->wheelie - 0.4f) * 4.0f), 0.0f, 1.0f);
        }
        ease += (1.0f - ease) * over;
    }

    body->frontTouches = body->rearTouches = 0;
    for (i = 0; i < spec->wheelCount; i++) {
        s32 isFront = i < (spec->wheelCount / 2);
        f32 share = perWheel * 2.0f; // Of its axle
        f32 steer = isFront ? body->steer : 0.0f;
        Vec3f arm = ToWorld(body, isBike ? 0.0f : ((i & 1) ? spec->wheelX : -spec->wheelX), spec->wheelRadius - spec->centerY,
                            isFront ? spec->frontAxle : spec->rearAxle);
        Vec3f point = center;
        Vec3f velocity;
        Vec3f from;
        Vec3f along;
        Vec3f side;
        Vec3f push;
        f32 depth;
        f32 upSpeed;
        f32 press;
        f32 rollSpeed;
        f32 sideSpeed;
        f32 grip;
        f32 drive = 0.0f;
        f32 stop = 0.0f;
        f32 sideForce;
        f32 y;

        AddScaled(&point, &arm, 1.0f); // The axle
        from = point;
        from.y += STEP_HEIGHT - spec->wheelRadius;
        if (!getGround(arg, &from, &ground) || (Dot(&body->up, &ground.normal) < 0.3f)) {
            body->wheelTouches[i] = false;
            body->wheelRise[i] += (-spec->sag - body->wheelRise[i]) * 0.3f;
            continue;
        }
        // Where the round tire touches the ground
        push = ground.normal;
        AddScaled(&push, &body->left, -Dot(&push, &body->left));
        Normalize(&push);
        AddScaled(&arm, &push, -spec->wheelRadius);
        AddScaled(&point, &push, -spec->wheelRadius);
        velocity = Cross(&body->spin, &arm);
        AddScaled(&velocity, &body->velocity, 1.0f);

        // Climb a curb instead of jumping onto it.
        y = ground.y;
        if (body->wheelTouches[i]) {
            f32 rise = (sqrtf(SQ(velocity.x) + SQ(velocity.z)) * 1.4f * dt) + (0.6f * dt * 8.0f);

            y = MIN(y, body->wheelGround[i] + rise);
        }
        // The ground was measured below the axle.
        from.y = y;
        AddScaled(&from, &point, -1.0f);
        depth = Dot(&from, &ground.normal) + spec->sag;
        if (depth <= 0.0f) {
            body->wheelTouches[i] = false;
            body->wheelRise[i] += (-spec->sag - body->wheelRise[i]) * 0.3f;
            continue;
        }
        upSpeed = Dot(&velocity, &ground.normal);
        if (!body->wheelTouches[i] && (body->airTime > 3)) {
            body->landing = MAX(body->landing, -upSpeed);
        }
        body->wheelTouches[i] = true;
        body->wheelGround[i] = y;
        body->wheelRise[i] = MIN(depth, spec->travel) - spec->sag;
        touches++;
        if (isFront) {
            body->frontTouches++;
        } else {
            body->rearTouches++;
        }

        press = (spring * depth) - (damper * upSpeed);
        if (depth > spec->travel) {
            hitStops = true;
            // The stops soak up a hard landing instead of bouncing it back.
            press += perWheel * ((8.0f * (depth - spec->travel) * ((upSpeed > 0.0f) ? 0.15f : 1.0f)) -
                                 (4.5f * MIN(upSpeed, 0.0f)));
        }
        press = CLAMP(press, 0.0f, 80.0f * perWheel);
        load += press;
        AddScaled(&normal, &ground.normal, 1.0f);

        // Which way the wheel rolls
        along = ToWorld(body, Math_SinF(steer), 0.0f, Math_CosF(steer));
        AddScaled(&along, &ground.normal, -Dot(&along, &ground.normal));
        Normalize(&along);
        side = Cross(&ground.normal, &along);
        rollSpeed = Dot(&velocity, &along);
        sideSpeed = Dot(&velocity, &side);
        grip = spec->grip * press;
        roll = 0.05f + (ratio * 0.09f);
        if ((input->gas > 0.3f) && (ground.normal.y < 0.8f) && (along.y > 0.4f) && (rollSpeed > 8.0f)) {
            onRamp = true;
            rampDir = along;
        }

        if (input->gas) {
            // Less gas also means a lower top speed. Above that, it rolls out.
            if (forwardSpeed < 0.0f) {
                drive = spec->accel * (1.0f - SQ(ratio)) * 2.0f * input->gas;
            } else if (input->gas >= SQ(ratio)) {
                drive = spec->accel * (input->gas - SQ(ratio));
            } else {
                stop = roll;
            }
            drive *= (body->wheelie > 0.0f) ? ease : 1.0f;
            // Help it up steep ramps.
            AddScaled(&force, &along, along.y * VEHICLE_GRAVITY * 0.75f * perWheel * input->gas);
        }
        if (input->brake) {
            if (forwardSpeed > 1.0f) {
                // Leaning forwards goes with more of the front brake.
                stop = spec->brake * (isFront ? spec->frontBrake : (1.0f - spec->frontBrake));
                if (isBike && (body->lean < 0.0f)) {
                    stop *= isFront ? (1.0f - (body->lean * 0.6f)) : (1.0f + body->lean);
                }
                if (body->wheelie < 0.0f) {
                    stop *= ease;
                }
                if (isBike) {
                    // Gentler while leaning over
                    stop *= 1.0f - (0.5f * fabsf(body->left.y));
                }
                stop = (input->brake < 1.0f) ? MAX(stop * input->brake, roll) : stop;
            } else if (isBike) {
                // Pushed back by one foot at a time, and held back by them on a slope
                f32 push = Math_SinF(body->walk * 6.2831853f);
                f32 pace = -input->stride * 0.13f * (0.5f + (0.7f * SQ(push)));

                if (body->feetDown) {
                    drive = CLAMP((pace - forwardSpeed) * 1.5f, -0.5f, 0.8f);
                }
            } else if (forwardSpeed > (-spec->reverseSpeed * input->brake)) {
                drive = spec->accel * -0.7f * input->brake;
            } else if (input->brake < 1.0f) {
                stop = roll;
            }
        } else if (!input->gas) {
            stop = ((fabsf(forwardSpeed) < 0.6f) || body->feetDown) ? 0.5f : roll;
        }
        if (isBike && body->feetDown) {
            drive *= 0.5f; // The feet push the whole bike instead of the back wheel.
        } else {
            drive *= isFront ? spec->frontDrive : (1.0f - spec->frontDrive);
        }
        if (input->handbrake && !isFront) {
            drive = 0.0f;
            stop = spec->grip;
            grip *= spec->handbrakeGrip;
        }
        drive = (drive - Limit(rollSpeed * hold * spec->wheelCount * 0.5f, stop)) * share;
        drive = Limit(drive, grip * 0.92f);

        // The tires hold until the force gets too big. Sliding tires hold a little less.
        sideForce = -sideSpeed * hold;
        grip = sqrtf(SQ(grip) - SQ(drive));
        if (fabsf(sideForce) > grip) {
            sideForce = Limit(sideForce, grip * (isFront ? 0.95f : 0.86f));
        }
        if (!isFront) {
            rearSlip += sideSpeed * share;
        }

        push.x = push.y = push.z = 0.0f;
        AddScaled(&push, &ground.normal, press);
        AddScaled(&push, &along, drive);
        AddScaled(&push, &side, sideForce);
        AddScaled(&force, &push, 1.0f);
        push = Cross(&arm, &push);
        AddScaled(&torque, &push, 1.0f);
    }
    body->slip = rearSlip;

    if (touches != 0) {
        Normalize(&normal);
        body->wheelie = Dot(&body->forward, &normal);
        // The front stays down after hitting a ramp, unless the rider leans back.
        local = Dot(&body->spin, &body->left);
        if ((body->wheelie > 0.08f) && (local < 0.0f) && (body->lean < 0.3f)) {
            AddScaled(&torque, &body->left, spec->inertia.x * local * -6.0f);
        } else if ((body->wheelie < -0.08f) && (local > 0.0f) && (body->lean > -0.3f) && !input->brake) {
            // Nor does the back come up after a landing.
            AddScaled(&torque, &body->left, spec->inertia.x * local * -4.0f);
        }
        if (isBike) {
            // The rider keeps the bike balanced, leaning into the corner just as far as the speed asks for.
            f32 tilt = CLAMP(Dot(&body->left, &normal), -1.0f, 1.0f);
            f32 target = -Math_Atan2F_XY(VEHICLE_GRAVITY, forwardSpeed * Dot(&body->spin, &normal));
            f32 weight = body->lean;
            f32 want;
            f32 quick = body->feetDown ? 1.2f : 0.3f;
            f32 calm = body->feetDown ? 1.8f : 0.9f;

            AddScaled(&torque, &body->forward, -Dot(&torque, &body->forward));
            if (!body->riderless) {
                if (body->feetDown) {
                    // Leaning on the foot that is down. While walking, start a little early.
                    target -= input->rock * Math_SinF((body->walk + (input->brake ? 0.1f : 0.0f)) * 6.2831853f);
                }
                target = CLAMP(target, -0.78f, 0.78f);
                AddScaled(&torque, &body->forward,
                          spec->inertia.z *
                              ((quick * (target - tilt)) - (calm * Dot(&body->spin, &body->forward))));

                // Weight on the back wheel lets the engine lift the front, and weight on the front helps the brake lift
                // the back. The rider alone isn't heavy enough for either.
                if ((fabsf(weight) > 0.15f) || (fabsf(body->wheelie) > 0.15f)) {
                    want = weight * ((weight > 0.0f) ? 0.68f : 0.5f);

                    want = spec->inertia.x *
                           ((0.12f * (want - body->wheelie)) + (0.45f * Dot(&body->spin, &body->left)));
                    AddScaled(&torque, &body->left, -Limit(want, spec->riderLean * MIN(load, VEHICLE_GRAVITY * 1.5f) * (1.0f - over)));
                }

                // On one wheel, with the gas or the front brake: the lean decides how far up the other end goes. From
                // three quarters on it keeps going, slow enough to change your mind until it's past the balance point.
                if (((weight > 0.15f) && (input->gas > 0.3f) && (body->rearTouches != 0)) ||
                    ((weight < -0.15f) && (input->brake > 0.3f) && (body->frontTouches != 0) && (forwardSpeed > 3.0f))) {
                    f32 dir = (weight > 0.0f) ? 1.0f : -1.0f;
                    f32 height = body->wheelie * dir;
                    f32 rate = CLAMP(((fabsf(weight) * 0.85f) - height) * 0.2f, -0.05f, 0.05f);

                    // A stoppie doesn't last as long, so it has to go quicker.
                    rate += (((weight > 0.0f) ? 0.06f : 0.1f) - rate) * over;
                    if (height < BALANCE_HEIGHT) {
                        want = spec->inertia.x * 0.8f * ((rate * dir) + Dot(&body->spin, &body->left));
                        want = -want - Dot(&torque, &body->left);
                        AddScaled(&torque, &body->left, want * MIN((fabsf(weight) - 0.15f) * 5.0f, 1.0f));
                    }
                }
            } else {
                AddScaled(&torque, &body->forward, spec->inertia.z * 0.02f * tilt);
            }
        }

        if (!body->riderless && !body->feetDown && (spec->stability > 0.0f) && (body->up.y > 0.5f)) {
            // Go where the front points, without losing speed.
            f32 before = sqrtf(Dot(&body->velocity, &body->velocity));
            f32 after;
            f32 hold = spec->stability * (input->handbrake ? 0.3f : 1.0f);

            AddScaled(&body->velocity, &body->left, -Dot(&body->velocity, &body->left) * hold * dt);
            after = sqrtf(Dot(&body->velocity, &body->velocity));
            if (after > 1.0f) {
                AddScaled(&body->velocity, &body->velocity, (before / after) - 1.0f);
            }
        }

        // Follow the front wheels.
        turn = (forwardSpeed * Math_SinF(body->steer)) / (Math_CosF(body->steer) * (spec->frontAxle - spec->rearAxle));
        turn = Limit(turn, (spec->grip * VEHICLE_GRAVITY * 1.1f) / MAX(fabsf(forwardSpeed), 1.0f));
        if (isBike && !body->riderless) {
            // A bike turns by leaning, so uneven braking doesn't spin it around. The handbrake swings the back out.
            AddScaled(&torque, &normal, -Dot(&torque, &normal));
            AddScaled(&torque, &normal,
                      spec->inertia.y * spec->steerHelp *
                          ((turn * (input->handbrake ? 1.7f : 1.0f)) - Dot(&body->spin, &normal)));
        } else if (!body->riderless && !input->handbrake) {
            AddScaled(&torque, &normal,
                      spec->inertia.y * spec->steerHelp * (turn - Dot(&body->spin, &normal)));
        }
    } else if (!body->riderless && (body->airTime > 1)) {
        // Throwing the weight around turns it over in the air. Otherwise the nose follows the jump.
        AddScaled(&torque, &body->left, -spec->inertia.x * spec->airPitch * input->pull);
        AddScaled(&torque, &body->forward, -spec->inertia.z * spec->airRoll * input->steer);
        if (isBike && (fabsf(input->steer) < 0.3f) && (body->up.y > 0.0f)) {
            // Upright again before landing
            AddScaled(&torque, &body->forward,
                      -spec->inertia.z * ((0.05f * body->left.y) + (0.3f * Dot(&body->spin, &body->forward))));
        }
        if ((fabsf(input->pull) < 0.2f) && (body->up.y > 0.2f)) {
            f32 path = Math_Atan2F_XY(MAX(startSpeed, 4.0f), body->velocity.y);
            f32 nose = Math_Atan2F_XY(body->up.y, body->forward.y);

            AddScaled(&torque, &body->left, spec->inertia.x * -0.022f * (CLAMP(path, -0.5f, 0.8f) - nose));
        }
    }

    // Everything else that hits the ground. A bike with a rider and both wheels down leans far without scraping.
    body->bodyTouches = 0;
    if ((touches < spec->wheelCount) ||
        ((isBike && !body->riderless) ? (Dot(&body->up, &normal) < 0.5f) : (body->up.y < 0.8f))) {
        for (i = 0; i < spec->pointCount; i++) {
            const Vec3f* offset = &spec->points[i];
            Vec3f arm = ToWorld(body, offset->x, offset->y - spec->centerY, offset->z);
            Vec3f point = center;
            Vec3f from;
            Vec3f velocity;
            Vec3f push = { 0.0f, 0.0f, 0.0f };
            f32 depth;
            f32 upSpeed;
            f32 press;
            f32 slide;

            AddScaled(&point, &arm, 1.0f);
            from = point;
            from.y = MAX(point.y, center.y) + 10.0f;
            if (!getGround(arg, &from, &ground) || (ground.y <= point.y)) {
                continue;
            }
            depth = MIN((ground.y - point.y) * ground.normal.y, 12.0f);
            body->bodyTouches |= 1 << i;
            velocity = Cross(&body->spin, &arm);
            AddScaled(&velocity, &body->velocity, 1.0f);
            upSpeed = Dot(&velocity, &ground.normal);
            if ((body->airTime > 3) && (touches == 0)) {
                body->landing = MAX(body->landing, -upSpeed);
            }
            press = CLAMP((1.2f * depth * ((upSpeed > 0.0f) ? 0.3f : 1.0f)) - (0.9f * upSpeed), 0.0f, 20.0f);
            AddScaled(&velocity, &ground.normal, -upSpeed);
            slide = sqrtf(Dot(&velocity, &velocity));
            AddScaled(&push, &ground.normal, press);
            if (slide > 0.001f) {
                AddScaled(&push, &velocity, -MIN(0.45f * press, slide * 0.8f) / slide);
            }
            AddScaled(&force, &push, 1.0f);
            push = Cross(&arm, &push);
            AddScaled(&torque, &push, 1.0f);
        }
    }

    AddScaled(&body->velocity, &force, dt);
    if (onRamp) {
        // The small ramps made for rolling Gorons: keep the speed and leave in the direction of the ramp, like they do.
        local = MIN(MAX(sqrtf(Dot(&body->velocity, &body->velocity)), startSpeed) + (1.6f * dt), spec->maxSpeed * 1.1f);
        AddScaled(&rampDir, &rampDir, local - 1.0f);
        AddScaled(&rampDir, &body->velocity, -1.0f);
        AddScaled(&body->velocity, &rampDir, 0.4f);
    }
    // The start of a steep ramp sends the vehicle up instead of stopping it.
    local = sqrtf(Dot(&body->velocity, &body->velocity));
    if (hitStops && (body->velocity.y > 0.0f) && (local > 1.0f) && (local < startSpeed) && !input->brake) {
        AddScaled(&body->velocity, &body->velocity, ((startSpeed / local) - 1.0f) * 0.85f);
    }
    local = Dot(&torque, &body->left) / spec->inertia.x;
    AddScaled(&body->spin, &body->left, local * dt);
    local = Dot(&torque, &body->up) / spec->inertia.y;
    AddScaled(&body->spin, &body->up, local * dt);
    local = Dot(&torque, &body->forward) / spec->inertia.z;
    AddScaled(&body->spin, &body->forward, local * dt);

    // Without the stick, a jump calms down so that it can land on its wheels.
    local = 0.006f;
    if ((touches == 0) && (body->bodyTouches == 0) && !body->riderless && (fabsf(input->pull) < 0.2f) &&
        (fabsf(input->steer) < 0.2f)) {
        local = 0.22f;
    }
    AddScaled(&body->spin, &body->spin, -local * dt);
    local = sqrtf(Dot(&body->spin, &body->spin));
    if (local > 0.5f) {
        AddScaled(&body->spin, &body->spin, (0.5f / local) - 1.0f);
    }
    body->velocity.y = MAX(body->velocity.y, -30.0f);

    AddScaled(&center, &body->velocity, dt);
    {
        Vec3f change = Cross(&body->spin, &body->forward);

        AddScaled(&body->forward, &change, dt);
        change = Cross(&body->spin, &body->up);
        AddScaled(&body->up, &change, dt);
        Normalize(&body->forward);
        AddScaled(&body->up, &body->forward, -Dot(&body->up, &body->forward));
        Normalize(&body->up);
        body->left = Cross(&body->up, &body->forward);
    }
    body->pos = center;
    AddScaled(&body->pos, &body->up, -spec->centerY);
}

void VehiclePhysics_EndFrame(VehicleBody* body, const VehiclePhysicsSpec* spec) {
    s32 touches = body->frontTouches + body->rearTouches;

    body->speed = Dot(&body->velocity, &body->forward);
    if ((touches == 0) && (body->bodyTouches == 0)) {
        body->airTime++;
    } else {
        body->airTime = 0;
    }
    if ((body->bodyTouches != 0) && (touches < (spec->wheelCount / 2)) &&
        (Dot(&body->velocity, &body->velocity) < SQ(5.0f))) {
        body->stuckTime++;
    } else if ((touches == spec->wheelCount) || (body->airTime > 40)) {
        body->stuckTime = 0;
    }

    // A vehicle that ended up on its side or roof slowly rolls back over.
    if ((body->stuckTime > 25) && !body->riderless) {
        Vec3f center = VehiclePhysics_GetCenter(body, spec);

        bzero(&body->spin, sizeof(body->spin));
        AddScaled(&body->velocity, &body->velocity, -0.5f);
        body->velocity.y = 1.5f;
        AddScaled(&body->up, &body->left, (body->left.y >= 0.0f) ? 0.12f : -0.12f);
        body->up.y += 0.12f;
        Normalize(&body->up);
        AddScaled(&body->forward, &body->up, -Dot(&body->forward, &body->up));
        Normalize(&body->forward);
        body->left = Cross(&body->up, &body->forward);
        body->pos = center;
        AddScaled(&body->pos, &body->up, -spec->centerY);
        if (body->up.y > 0.95f) {
            body->stuckTime = 0;
        }
    }
}
