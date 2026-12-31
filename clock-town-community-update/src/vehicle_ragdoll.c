#include "vehicle_ragdoll.h"
#include "vehicle_body.h"

// Link after a crash, or a guard who dies. The body is a set of points with a fixed or limited distance between them, which fall, slide and
// bump into walls. The joints are then calculated from where the points are.

enum {
    POINT_WAIST,
    POINT_LEFT_HIP,
    POINT_RIGHT_HIP,
    POINT_LEFT_SHOULDER,
    POINT_RIGHT_SHOULDER,
    POINT_HEAD,
    POINT_LEFT_ELBOW,
    POINT_RIGHT_ELBOW,
    POINT_LEFT_HAND,
    POINT_RIGHT_HAND,
    POINT_LEFT_KNEE,
    POINT_RIGHT_KNEE,
    POINT_LEFT_FOOT,
    POINT_RIGHT_FOOT,
    POINT_SPEAR_HEAD,
    POINT_SPEAR_BUTT,
    BODY_POINT_COUNT = POINT_SPEAR_HEAD,
};

#define SPEAR_AHEAD 42.0f // From the hand
#define SPEAR_BEHIND 35.6f

#define STEPS 4 // For each update
#define GRAVITY 1.4f
#define MAX_SPEED 40.0f

// How easily each point is moved by the others
static const f32 sLightness[RAGDOLL_POINT_COUNT] = { 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.6f, 1.0f,
                                                     1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                                     1.2f, 1.2f };

typedef struct {
    f32 neck; // From the waist
    f32 head; // From the neck to the middle of the head
    f32 headRadius;
    f32 torsoRadius;
} HeadShape;

static const HeadShape sHeads[] = {
    { 13.9f, 6.0f, 5.5f, 3.5f }, // Fierce Deity
    { 26.8f, 9.0f, 9.0f, 12.0f }, // Goron
    { 18.1f, 5.5f, 5.5f, 3.5f }, // Zora
    { 7.1f, 7.0f, 7.0f, 3.0f }, // Deku
    { 10.0f, 5.5f, 5.0f, 3.0f }, // Human
    { 22.0f, 5.5f, 5.0f, 4.5f }, // Soldier
};

static Vec3f Sub(const Vec3f* a, const Vec3f* b) {
    Vec3f result = *a;

    AddScaled(&result, b, -1.0f);
    return result;
}

static Frame FromJoint(const Frame* parent, const Vec3s* joint) {
    f32 sx = Math_SinS(joint->x);
    f32 cx = Math_CosS(joint->x);
    f32 sy = Math_SinS(joint->y);
    f32 cy = Math_CosS(joint->y);
    f32 sz = Math_SinS(joint->z);
    f32 cz = Math_CosS(joint->z);
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Frame result;

    result.x = Offset(&zero, parent, cz * cy, sz * cy, -sy);
    result.y = Offset(&zero, parent, (cz * sy * sx) - (sz * cx), (sz * sy * sx) + (cz * cx), cy * sx);
    result.z = Cross(&result.x, &result.y);
    return result;
}

static void AddLink(Ragdoll* ragdoll, s32 a, s32 b, f32 min, f32 max) {
    RagdollLink* link = &ragdoll->links[ragdoll->linkCount++];

    link->a = a;
    link->b = b;
    link->min = min;
    link->max = max;
}

static void MakeLinks(Ragdoll* ragdoll) {
    const FormShape* shape = &sShapes[ragdoll->form];
    const HeadShape* head = &sHeads[ragdoll->form];
    f32 hipDown = shape->lower + shape->thigh.x;
    f32 hip = sqrtf(SQ(hipDown) + SQ(shape->thigh.y) + SQ(shape->thigh.z));
    f32 shoulder = sqrtf(SQ(shape->shoulder.x) + SQ(shape->shoulder.y) + SQ(shape->shoulder.z));
    f32 side = sqrtf(SQ(hipDown + shape->shoulder.x) + SQ(shape->shoulder.z - shape->thigh.z));
    f32 cross = sqrtf(SQ(hipDown + shape->shoulder.x) + SQ(shape->shoulder.z + shape->thigh.z));
    f32 headUp = head->neck + head->head;
    f32 headSide = sqrtf(SQ(headUp - shape->shoulder.x) + SQ(shape->shoulder.z));
    f32 forearm = shape->forearm + shape->hand;
    s32 i;

    ragdoll->linkCount = 0;
    AddLink(ragdoll, POINT_LEFT_HIP, POINT_RIGHT_HIP, shape->thigh.z * 2.0f, shape->thigh.z * 2.0f);
    AddLink(ragdoll, POINT_LEFT_SHOULDER, POINT_RIGHT_SHOULDER, shape->shoulder.z * 2.0f, shape->shoulder.z * 2.0f);
    AddLink(ragdoll, POINT_WAIST, POINT_HEAD, headUp * 0.88f, headUp);
    AddLink(ragdoll, POINT_LEFT_KNEE, POINT_RIGHT_KNEE, shape->thigh.z * 1.6f, shape->thighLength * 1.7f);
    AddLink(ragdoll, POINT_LEFT_FOOT, POINT_RIGHT_FOOT, shape->thigh.z * 1.6f, 1000.0f);
    for (i = 0; i < 2; i++) {
        AddLink(ragdoll, POINT_WAIST, POINT_LEFT_HIP + i, hip, hip);
        AddLink(ragdoll, POINT_WAIST, POINT_LEFT_SHOULDER + i, shoulder, shoulder);
        // The back bends and twists a little.
        AddLink(ragdoll, POINT_LEFT_SHOULDER + i, POINT_LEFT_HIP + i, side * 0.72f, side * 1.02f);
        AddLink(ragdoll, POINT_LEFT_SHOULDER + i, POINT_RIGHT_HIP - i, cross * 0.75f, cross * 1.02f);
        AddLink(ragdoll, POINT_HEAD, POINT_LEFT_SHOULDER + i, headSide * 0.8f, headSide * 1.12f);
        AddLink(ragdoll, POINT_LEFT_SHOULDER + i, POINT_LEFT_ELBOW + i, shape->upperArm, shape->upperArm);
        AddLink(ragdoll, POINT_LEFT_ELBOW + i, POINT_LEFT_HAND + i, forearm, forearm);
        AddLink(ragdoll, POINT_LEFT_HIP + i, POINT_LEFT_KNEE + i, shape->thighLength, shape->thighLength);
        AddLink(ragdoll, POINT_LEFT_KNEE + i, POINT_LEFT_FOOT + i, shape->shinLength, shape->shinLength);
        // Elbows and knees never get quite straight, so it's always clear which way they bend.
        AddLink(ragdoll, POINT_LEFT_SHOULDER + i, POINT_LEFT_HAND + i, (shape->upperArm + forearm) * 0.4f,
                (shape->upperArm + forearm) * 0.98f);
        AddLink(ragdoll, POINT_LEFT_HIP + i, POINT_LEFT_FOOT + i, (shape->thighLength + shape->shinLength) * 0.4f,
                (shape->thighLength + shape->shinLength) * 0.98f);
        // Stay out of the body.
        AddLink(ragdoll, POINT_LEFT_SHOULDER + i, POINT_LEFT_KNEE + i, side * 0.6f, 1000.0f);
        AddLink(ragdoll, POINT_WAIST, POINT_LEFT_HAND + i, head->torsoRadius * 1.3f, 1000.0f);
        AddLink(ragdoll, POINT_WAIST, POINT_LEFT_ELBOW + i, head->torsoRadius * 1.3f, 1000.0f);
        AddLink(ragdoll, POINT_HEAD, POINT_LEFT_HAND + i, head->headRadius, 1000.0f);
    }

    if (ragdoll->pointCount > BODY_POINT_COUNT) {
        AddLink(ragdoll, POINT_RIGHT_HAND, POINT_SPEAR_HEAD, SPEAR_AHEAD, SPEAR_AHEAD);
        AddLink(ragdoll, POINT_RIGHT_HAND, POINT_SPEAR_BUTT, SPEAR_BEHIND, SPEAR_BEHIND);
        AddLink(ragdoll, POINT_SPEAR_HEAD, POINT_SPEAR_BUTT, SPEAR_AHEAD + SPEAR_BEHIND, SPEAR_AHEAD + SPEAR_BEHIND);
    }

    for (i = 0; i < RAGDOLL_POINT_COUNT; i++) {
        ragdoll->radius[i] = (i == POINT_HEAD) ? head->headRadius : ((i < POINT_HEAD) ? head->torsoRadius : 1.8f);
    }
}

// The directions of the chest or the hips, from the waist and the two points at the other end
static Frame GetTorso(const Vec3f* pos, s32 left, f32 along, f32 across) {
    Vec3f middle = Sub(&pos[left], &pos[POINT_WAIST]);
    Vec3f square;
    Frame frame;
    f32 length = sqrtf(SQ(along) + SQ(across));

    AddScaled(&middle, &pos[left + 1], 1.0f);
    AddScaled(&middle, &pos[POINT_WAIST], -1.0f);
    frame.z = Sub(&pos[left], &pos[left + 1]);
    Normalize(&frame.z);
    MakeSquare(&middle, &frame.z);
    square = Cross(&frame.z, &middle);
    frame.x.x = frame.x.y = frame.x.z = 0.0f;
    AddScaled(&frame.x, &middle, along / length);
    AddScaled(&frame.x, &square, -across / length);
    frame.y = Cross(&frame.z, &frame.x);
    return frame;
}

static Frame GetChest(const Ragdoll* ragdoll, const Vec3f* pos) {
    const FormShape* shape = &sShapes[ragdoll->form];

    return GetTorso(pos, POINT_LEFT_SHOULDER, shape->shoulder.x, shape->shoulder.y);
}

static Frame GetHips(const Ragdoll* ragdoll, const Vec3f* pos) {
    const FormShape* shape = &sShapes[ragdoll->form];

    return GetTorso(pos, POINT_LEFT_HIP, shape->lower + shape->thigh.x, shape->thigh.y);
}

// Keeps a knee or elbow on the side where it belongs.
static void PushMiddle(Vec3f* pos, s32 from, s32 middle, s32 to, const Vec3f* dir, f32 min) {
    Vec3f out = pos[middle];
    f32 push;

    AddScaled(&out, &pos[from], -0.5f);
    AddScaled(&out, &pos[to], -0.5f);
    push = (min - Dot(&out, dir)) * 0.3f;
    if (push > 0.0f) {
        AddScaled(&pos[middle], dir, push);
        AddScaled(&pos[from], dir, -push * 0.3f);
        AddScaled(&pos[to], dir, -push * 0.7f);
    }
}

static void Solve(Ragdoll* ragdoll) {
    const FormShape* shape = &sShapes[ragdoll->form];
    Vec3f* pos = ragdoll->pos;
    Frame chest;
    Frame hips;
    s32 i;

    for (i = 0; i < ragdoll->linkCount; i++) {
        RagdollLink* link = &ragdoll->links[i];
        Vec3f dir = Sub(&pos[link->b], &pos[link->a]);
        f32 length = Normalize(&dir);
        f32 error = length - CLAMP(length, link->min, link->max);
        f32 total = sLightness[link->a] + sLightness[link->b];

        if (error != 0.0f) {
            AddScaled(&pos[link->a], &dir, error * sLightness[link->a] / total);
            AddScaled(&pos[link->b], &dir, -error * sLightness[link->b] / total);
        }
    }

    chest = GetChest(ragdoll, pos);
    hips = GetHips(ragdoll, pos);
    for (i = 0; i < 2; i++) {
        Vec3f dir = hips.y;

        dir.x = -dir.x;
        dir.y = -dir.y;
        dir.z = -dir.z;
        PushMiddle(pos, POINT_LEFT_HIP + i, POINT_LEFT_KNEE + i, POINT_LEFT_FOOT + i, &dir, shape->thighLength * 0.12f);
        dir = chest.z;
        AddScaled(&dir, &chest.z, (i == 0) ? -0.5f : -1.5f);
        AddScaled(&dir, &chest.y, -1.0f);
        Normalize(&dir);
        PushMiddle(pos, POINT_LEFT_SHOULDER + i, POINT_LEFT_ELBOW + i, POINT_LEFT_HAND + i, &dir,
                   shape->upperArm * 0.1f);
    }
}

static void Start(Ragdoll* ragdoll, s32 form, const Vec3s* joints, const VehicleBody* body, const Vec3f* velocity,
                  const Vec3f* spin, s32 hasSpear, f32 floorY) {
    const FormShape* shape = &sShapes[form];
    Frame vehicle;
    Frame chest;
    Frame hips;
    Vec3f root = body->pos;
    s32 i;

    bzero(ragdoll, sizeof(Ragdoll));
    ragdoll->form = form;
    ragdoll->pointCount = hasSpear ? RAGDOLL_POINT_COUNT : BODY_POINT_COUNT;
    MakeLinks(ragdoll);

    vehicle.x = body->left;
    vehicle.y = body->up;
    vehicle.z = body->forward;
    root = Offset(&root, &vehicle, joints[JOINT_ROOT_POS].x * 0.01f * shape->rootScale,
                  joints[JOINT_ROOT_POS].y * 0.01f * shape->rootScale,
                  joints[JOINT_ROOT_POS].z * 0.01f * shape->rootScale);
    hips = FromJoint(&vehicle, &joints[JOINT_WAIST]);
    chest = FromJoint(&vehicle, &joints[JOINT_UPPER]);
    ragdoll->pos[POINT_WAIST] = root;
    ragdoll->pos[POINT_HEAD] = Offset(&root, &chest, sHeads[form].neck + sHeads[form].head, 0.0f, 0.0f);
    for (i = 0; i < 2; i++) {
        f32 side = (i == 0) ? 1.0f : -1.0f;
        s32 arm = (i == 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i == 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        Frame first = FromJoint(&chest, &joints[arm]);
        Frame second = FromJoint(&first, &joints[arm + 1]);
        Vec3f* from = &ragdoll->pos[POINT_LEFT_SHOULDER + i];

        *from = Offset(&root, &chest, shape->shoulder.x, shape->shoulder.y, shape->shoulder.z * side);
        ragdoll->pos[POINT_LEFT_ELBOW + i] = Offset(from, &first, shape->upperArm, 0.0f, 0.0f);
        ragdoll->pos[POINT_LEFT_HAND + i] =
            Offset(&ragdoll->pos[POINT_LEFT_ELBOW + i], &second, shape->forearm + shape->hand, 0.0f, 0.0f);
        if (hasSpear && (i == 1)) {
            first = FromJoint(&second, &joints[JOINT_RIGHT_HAND]);
            from = &ragdoll->pos[POINT_RIGHT_HAND];
            ragdoll->pos[POINT_SPEAR_HEAD] = Offset(from, &first, 0.0f, -SPEAR_AHEAD, 0.0f);
            ragdoll->pos[POINT_SPEAR_BUTT] = Offset(from, &first, 0.0f, SPEAR_BEHIND, 0.0f);
        }

        first = FromJoint(&hips, &joints[leg]);
        second = FromJoint(&first, &joints[leg + 1]);
        from = &ragdoll->pos[POINT_LEFT_HIP + i];
        *from = Offset(&root, &hips, shape->lower + shape->thigh.x, shape->thigh.y, shape->thigh.z * side);
        ragdoll->pos[POINT_LEFT_KNEE + i] = Offset(from, &first, shape->thighLength, 0.0f, 0.0f);
        ragdoll->pos[POINT_LEFT_FOOT + i] =
            Offset(&ragdoll->pos[POINT_LEFT_KNEE + i], &second, shape->shinLength, 0.0f, 0.0f);
    }

    // Get rid of tension before it can fling him away.
    for (i = 0; i < 20; i++) {
        s32 k;

        Solve(ragdoll);
        for (k = 0; k < ragdoll->pointCount; k++) {
            ragdoll->pos[k].y = MAX(ragdoll->pos[k].y, floorY + ragdoll->radius[k]);
        }
    }
    for (i = 0; i < ragdoll->pointCount; i++) {
        Vec3f arm = Sub(&ragdoll->pos[i], &ragdoll->pos[POINT_WAIST]);
        Vec3f move = Cross(spin, &arm);

        AddScaled(&move, velocity, 1.0f);
        ragdoll->prev[i] = ragdoll->pos[i];
        AddScaled(&ragdoll->prev[i], &move, -1.0f / STEPS);
    }
}

void Ragdoll_Start(Ragdoll* ragdoll, s32 form, const Vec3s* joints, const VehicleBody* body, const Vec3f* velocity,
                   const Vec3f* spin) {
    Start(ragdoll, form, joints, body, velocity, spin, false, -100000.0f);
}

// Which of Link's joints matches each of a soldier's
static const u8 sSoldierJoints[SOLDIER_JOINT_COUNT] = {
    JOINT_ROOT_POS,       JOINT_ROOT,         JOINT_WAIST,      JOINT_LEFT_THIGH, JOINT_LEFT_SHIN,    JOINT_LEFT_FOOT,
    JOINT_RIGHT_THIGH,    JOINT_RIGHT_SHIN,   JOINT_RIGHT_FOOT, JOINT_UPPER,      JOINT_LEFT_SHOULDER, JOINT_LEFT_FOREARM,
    JOINT_LEFT_HAND,      JOINT_RIGHT_SHOULDER, JOINT_RIGHT_FOREARM, JOINT_RIGHT_HAND, JOINT_HEAD,
};

void Ragdoll_StartSoldier(Ragdoll* ragdoll, const Vec3s* joints, const VehicleBody* body, const Vec3f* velocity,
                          const Vec3f* spin, s32 hasSpear, f32 floorY) {
    Vec3s linkJoints[POSE_JOINT_COUNT];
    s32 i;

    bzero(linkJoints, sizeof(linkJoints));
    for (i = 0; i < SOLDIER_JOINT_COUNT; i++) {
        linkJoints[sSoldierJoints[i]] = joints[i];
    }
    Start(ragdoll, RAGDOLL_FORM_SOLDIER, linkJoints, body, velocity, spin, hasSpear, floorY);
}

void Ragdoll_GetSoldierJoints(const Ragdoll* ragdoll, const Vec3f* origin, s16 yaw, Vec3s* joints) {
    Vec3s linkJoints[POSE_JOINT_COUNT];
    s32 i;

    Ragdoll_GetJoints(ragdoll, origin, yaw, linkJoints);
    for (i = 0; i < SOLDIER_JOINT_COUNT; i++) {
        joints[i] = linkJoints[sSoldierJoints[i]];
    }
}

// Stops the movement into a surface, and part of the sliding along it.
static void Hit(Ragdoll* ragdoll, s32 point, const Vec3f* incoming, const Vec3f* normal, f32 bounce, f32 slide) {
    Vec3f move = Sub(&ragdoll->pos[point], &ragdoll->prev[point]);
    f32 into = Dot(&move, normal);
    f32 impact = -Dot(incoming, normal) * STEPS;

    AddScaled(&move, normal, -into);
    if ((point <= POINT_HEAD) && (impact > ragdoll->impact)) {
        ragdoll->impact = impact;
    }
    // What's left of the movement went into the surface.
    into = (impact > 3.0f) ? (impact * bounce / STEPS) : 0.0f;
    ragdoll->prev[point] = ragdoll->pos[point];
    AddScaled(&ragdoll->prev[point], &move, -slide);
    AddScaled(&ragdoll->prev[point], normal, -into);
}

// A surface that a point can't go through
typedef struct {
    s32 exists;
    s32 touched;
    Vec3f pos;
    Vec3f normal;
} Contact;

static void PushOut(Ragdoll* ragdoll, s32 point, Contact* contact) {
    Vec3f offset;
    f32 depth;

    if (!contact->exists) {
        return;
    }
    offset = Sub(&ragdoll->pos[point], &contact->pos);
    depth = ragdoll->radius[point] - Dot(&offset, &contact->normal);
    if (depth > 0.0f) {
        AddScaled(&ragdoll->pos[point], &contact->normal, depth);
        contact->touched = true;
    }
}

static void FindWall(Ragdoll* ragdoll, s32 point, Vec3f* from, RagdollWallFunc getWall, void* arg, Contact* wall) {
    Vec3f to = ragdoll->pos[point];
    Vec3f dir = Sub(&to, from);
    Vec3f move = Sub(&to, &ragdoll->prev[point]);

    wall->exists = false;
    Normalize(&dir);
    AddScaled(&to, &dir, ragdoll->radius[point]);
    AddScaled(&to, &move, 1.0f);
    if (getWall(arg, from, &to, &wall->pos, &wall->normal)) {
        dir = Sub(&to, from);
        if (Dot(&wall->normal, &dir) > 0.0f) {
            wall->normal.x = -wall->normal.x;
            wall->normal.y = -wall->normal.y;
            wall->normal.z = -wall->normal.z;
        }
        wall->exists = true;
    }
}

void Ragdoll_Push(Ragdoll* ragdoll, const Vec3f* at, const Vec3f* velocity) {
    s32 i;

    ragdoll->time = 0;
    ragdoll->stillTime = 0;
    for (i = 0; i < ragdoll->pointCount; i++) {
        Vec3f away = Sub(&ragdoll->pos[i], at);
        f32 near = 1.0f - (sqrtf(Dot(&away, &away)) / 30.0f);

        AddScaled(&ragdoll->prev[i], velocity, -(0.5f + (0.8f * MAX(near, 0.0f))) / STEPS);
    }
}

void Ragdoll_Throw(Ragdoll* ragdoll, const Vec3f* shift, const Vec3f* velocity) {
    Vec3f change = { 0.0f, 0.0f, 0.0f };
    s32 i;

    ragdoll->time = 0;
    ragdoll->stillTime = 0;
    // From how fast it moves as a whole
    for (i = 0; i < ragdoll->pointCount; i++) {
        Vec3f move = Sub(&ragdoll->pos[i], &ragdoll->prev[i]);

        AddScaled(&change, &move, -1.0f / ragdoll->pointCount);
    }
    AddScaled(&change, velocity, 1.0f / STEPS);
    for (i = 0; i < ragdoll->pointCount; i++) {
        AddScaled(&ragdoll->pos[i], shift, 1.0f);
        AddScaled(&ragdoll->prev[i], shift, 1.0f);
        AddScaled(&ragdoll->prev[i], &change, -1.0f);
    }
}

void Ragdoll_Update(Ragdoll* ragdoll, VehicleGroundFunc getGround, RagdollWallFunc getWall, void* arg) {
    VehicleGround ground[RAGDOLL_POINT_COUNT];
    Contact floors[RAGDOLL_POINT_COUNT];
    Contact walls[RAGDOLL_POINT_COUNT];
    Vec3f moves[RAGDOLL_POINT_COUNT];
    s32 hasGround[RAGDOLL_POINT_COUNT];
    Vec3f waist = ragdoll->pos[POINT_WAIST];
    Vec3f start = waist;
    Vec3f startHead = ragdoll->pos[POINT_HEAD];
    // Come to rest after a while, instead of twitching or sliding forever.
    f32 calm = (ragdoll->time > 50) ? 0.96f : 0.997f;
    f32 slide = (ragdoll->time > 50) ? 0.7f : 0.88f;
    s32 step;
    s32 i;
    s32 k;

    ragdoll->impact = 0.0f;
    ragdoll->time++;
    bzero(walls, sizeof(walls));
    for (step = 0; step < STEPS; step++) {
        if ((step % 2) == 0) {
            for (i = 0; i < ragdoll->pointCount; i++) {
                Vec3f from = ragdoll->pos[i];

                from.y += 12.0f;
                hasGround[i] = floors[i].exists = getGround(arg, &from, &ground[i]);
                floors[i].pos = from;
                floors[i].pos.y = ground[i].y;
                floors[i].normal = ground[i].normal;
            }
        }

        for (i = 0; i < ragdoll->pointCount; i++) {
            Vec3f move = Sub(&ragdoll->pos[i], &ragdoll->prev[i]);
            f32 speed = sqrtf(Dot(&move, &move)) * STEPS;

            ragdoll->prev[i] = ragdoll->pos[i];
            AddScaled(&ragdoll->pos[i], &move, (speed > MAX_SPEED) ? (MAX_SPEED / speed) : calm);
            ragdoll->pos[i].y -= GRAVITY / (STEPS * STEPS);
            moves[i] = Sub(&ragdoll->pos[i], &ragdoll->prev[i]);
        }

        // First the waist from where it was, then everything else from the waist, so nothing ends up behind a wall.
        FindWall(ragdoll, POINT_WAIST, &waist, getWall, arg, &walls[POINT_WAIST]);
        PushOut(ragdoll, POINT_WAIST, &walls[POINT_WAIST]);
        for (i = 1; i < ragdoll->pointCount; i++) {
            FindWall(ragdoll, i, &ragdoll->pos[POINT_WAIST], getWall, arg, &walls[i]);
        }

        for (i = 0; i < ragdoll->pointCount; i++) {
            floors[i].touched = walls[i].touched = false;
        }
        for (k = 0; k < 10; k++) {
            Solve(ragdoll);
            for (i = 0; i < ragdoll->pointCount; i++) {
                PushOut(ragdoll, i, &walls[i]);
                PushOut(ragdoll, i, &floors[i]);
            }
        }
        for (i = 0; i < ragdoll->pointCount; i++) {
            if (walls[i].touched) {
                Hit(ragdoll, i, &moves[i], &walls[i].normal, 0.3f, 0.95f);
            }
            if (floors[i].touched) {
                Hit(ragdoll, i, &moves[i], &floors[i].normal, 0.2f, slide);
            }
        }
        waist = ragdoll->pos[POINT_WAIST];
    }

    ragdoll->hasFloor = hasGround[POINT_WAIST];
    if (ragdoll->hasFloor) {
        ragdoll->floorY = ground[POINT_WAIST].y;
    }
    start = Sub(&ragdoll->pos[POINT_WAIST], &start);
    startHead = Sub(&ragdoll->pos[POINT_HEAD], &startHead);
    if ((Dot(&start, &start) < SQ(0.7f)) && (Dot(&startHead, &startHead) < SQ(1.0f))) {
        ragdoll->stillTime++;
    } else {
        ragdoll->stillTime = 0;
    }
}

static void GetLimb(const Vec3f* pos, s32 from, s32 middle, s32 to, f32 side, Frame* first, Frame* second) {
    first->x = Sub(&pos[middle], &pos[from]);
    Normalize(&first->x);
    second->x = Sub(&pos[to], &pos[middle]);
    Normalize(&second->x);
    first->y = second->x;
    MakeSquare(&first->y, &first->x);
    first->y.x *= side;
    first->y.y *= side;
    first->y.z *= side;
    first->z = Cross(&first->x, &first->y);
    second->z = first->z;
    second->y = Cross(&second->z, &second->x);
}

void Ragdoll_GetJoints(const Ragdoll* ragdoll, const Vec3f* origin, s16 yaw, Vec3s* joints) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const FormShape* shape = &sShapes[ragdoll->form];
    Vec3f pos[RAGDOLL_POINT_COUNT];
    Frame chest;
    Frame hips;
    Frame head;
    Vec3f neck;
    f32 sin = Math_SinS(yaw);
    f32 cos = Math_CosS(yaw);
    s32 i;

    for (i = 0; i < ragdoll->pointCount; i++) {
        f32 x = ragdoll->pos[i].x - origin->x;
        f32 z = ragdoll->pos[i].z - origin->z;

        pos[i].x = (x * cos) - (z * sin);
        pos[i].y = ragdoll->pos[i].y - origin->y;
        pos[i].z = (z * cos) + (x * sin);
    }

    bzero(joints, sizeof(Vec3s) * POSE_JOINT_COUNT);
    joints[JOINT_ROOT_POS].x = (s16)(s32)CLAMP(pos[POINT_WAIST].x * 100.0f / shape->rootScale, -32000.0f, 32000.0f);
    joints[JOINT_ROOT_POS].y = (s16)(s32)CLAMP(pos[POINT_WAIST].y * 100.0f / shape->rootScale, -32000.0f, 32000.0f);
    joints[JOINT_ROOT_POS].z = (s16)(s32)CLAMP(pos[POINT_WAIST].z * 100.0f / shape->rootScale, -32000.0f, 32000.0f);

    chest = GetChest(ragdoll, pos);
    hips = GetHips(ragdoll, pos);
    SetJoint(&joints[JOINT_WAIST], &sWorld, &hips);
    SetJoint(&joints[JOINT_UPPER], &sWorld, &chest);

    neck = Offset(&pos[POINT_WAIST], &chest, sHeads[ragdoll->form].neck, 0.0f, 0.0f);
    head.y = Sub(&neck, &pos[POINT_HEAD]);
    Normalize(&head.y);
    head.z = chest.z;
    MakeSquare(&head.z, &head.y);
    head.x = Cross(&head.y, &head.z);
    if (ragdoll->form == RAGDOLL_FORM_SOLDIER) {
        // For him X points up and Y ahead.
        Vec3f ahead = head.x;

        head.x = head.y;
        head.x.x = -head.x.x;
        head.x.y = -head.x.y;
        head.x.z = -head.x.z;
        head.y = ahead;
    }
    SetJoint(&joints[JOINT_HEAD], &chest, &head);
    joints[JOINT_HAT].z = 19902;
    joints[JOINT_SHEATH].x = -16384;
    joints[JOINT_SHEATH].y = 27240;
    joints[JOINT_SHEATH].z = -730;

    for (i = 0; i < 2; i++) {
        s32 arm = (i == 0) ? JOINT_LEFT_SHOULDER : JOINT_RIGHT_SHOULDER;
        s32 leg = (i == 0) ? JOINT_LEFT_THIGH : JOINT_RIGHT_THIGH;
        Frame first;
        Frame second;

        GetLimb(pos, POINT_LEFT_SHOULDER + i, POINT_LEFT_ELBOW + i, POINT_LEFT_HAND + i, -1.0f, &first, &second);
        SetJoint(&joints[arm], &chest, &first);
        SetJoint(&joints[arm + 1], &first, &second);
        if ((i == 1) && (ragdoll->pointCount > BODY_POINT_COUNT)) {
            // The hand turns along with the spear.
            Frame hand;

            hand.y = Sub(&pos[POINT_SPEAR_BUTT], &pos[POINT_SPEAR_HEAD]);
            Normalize(&hand.y);
            hand.x = second.x;
            MakeSquare(&hand.x, &hand.y);
            hand.z = Cross(&hand.x, &hand.y);
            SetJoint(&joints[JOINT_RIGHT_HAND], &second, &hand);
        }

        GetLimb(pos, POINT_LEFT_HIP + i, POINT_LEFT_KNEE + i, POINT_LEFT_FOOT + i, 1.0f, &first, &second);
        SetJoint(&joints[leg], &hips, &first);
        SetJoint(&joints[leg + 1], &first, &second);
        joints[leg + 2].z = -DEG_TO_BINANG(55.0f); // Relaxed feet
    }
}

s32 Ragdoll_GetRest(const Ragdoll* ragdoll, s16* yaw) {
    Frame chest = GetChest(ragdoll, ragdoll->pos);
    s32 onBack = chest.y.y > 0.0f;
    f32 side = onBack ? -1.0f : 1.0f;

    *yaw = ToAngle(chest.x.z * side, chest.x.x * side);
    return onBack;
}
