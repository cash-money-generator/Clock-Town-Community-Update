#include "gun_pose.h"

// The arms are bent to wherever the gun is, and the gun goes where the shoulders and the reload want it to be.

#define ARM_LENGTH 13.9f // Of human Link, for whom the guns were made
#define GUN_SIZE 1.5f    // Much bigger than real ones, or they would be hard to see

// Where the left hand holds the gun, and where the magazine goes in, in units of the gun
static const Vec3f sSupport[GUN_MAX] = {
    { 0.0f, 0.1f, 5.0f }, { 0.0f, -0.6f, 6.6f }, { 0.0f, 0.1f, 6.2f }, { 0.9f, -1.2f, 0.1f }, { 0.0f, -1.0f, 6.2f }
};
static const Vec3f sMagWell[GUN_MAX] = {
    { 0.0f, -2.2f, 3.3f }, { 1.5f, 1.2f, 1.2f }, { 0.0f, -0.6f, 1.6f }, { 1.7f, 1.2f, -1.2f }, { 1.3f, 1.6f, 0.0f }
};
static const Vec3f sBolt[GUN_MAX] = { { -1.5f, 2.2f, 2.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 6.6f } };
static const f32 sMuzzle[GUN_MAX][2] = { { 1.4f, 14.8f }, { 2.1f, 11.4f }, { 2.1f, 15.3f }, { 2.94f, 12.6f }, { 1.6f, 15.6f } };
// How much bigger or smaller each one is than the others, and where his fist is around the grip: how far to
// the left, down and back. The revolver's was searched for: there all of the grip is really inside of his fist.
static const f32 sSize[GUN_MAX] = { 1.0f, 1.0f, 1.0f, 0.78f, 1.0f };
static const f32 sGrip[GUN_MAX][3] = {
    { 0.0f, 0.9f, 0.5f }, { 0.0f, 0.9f, 0.5f }, { 0.0f, 0.9f, 0.5f }, { -0.33f, 1.3f, 0.87f }, { 0.0f, 0.9f, 0.5f }
};
static const f32 sPort[GUN_MAX][2] = { { 1.9f, 1.8f }, { 1.3f, 1.2f }, { 1.7f, 1.8f }, { 2.1f, 0.4f }, { 1.6f, 0.0f } };

// From the right shoulder to the grip, while aiming and while not: far enough forward for the stock to stay out of his chest
static const f32 sHigh[GUN_MAX][3] = {
    { -0.5f, -1.9f, 10.0f }, { -1.3f, -3.6f, 10.0f }, { -0.5f, -1.9f, 8.8f },
    { 2.2f, -1.7f, 12.0f }, // Both arms stretched out in front of him
    { -0.9f, -5.2f, 8.2f }, // From the hip
};
// How far he turns his left shoulder to the front
static const f32 sTwist[GUN_MAX] = { 0.7f, 0.62f, 0.86f, 0.16f, 0.66f };
#define MAX_STRETCH 1.3f
static const f32 sLow[3] = { 0.6f, -6.8f, 7.4f };
static const f32 sTuck[3] = { 1.6f, -5.6f, 8.0f };

static f32 Smooth(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

// 0 before `from`, 1 after `to`
static f32 Ramp(f32 x, f32 from, f32 to) {
    return Smooth((x - from) / (to - from));
}

static Vec3f Mix(const Vec3f* a, const Vec3f* b, f32 k) {
    Vec3f result = *a;

    AddScaled(&result, a, -k);
    AddScaled(&result, b, k);
    return result;
}

static Vec3f OnGun(const GunPlace* place, const Vec3f* pos) {
    return Offset(&place->pos, &place->axes, pos->x * place->scale, pos->y * place->scale, pos->z * place->scale);
}

// Turns two of a frame's directions towards each other.
static void Turn(Vec3f* a, Vec3f* b, f32 angle) {
    f32 sin = Math_SinF(angle);
    f32 cos = Math_CosF(angle);
    Vec3f old = *a;

    a->x = (old.x * cos) + (b->x * sin);
    a->y = (old.y * cos) + (b->y * sin);
    a->z = (old.z * cos) + (b->z * sin);
    b->x = (b->x * cos) - (old.x * sin);
    b->y = (b->y * cos) - (old.y * sin);
    b->z = (b->z * cos) - (old.z * sin);
}

static Vec3s sLastUpper;

f32 GunPose_GetHandLength(s32 form) {
    return sShapes[form].hand;
}

f32 GunPose_GetMuzzle(s32 gun, s32 isHeight) {
    return sMuzzle[gun][isHeight ? 0 : 1];
}

// The grip of a revolver leans back, and his fist isn't quite straight either.
#define REVOLVER_RAKE 0.329f
#define REVOLVER_ROLL 0.164f

void GunPose_TiltHand(s32 gun, Vec3f* up, Vec3f* forward, Vec3f* side, s32 isBack) {
    if (gun != GUN_REVOLVER) {
        return;
    }
    if (isBack) {
        Turn(up, side, REVOLVER_ROLL);
        Turn(up, forward, -REVOLVER_RAKE);
    } else {
        Turn(up, forward, REVOLVER_RAKE);
        Turn(up, side, -REVOLVER_ROLL);
    }
}

f32 GunPose_GetGrip(s32 gun, s32 axis) {
    return sGrip[gun][axis];
}

void GunPose_Apply(const GunPose* pose, const Frame* rootFrame, Vec3s* joints, GunPlace* place) {
    const FormShape* shape = &sShapes[pose->form];
    f32 reach = shape->upperArm + shape->forearm + shape->hand;
    f32 scale = CLAMP(reach / ARM_LENGTH, 0.9f, 1.45f);
    f32 aim = Smooth(pose->aim) * (1.0f - (pose->swap * 0.9f));
    f32 pitch = pose->pitch;
    f32 lean;
    f32 twist;
    f32 roll = 0.0f;
    f32 lift = 0.0f;
    f32 toMag = 0.0f;  // How far the left hand is from where it normally holds the gun
    f32 toBelt = 0.0f; // Then on to the belt
    f32 toBolt = 0.0f;
    f32 toThrow = 0.0f;
    f32 pulled = 0.0f; // How far the magazine is below where it belongs
    Frame upper;
    Frame first;
    Frame second;
    Frame hand;
    Vec3f root;
    Vec3f shoulders[2]; // Right, left
    Vec3f high;
    Vec3f low;
    Vec3f support;
    Vec3f pole;
    Vec3f belt;
    Vec3s from[10]; // The game's own animation, from JOINT_UPPER on
    f32 mix = Smooth(pose->reloadMix);
    f32 tuck = Smooth(pose->tuck);
    s32 i;

    for (i = 0; i < ARRAY_COUNT(from); i++) {
        from[i] = joints[JOINT_UPPER + i];
    }

    place->scale = scale * GUN_SIZE * sSize[pose->gun];
    place->hasMag = pose->gun == GUN_AK;
    place->hasShell = false;
    place->open = 0.0f;
    place->magPos.x = place->magPos.y = place->magPos.z = 0.0f;

    if (mix > 0.0f) {
        f32 t = pose->reload;

        if (pose->gun == GUN_REVOLVER) {
            // Barrel up to shake the cases out, and down again for the new ones
            f32 up = Ramp(t, 0.14f, 0.25f) * (1.0f - Ramp(t, 0.32f, 0.46f));
            f32 down = Ramp(t, 0.4f, 0.55f) * (1.0f - Ramp(t, 0.72f, 0.84f));

            place->open = Ramp(t, REVOLVER_OPEN, 0.2f) * (1.0f - Ramp(t, 0.75f, REVOLVER_SHUT));
            roll = (0.5f * up) + (0.35f * down) - (0.45f * Ramp(t, 0.72f, 0.78f) * (1.0f - Ramp(t, 0.8f, 0.92f)));
            lift = (0.95f * up) - (0.3f * down);
            toMag = mix * Ramp(t, 0.0f, 0.12f) * (1.0f - Ramp(t, 0.84f, 1.0f));
            toBelt = mix * Ramp(t, 0.29f, 0.42f) * (1.0f - Ramp(t, 0.48f, 0.62f));
            place->hasShell = (t > 0.45f) && (t < REVOLVER_LOAD + 0.03f);
        } else if (pose->gun == GUN_FLAMER) {
            // Turns the valve
            roll = 0.3f * Ramp(t, 0.0f, 0.2f) * (1.0f - Ramp(t, 0.8f, 1.0f));
            toMag = mix * Ramp(t, 0.0f, 0.2f) * (1.0f - Ramp(t, 0.8f, 1.0f));
        } else if (pose->gun != GUN_AK) {
            // From the belt into the tube or drum, and again for the next one
            roll = 0.55f - (0.10f * Ramp(t, 0.35f, 0.5f) * (1.0f - Ramp(t, 0.5f, 0.8f)));
            lift = 0.25f;
            toMag = mix;
            toBelt = mix * (1.0f - Ramp(t, 0.08f, 0.5f) + Ramp(t, 0.72f, 1.0f));
            place->hasShell = (t < 0.7f) && (mix > 0.5f);
        } else {
            roll = 0.42f * Ramp(t, 0.0f, 0.13f) * (1.0f - Ramp(t, 0.6f, 0.74f));
            lift = 0.3f * Ramp(t, 0.0f, 0.13f) * (1.0f - Ramp(t, 0.6f, 0.74f));
            pulled = Ramp(t, 0.13f, 0.2f) * (1.0f - Ramp(t, 0.54f, 0.6f));
            if (pose->wasEmpty) {
                // Pulls it out, tosses it to the side in one move, gets a new one and pulls the bolt.
                roll -= 0.25f * Ramp(t, 0.64f, 0.74f) * (1.0f - Ramp(t, 0.88f, 1.0f));
                toMag = Ramp(t, 0.0f, 0.12f) * (1.0f - Ramp(t, 0.87f, 1.0f));
                toThrow = Ramp(t, 0.17f, 0.3f) * (1.0f - Ramp(t, 0.3f, 0.4f));
                toBelt = Ramp(t, 0.29f, 0.4f) * (1.0f - Ramp(t, 0.44f, 0.55f));
                toBolt = Ramp(t, 0.66f, 0.76f);
                place->hasMag = (t < AK_MAG_THROWN) || (t > 0.41f);
            } else {
                // Puts it away and gets a full one.
                toMag = Ramp(t, 0.0f, 0.12f) * (1.0f - Ramp(t, 0.62f, AK_QUICK_END));
                toBelt = Ramp(t, 0.19f, 0.34f) * (1.0f - Ramp(t, 0.42f, 0.55f));
                place->hasMag = (t < 0.33f) || (t > 0.4f);
            }
            toMag *= mix;
            toBelt *= mix;
            toThrow *= mix;
        }
        roll *= mix;
        lift *= mix;
        aim *= 1.0f - (0.45f * mix * ((pose->gun != GUN_AK)  ? 1.0f
                                       : pose->wasEmpty ? (1.0f - Ramp(t, 0.86f, 1.0f))
                                                        : (1.0f - Ramp(t, 0.6f, AK_QUICK_END))));
    }
    aim *= 1.0f - tuck;

    // The back: a rifle needs one shoulder in front of the other, and everyone leans into the recoil.
    twist = sTwist[pose->gun] - (0.15f * (1.0f - aim)) + pose->push + pose->swayYaw;
    lean = 0.14f + (pitch * 0.35f * aim) - pose->lean + pose->swayZ;
    upper.x.x = 0.0f;
    upper.x.y = Math_CosF(lean);
    upper.x.z = Math_SinF(lean);
    upper.z.x = 1.0f;
    upper.z.y = upper.z.z = 0.0f;
    {
        // Turned to the right, so that the left shoulder is in front
        f32 sin = Math_SinF(twist);
        f32 cos = Math_CosF(twist);
        f32 z = upper.x.z;

        upper.x.x = -z * sin;
        upper.x.z = z * cos;
        upper.z.x = cos;
        upper.z.z = sin;
    }
    Turn(&upper.x, &upper.z, pose->swayX);
    upper.y = Cross(&upper.z, &upper.x);
    // Upside down he keeps the shape he had before, and turns along with his hips.
    if (pose->isUpright) {
        SetJoint(&sLastUpper, rootFrame, &upper);
    }
    joints[JOINT_UPPER] = sLastUpper;

    root.x = joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale;
    root.y = joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale;
    root.z = joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale;
    for (i = 0; i < 2; i++) {
        shoulders[i] = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * (i ? 1.0f : -1.0f));
    }

    // At the shoulder, or in front of the belly with the barrel down to the left
    pitch = (pitch * aim) + (0.62f * (1.0f - aim)) - lift + (pose->swap * 0.7f);
    twist = 0.75f * (1.0f - aim);
    // Up and across his chest during a roll
    pitch += (-0.55f - pitch) * tuck;
    twist += (0.95f - twist) * tuck;
    pitch -= pose->rise;
    twist += pose->side;
    place->axes.z.x = Math_SinF(twist) * Math_CosF(pitch);
    place->axes.z.y = -Math_SinF(pitch);
    place->axes.z.z = Math_CosF(twist) * Math_CosF(pitch);
    place->axes.y.x = place->axes.y.z = 0.0f;
    place->axes.y.y = 1.0f;
    MakeSquare(&place->axes.y, &place->axes.z);
    place->axes.x = Cross(&place->axes.y, &place->axes.z);
    Turn(&place->axes.x, &place->axes.y, -roll + pose->tilt);

    high = shoulders[0];
    low = shoulders[0];
    // Further to the side when he aims up, past his big head
    high.x += (sHigh[pose->gun][0] - (CLAMP(-pitch, 0.0f, 1.0f) * ((pose->gun == GUN_LAUNCHER) ? 6.5f : 3.5f))) * scale;
    high.y += sHigh[pose->gun][1] * scale;
    AddScaled(&high, &place->axes.z, sHigh[pose->gun][2] * scale);
    if (pose->gun == GUN_REVOLVER) {
        // Up to where he, and whoever plays, can see what he's doing
        f32 up = Ramp(pose->reload, 0.0f, 0.16f) * (1.0f - Ramp(pose->reload, 0.84f, 1.0f)) * pose->reloadMix;

        high.x -= 6.0f * up * scale;
        high.y += 7.5f * up * scale;
    }
    low.x += sLow[0] * scale;
    low.y += sLow[1] * scale;
    low.z += sLow[2] * scale;
    place->pos = Mix(&low, &high, aim);
    low = Offset(&shoulders[0], &upper, sTuck[1] * scale, 0.0f, 0.0f);
    low.x += sTuck[0] * scale;
    low.z += sTuck[2] * scale;
    place->pos = Mix(&place->pos, &low, tuck);
    AddScaled(&place->pos, &place->axes.z, -pose->back * scale);
    place->pos.y += pose->rise * 3.0f * scale; // Turns around the stock instead of the grip
    AddScaled(&place->pos, &pose->bob, 1.0f);
    place->pos.y -= pose->swap * 5.0f * scale;

    // The left hand
    belt = root;
    belt.x += 5.5f * scale;
    belt.y += 0.5f * scale;
    belt.z += 3.0f * scale;
    support = sSupport[pose->gun];
    if (pose->gun == GUN_SHOTGUN) {
        support.z -= pose->pump * PUMP_LENGTH; // He pulls it, and pushes it back.
    }
    support = OnGun(place, &support);
    high = OnGun(place, &sMagWell[pose->gun]);
    support = Mix(&support, &high, toMag);
    low = support;
    AddScaled(&low, &place->axes.y, -2.6f * pulled * place->scale);
    if (toThrow > 0.0f) {
        // Out to his left, at the height of his chest
        Vec3f out = root;

        out.x += 13.0f * scale;
        out.y += 4.0f * scale;
        out.z += 6.0f * scale;
        low = Mix(&low, &out, toThrow);
    }
    low = Mix(&low, &belt, toBelt);
    if (((toBelt > 0.0f) || (pulled > 0.0f)) && (pose->gun == GUN_AK)) {
        // The magazine goes along with it.
        Vec3f moved = low;

        AddScaled(&moved, &support, -1.0f);
        place->magPos.x = Dot(&moved, &place->axes.x) / place->scale;
        place->magPos.y = Dot(&moved, &place->axes.y) / place->scale;
        place->magPos.z = Dot(&moved, &place->axes.z) / place->scale;
    }
    support = low;
    if (toBolt > 0.0f) {
        Vec3f bolt = sBolt[pose->gun];

        // It flies forward without his hand, which lets go of it at the back.
        bolt.z -= CLAMP((pose->reload - 0.75f) / 0.045f, 0.0f, 1.0f) * BOLT_LENGTH;
        bolt = OnGun(place, &bolt);
        support = Mix(&support, &bolt, toBolt * toMag);
    }
    place->shellPos = support;
    AddScaled(&place->shellPos, &place->axes.y, 0.6f * scale);

    for (i = 0; i < 2; i++) {
        s32 arm = i ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        f32 upperArm = shape->upperArm;
        f32 forearm = shape->forearm;
        f32 grip = 0.0f; // On the magazine
        Frame fist;
        Vec3f to;

        if (i == 0) {
            to.x = -sGrip[pose->gun][0];
            to.y = -sGrip[pose->gun][1];
            to.z = -sGrip[pose->gun][2];
            to = OnGun(place, &to);
            hand.x = place->axes.y;
            hand.y = place->axes.z;
            hand.z = place->axes.x;
            GunPose_TiltHand(pose->gun, &hand.x, &hand.y, &hand.z, false);
            pole.x = -0.75f;
            pole.y = -0.8f;
            pole.z = -0.3f;
        } else {
            // Under the barrel with the palm up. A magazine is held from the side instead, with his fist around it.
            to = support;
            hand.x = place->axes.z;
            hand.y = to;
            AddScaled(&hand.y, &shoulders[1], -1.0f);
            Normalize(&hand.y);
            if (pose->gun == GUN_AK) {
                grip = toMag * (1.0f - toBolt);
                fist.x = place->axes.y;
                AddScaled(&fist.x, &place->axes.z, -0.36f); // It isn't quite upright.
                Normalize(&fist.x);
                fist.y = hand.y;
                AddScaled(&fist.y, &place->axes.x, -0.6f);
                MakeSquare(&fist.y, &fist.x);
                fist.z = Cross(&fist.x, &fist.y);
            }
            AddScaled(&hand.y, &place->axes.y, 0.35f);
            // Down, but out and back when the hand itself is down there, or the elbow would flip over
            f32 k = MAX(CLAMP(toBelt, 0.0f, 1.0f), tuck);

            pole.x = 0.5f + (0.6f * k);
            pole.y = -1.0f + (0.8f * k);
            pole.z = -0.8f * k;
        }
        MakeSquare(&hand.y, &hand.x);
        hand.z = Cross(&hand.x, &hand.y);
        AddScaled(&to, &hand.y, -shape->hand * (1.0f - grip));
        if (grip > 0.0f) {
            AddScaled(&to, &fist.y, -shape->hand * grip);
        }
        if (i == 1) {
            // Never completely straight, because then the elbow would jump back and forth with every small movement.
            f32 length = upperArm + forearm;
            f32 dist;
            f32 over;

            high = to;
            AddScaled(&high, &shoulders[1], -1.0f);
            dist = Normalize(&high);
            place->stretch = CLAMP(dist / (length * 0.93f), 1.0f, MAX_STRETCH);
            upperArm *= place->stretch;
            forearm *= place->stretch;
            length *= place->stretch;
            over = (dist - (length * 0.93f)) / (length * 0.05f);
            if (over > 0.0f) {
                to = shoulders[1];
                AddScaled(&to, &high, length * (0.93f + (0.05f * (over / (1.0f + over)))));
            }
        }
        Bend(&shoulders[i], &to, upperArm, forearm, &pole, -1.0f, &first, &second);
        SetJoint(&joints[arm], &upper, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        SetJoint(&joints[arm + 2], &second, &hand);
        if (grip > 0.0f) {
            Vec3s held;

            SetJoint(&held, &second, &fist);
            BlendJoint(&joints[arm + 2], &held, grip);
        }
    }

    // Looking along the barrel
    hand.x.x = 0.0f;
    pitch = (pose->pitch * aim * 0.8f) - (pose->rise * 0.35f);
    hand.x.y = -Math_SinF(pitch);
    hand.x.z = Math_CosF(pitch);
    hand.y.x = 0.0f;
    hand.y.y = -1.0f;
    hand.y.z = 0.0f;
    MakeSquare(&hand.y, &hand.x);
    hand.z = Cross(&hand.x, &hand.y);
    SetJoint(&joints[JOINT_HEAD], &upper, &hand);

    for (i = 0; i < ARRAY_COUNT(from); i++) {
        Vec3s posed = joints[JOINT_UPPER + i];
        f32 k = (((JOINT_UPPER + i) == JOINT_UPPER) || ((JOINT_UPPER + i) == JOINT_HEAD)) ? pose->body : pose->arms;

        joints[JOINT_UPPER + i] = from[i];
        BlendJoint(&joints[JOINT_UPPER + i], &posed, k);
    }

    high.x = 0.0f;
    high.y = sMuzzle[pose->gun][0];
    high.z = sMuzzle[pose->gun][1];
    place->muzzle = OnGun(place, &high);
    high.x = -0.9f;
    high.y = sPort[pose->gun][0];
    high.z = sPort[pose->gun][1];
    place->port = OnGun(place, &high);
}
