#include "vehicle_body.h"

// Link on the vehicles. The game has no animations for sitting on anything but a horse, so the joints are calculated:
// first the hips go in the seat, then the back leans until the hands can reach, and then the arms and legs bend to where
// they have to be. Everything here is in the vehicle's directions: +X left, +Y up, +Z forwards.

#define BIKE_SEAT_HEIGHT 26.0f
#define BIKE_REAR_HEIGHT 29.3f
#define CAR_SEAT_SIDE 14.2f
#define MAX_STRETCH 1.25f

// Where the left (side 1) or right (side -1) hand holds on, and which way its thumb points
static void GetGrip(const RiderPose* pose, f32 side, Vec3f* grip, Vec3f* thumb) {
    if (pose->isGunner) {
        // The two upright handles behind the pin
        f32 sin = Math_SinF(pose->aimPitch);
        f32 cos = Math_CosF(pose->aimPitch);
        f32 y = (0.9f * cos) + (5.1f * sin);
        f32 z = (0.9f * sin) - (5.1f * cos);

        grip->x = (side * 2.0f * Math_CosF(pose->aimYaw)) + (z * Math_SinF(pose->aimYaw));
        grip->y = DOOR_GUN_HEIGHT + y;
        grip->z = DOOR_GUN_OUT + (z * Math_CosF(pose->aimYaw)) - (side * 2.0f * Math_SinF(pose->aimYaw));
        thumb->x = sin * Math_SinF(pose->aimYaw);
        thumb->y = cos;
        thumb->z = sin * Math_CosF(pose->aimYaw);
        return;
    }
    if (pose->isPassenger) {
        // Around the driver's waist, or on his own knees
        grip->x = pose->isBike ? (side * 4.6f) : (-CAR_SEAT_SIDE + (side * 3.2f));
        grip->y = pose->isBike ? 34.5f : 23.5f;
        grip->z = pose->isBike ? -7.5f : 2.5f;
        thumb->x = pose->isBike ? 0.0f : -side;
        thumb->y = pose->isBike ? 1.0f : 0.0f;
        thumb->z = 0.0f;
        if (pose->isBike && pose->isAlone) {
            // On his own knees
            grip->x = side * 6.0f;
            grip->y = 31.0f;
            grip->z = -6.0f;
            thumb->x = -side;
            thumb->y = 0.0f;
        }
        return;
    }
    if (pose->isBike) {
        // Around the slanted steering head
        static const Vec3f sAxis = { 0.0f, 0.9272f, -0.3746f };
        Vec3f arm = { 10.0f, 6.0f, 1.2f };
        Vec3f turned;
        f32 sin = Math_SinF(pose->steer);
        f32 cos = Math_CosF(pose->steer);
        s32 i;

        arm.x *= side;
        thumb->x = -side;
        thumb->y = 0.0f;
        thumb->z = 0.0f;
        for (i = 0; i < 2; i++) {
            Vec3f* v = (i == 0) ? &arm : thumb;
            f32 along = Dot(&sAxis, v);

            turned = Cross(&sAxis, v);
            v->x = (v->x * cos) + (turned.x * sin) + (sAxis.x * along * (1.0f - cos));
            v->y = (v->y * cos) + (turned.y * sin) + (sAxis.y * along * (1.0f - cos));
            v->z = (v->z * cos) + (turned.z * sin) + (sAxis.z * along * (1.0f - cos));
        }
        grip->x = arm.x;
        grip->y = 27.4f + arm.y;
        grip->z = 9.5f + arm.z;
    } else {
        // The rim of the steering wheel, a little above the middle
        f32 angle = (side * 0.35f) + CLAMP(pose->steer * 1.8f, -0.8f, 0.8f);
        f32 out = side * Math_CosF(angle);
        f32 up = side * Math_SinF(angle);

        grip->x = 14.2f + (4.0f * out);
        grip->y = 27.6f + (4.0f * 0.95f * up);
        grip->z = 5.8f + (4.0f * 0.32f * up);
        thumb->x = -up * side;
        thumb->y = 0.95f * out * side;
        thumb->z = 0.32f * out * side;
    }
}

f32 VehiclePose_GetLegGap(s32 form) {
    const FormShape* shape = &sShapes[form];

    return BIKE_SEAT_HEIGHT + shape->seat - (shape->thighLength + shape->shinLength + shape->sole);
}

f32 VehiclePose_GetShortness(s32 form) {
    return CLAMP(VehiclePose_GetLegGap(form) * 0.2f, 0.0f, 1.0f);
}

// Where the foot has to be, on the ground or on its way to the next step
static f32 GetStep(const RiderPose* pose, f32 side, f32 reach, const Vec3f* hip, Vec3f* step) {
    f32 walk = pose->walk + ((side > 0.0f) ? 0.0f : 0.5f);
    f32 along;
    f32 lift = 0.0f;

    walk -= (walk >= 1.0f) ? 1.0f : 0.0f;
    if (walk < 0.5f) {
        // Staying where it is while the bike rolls back
        along = (walk * 2.0f) - 0.5f;
    } else {
        along = 0.5f - ((walk - 0.5f) * 2.0f);
        lift = Math_SinF((walk - 0.5f) * 6.2831853f) * 2.5f;
    }
    step->x = side * 9.5f;
    step->z = hip->z + 2.5f + (along * pose->stride);
    step->y = (-pose->groundHeight - (pose->groundNormal.x * step->x) - (pose->groundNormal.z * step->z)) /
              pose->groundNormal.y;
    step->y += lift;
    // Tiptoes for whoever can't reach it with flat feet
    return CLAMP(((hip->y - step->y) - reach) * 0.22f, 0.0f, 1.1f);
}

void VehiclePose_Get(const RiderPose* pose, Vec3s* joints, f32* stretch) {
    const FormShape* shape = &sShapes[pose->form];
    static const Vec3f sUp = { 0.0f, 1.0f, 0.0f };
    static const Vec3f sLeft = { 1.0f, 0.0f, 0.0f };
    Frame world = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    Frame waist;
    Frame upper;
    Frame first;
    Frame second;
    Frame end;
    Vec3f left = { 1.0f, 0.0f, 0.0f }; // Of his shoulders
    Vec3f hip;
    Vec3f root;
    Vec3f seat;
    Vec3f pole;
    f32 angle;
    f32 pelvis;
    f32 shortness = 0.0f;
    f32 swing = 0.0f; // To the side of the foot that is down, positive is left
    f32 roll = 0.0f;
    f32 reach = (shape->upperArm + shape->forearm) * 0.97f;
    s32 i;

    if (pose->isGunner) {
        // On the edge of the floor
        seat.x = 0.0f;
        seat.y = 18.5f;
        seat.z = 20.5f;
        angle = 0.05f;
        left.x = Math_CosF(pose->aimYaw * 0.45f);
        left.z = -Math_SinF(pose->aimYaw * 0.45f);
    } else if (pose->isBike) {
        seat.x = 0.0f;
        seat.y = BIKE_SEAT_HEIGHT + (pose->stand * 3.0f);
        seat.z = -6.5f - (pose->lean * 3.0f);
        angle = 0.35f - (pose->lean * 0.3f);
        // Short riders move to the edge of the saddle, over the foot that is down. The other leg stays over the bike.
        shortness = VehiclePose_GetShortness(pose->form);
        swing = pose->feet * Math_SinF(pose->walk * 6.2831853f);
        seat.x += swing * shortness * 2.6f;
        seat.y -= fabsf(swing) * shortness * 0.8f;
        roll = swing * shortness;
        if (pose->isPassenger) {
            seat.y += BIKE_REAR_HEIGHT - BIKE_SEAT_HEIGHT;
            seat.z -= 11.0f;
            angle = 0.15f;
        }
    } else {
        seat.x = pose->isPassenger ? -CAR_SEAT_SIDE : CAR_SEAT_SIDE;
        seat.y = 16.8f;
        seat.z = -5.0f;
        angle = -0.18f;
        if (pose->form == PLAYER_FORM_DEKU) {
            // Too small to see over the dashboard
            seat.y += 8.0f;
            seat.z += 2.0f;
        }
    }
    hip = seat;
    hip.y += shape->seat;

    // Lean forwards until both hands can get there.
    for (i = 0; i < 24; i++) {
        s32 side;
        s32 isClose = true;

        pelvis = angle * (pose->isBike ? 0.6f : 1.0f);
        // The hip above the foot that is down hangs a little lower, and the back stays more upright than the bike.
        waist.x.x = -Math_SinF(roll * 0.4f) * Math_CosF(pelvis);
        waist.x.y = -Math_CosF(roll * 0.4f) * Math_CosF(pelvis);
        waist.x.z = -Math_SinF(pelvis);
        waist.z = sLeft;
        MakeSquare(&waist.z, &waist.x);
        waist.y = Cross(&waist.z, &waist.x);
        upper.x.x = -Math_SinF(roll * 0.17f) * Math_CosF(angle);
        upper.x.y = Math_CosF(roll * 0.17f) * Math_CosF(angle);
        upper.x.z = Math_SinF(angle);
        upper.z = left;
        MakeSquare(&upper.z, &upper.x);
        upper.y = Cross(&upper.z, &upper.x);

        root = Offset(&hip, &waist, -(shape->lower + shape->thigh.x), -shape->thigh.y, 0.0f);
        for (side = -1; side <= 1; side += 2) {
            Vec3f shoulder = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
            Vec3f grip;
            Vec3f thumb;

            GetGrip(pose, side, &grip, &thumb);
            AddScaled(&grip, &shoulder, -1.0f);
            if (sqrtf(Dot(&grip, &grip)) > (reach + (shape->hand * 0.9f))) {
                isClose = false;
            }
        }
        if (isClose || (angle > 1.0f)) {
            break;
        }
        angle += 0.05f;
    }

    bzero(joints, sizeof(Vec3s) * POSE_JOINT_COUNT);
    joints[JOINT_ROOT_POS].x = (s16)(s32)((root.x - pose->origin.x) * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].y = (s16)(s32)((root.y - pose->origin.y) * 100.0f / shape->rootScale);
    joints[JOINT_ROOT_POS].z = (s16)(s32)((root.z - pose->origin.z) * 100.0f / shape->rootScale);
    SetJoint(&joints[JOINT_WAIST], &world, &waist);
    SetJoint(&joints[JOINT_UPPER], &world, &upper);

    // Looking ahead, and into the corner
    angle = CLAMP(pose->steer * 1.2f, -0.6f, 0.6f);
    end.x.x = Math_SinF(angle);
    end.x.y = 0.0f;
    end.x.z = Math_CosF(angle);
    end.y.x = 0.0f;
    end.y.y = -1.0f;
    end.y.z = 0.0f;
    if (pose->isGunner) {
        // Along the barrel
        angle = pose->aimYaw * 0.9f;
        end.x.x = Math_SinF(angle) * Math_CosF(pose->aimPitch * 0.8f);
        end.x.y = -Math_SinF(pose->aimPitch * 0.8f);
        end.x.z = Math_CosF(angle) * Math_CosF(pose->aimPitch * 0.8f);
        MakeSquare(&end.y, &end.x);
    }
    end.z = Cross(&end.x, &end.y);
    SetJoint(&joints[JOINT_HEAD], &upper, &end);
    joints[JOINT_HAT].z = 19902;
    joints[JOINT_SHEATH].x = -16384;
    joints[JOINT_SHEATH].y = 27240;
    joints[JOINT_SHEATH].z = -730;

    for (i = -1; i <= 1; i += 2) {
        f32 side = i;
        s32 arm = (i > 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i > 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        Vec3f from = Offset(&root, &upper, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        Vec3f to;
        Vec3f thumb;
        f32 down = 0.0f;
        f32 toes = pose->isBike ? 0.5f : 1.0f; // The part of the foot that is in front of where it stands
        f32 longer = 1.0f;

        GetGrip(pose, side, &to, &thumb);
        end.x = thumb;
        end.y = to; // Along the fingers
        AddScaled(&end.y, &from, -1.0f);
        Normalize(&end.y);
        end.y.y -= 0.15f;
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        AddScaled(&to, &end.y, -shape->hand);
        pole.x = side * (pose->isBike ? 0.9f : 0.55f);
        pole.y = -0.7f;
        pole.z = -0.2f;
        Bend(&from, &to, shape->upperArm, shape->forearm, &pole, -1.0f, &first, &second);
        SetJoint(&joints[arm], &upper, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        SetJoint(&joints[arm + 2], &second, &end);

        from = Offset(&root, &waist, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        if (pose->isGunner) {
            // The step below the door
            to.x = 5.0f * side;
            to.y = 12.2f;
            to.z = 30.5f;
            angle = -0.1f;
            pole.x = side * 0.3f;
            pole.y = 0.8f;
            pole.z = 1.0f;
        } else if (pose->isBike) {
            to.x = 7.6f * side;
            to.y = 13.1f;
            to.z = -4.5f;
            angle = -0.1f;
            if (pose->isPassenger) {
                to.y = 14.5f;
                to.z = -14.0f;
            }
            pole.x = side * 0.45f;
            pole.y = 0.5f;
            pole.z = 1.0f;
            if (pose->feet > 0.0f) {
                Vec3f step;
                f32 point = GetStep(pose, side, shape->thighLength + shape->shinLength + shape->sole, &from, &step);

                // Short riders keep the other foot on its peg.
                down = pose->feet * (1.0f + ((CLAMP(swing * side * 1.6f, 0.0f, 1.0f) - 1.0f) * shortness));
                AddScaled(&step, &to, -1.0f);
                AddScaled(&to, &step, down);
                angle += (-point - angle) * down;
                toes += point * 0.55f * down;
            }
        } else {
            to.x = (pose->isPassenger ? -CAR_SEAT_SIDE : CAR_SEAT_SIDE) + (2.6f * side);
            to.y = 14.0f;
            to.z = 11.0f;
            angle = 0.65f;
            pole.x = side * 0.25f;
            pole.y = 1.0f;
            pole.z = 0.2f;
        }
        // Toes
        end.x.x = side * 0.12f;
        end.x.y = Math_SinF(angle);
        end.x.z = Math_CosF(angle);
        Normalize(&end.x);
        end.y.x = -sUp.x;
        end.y.y = -sUp.y;
        end.y.z = -sUp.z;
        MakeSquare(&end.y, &end.x);
        end.z = Cross(&end.x, &end.y);
        // The ball of the foot goes on the peg or pedal.
        AddScaled(&to, &end.x, -shape->toes * toes);
        AddScaled(&to, &end.y, -shape->sole);
        if (down > 0.0f) {
            end.z = to;
            AddScaled(&end.z, &from, -1.0f);
            longer = sqrtf(Dot(&end.z, &end.z)) / ((shape->thighLength + shape->shinLength) * 0.985f);
            longer = 1.0f + ((CLAMP(longer, 1.0f, MAX_STRETCH) - 1.0f) * down);
            end.z = Cross(&end.x, &end.y);
        }
        if (stretch) {
            stretch[(i > 0) ? 0 : 1] = longer;
        }
        Bend(&from, &to, shape->thighLength * longer, shape->shinLength * longer, &pole, 1.0f, &first, &second);
        SetJoint(&joints[leg], &waist, &first);
        SetJoint(&joints[leg + 1], &first, &second);
        SetJoint(&joints[leg + 2], &second, &end);
    }
}
