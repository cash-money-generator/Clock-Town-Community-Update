#include "base.h"
#include "sneakers.h"
#include "recompconfig.h"
#include "guard_poses.h"
#include "guard_walk.h"
#include "vehicle_ragdoll.h"

// Guards don't run away: they fight back with their spears.
//
// The way they move is modelled after the Dinolfos: walk up, circle around the player, strike, leap in, and jump back
// from a swing. They have no animations for that, so their joints are moved from one pose to the next here. Every joint is
// on a spring: it starts slowly, swings a bit too far and comes back, and jerks when the guard gets hit.

#define SOLDIER_JOINTS 17
#define MAX_SPEARS 6
#define MAX_RAGDOLLS 6
#define RAGDOLL_FRAMES 160 // Rarely needed, they lie still much sooner
#define SPEAR_DAMAGE 8 // Half a heart
#define GIVE_UP_FRAMES 120

typedef enum {
    MOVE_WALK,
    MOVE_CIRCLE,
    MOVE_THRUST,
    MOVE_SWING,
    MOVE_LEAP,
    MOVE_BACKSTEP,
    MOVE_HURT,
} GuardMove;

typedef struct {
    Actor* owner;
    u32 grabFrame;
    ColliderQuad quad;
} Spear;

static Spear sSpears[MAX_SPEARS];

typedef struct {
    Actor* owner;
    Ragdoll body;
} GuardRagdoll;

static GuardRagdoll sRagdolls[MAX_RAGDOLLS];

// Added to every pose: breathing, leaning, and looking at the player
static s16 sSway[SOLDIER_JOINTS * 3];

static ColliderQuadInit sSpearInit = {
    {
        COL_MATERIAL_NONE,
        AT_ON | AT_TYPE_ENEMY,
        AC_NONE,
        OC1_NONE,
        OC2_NONE,
        COLSHAPE_QUAD,
    },
    {
        ELEM_MATERIAL_UNK0,
        { 0xF7CFFFFF, 0x00, SPEAR_DAMAGE },
        { 0x00000000, 0x00, 0x00 },
        ATELEM_ON | ATELEM_SFX_NORMAL,
        ACELEM_NONE,
        OCELEM_NONE,
    },
    { { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } } },
};

s32 Guard_IsEnabled(void) {
    return GET_SETTING(u32, "guards_fight") == 0;
}

s32 Guard_IsGuard(Actor* actor) {
    return (actor->id == ACTOR_EN_STOP_HEISHI) || (actor->id == ACTOR_EN_HEISHI) || (actor->id == ACTOR_EN_DEMO_HEISHI);
}

void Guard_Reset(void) {
    s32 i;

    for (i = 0; i < MAX_SPEARS; i++) {
        sSpears[i].owner = NULL;
    }
    for (i = 0; i < MAX_RAGDOLLS; i++) {
        sRagdolls[i].owner = NULL;
    }
}

static s32 CanBePosed(NpcData* data) {
    return (data->skelAnime != NULL) && (data->skelAnime->limbCount == SOLDIER_JOINTS) &&
           (data->skelAnime->jointTable != NULL);
}

static void StartPosing(NpcData* data) {
    if (!data->isPosed) {
        data->isPosed = true;
        bzero(data->jointSpeed, sizeof(data->jointSpeed));
    }
}

static void StepJoints(NpcData* data, s32 first, s32 count, const s16* from, const s16* to, f32 between, f32 rate,
                       f32 loose) {
    s16* joints = (s16*)data->skelAnime->jointTable;
    s32 i;

    if (first == 0) {
        // The legs do something else than walking.
        data->guardStride = data->guardAside = data->guardAhead = 0.0f;
    }
    for (i = first; i < (first + count); i++) {
        s16 target = from[i - first] + (s16)((s16)(to[i - first] - from[i - first]) * between) + sSway[i];
        s16 diff = target - joints[i];
        f32 speed = (data->jointSpeed[i] + (diff * rate * 0.8f)) * loose;

        data->jointSpeed[i] = CLAMP(speed, -24000.0f, 24000.0f);
        joints[i] += data->jointSpeed[i];
    }
}

static void PoseArms(NpcData* data, ArmPose pose, f32 rate) {
    StepJoints(data, LEG_VALUES, ARM_VALUES, sArmPoses[pose], sArmPoses[pose], 0.0f, rate, 0.56f);
}

static void PoseLegs(NpcData* data, LegPose pose, f32 rate) {
    StepJoints(data, 0, LEG_VALUES, sLegPoses[pose], sLegPoses[pose], 0.0f, rate, 0.45f);
}

// Both feet stay where they are while the knees bend. depth is 0 to 1.
static void PoseCrouch(NpcData* data, f32 depth, f32 rate) {
    StepJoints(data, 0, LEG_VALUES, sLegPoses[LEGS_STAND], sLegPoses[LEGS_CROUCH], depth, rate, 0.45f);
}

static void PoseStanding(NpcData* data, f32 rate) {
    PoseCrouch(data, 0.35f + (Math_SinS(data->guardTime * 0x9C0) * 0.3f), rate);
}

// Nobody stands perfectly still, or keeps his back straight while running.
static void UpdateSway(Actor* actor, NpcData* data, f32 effort, s32 isWatching) {
    s16 angle = actor->world.rot.y - actor->shape.rot.y;
    f32 speed = CLAMP(actor->speed, -8.0f, 8.0f);
    f32 stride = CLAMP(fabsf(data->guardAhead) / 4.0f, 0.0f, 1.0f) * data->guardStride;
    s16 time;
    s16 lean;
    s16 roll;
    s16 twist;
    s16 look = 0;
    s16 step;
    s16 forward = (s16)(Math_CosS(angle) * speed * 0x1A0);

    data->guardTime++;
    time = data->guardTime + (s16)((u32)actor >> 4); // Everyone has his own rhythm
    lean = (s16)(Math_SinS(time * 0x700) * 0x1C0 * effort) + forward +
           (s16)(Math_CosS(data->guardWalk * 2) * stride * 0x120);
    roll = (s16)(Math_SinS(time * 0x2D0) * 0x240 * effort) - (s16)(Math_SinS(angle) * speed * 0xA0);
    // The shoulders turn against the hips.
    step = (s16)(Math_CosS(data->guardWalk) * ((data->guardAhead < 0.0f) ? -stride : stride) * 0x600);
    twist = (s16)(Math_SinS(time * 0x410) * 0x2C0 * effort) + step;
    if (isWatching) {
        look = actor->yawTowardsPlayer - actor->shape.rot.y;
        look = CLAMP(look, -0x2000, 0x2000);
    }

    bzero(sSway, sizeof(sSway));
    // Torso
    sSway[27] = twist;
    sSway[28] = -lean;
    sSway[29] = roll;
    // The head stays level.
    sSway[48] = look - twist;
    sSway[49] = (s16)(Math_SinS(time * 0x590) * 0x180);
    sSway[50] = -(lean / 2);
    // The elbows give way a little, which moves the spear.
    sSway[41] = (s16)(Math_SinS(time * 0x8B0) * 0x140 * effort) - forward;
    // Both arms, so that the spear stays level when he leans into a run
    sSway[32] = -forward;
}

// A hit throws the upper body back, each time a little differently.
static void Jolt(NpcData* data, f32 strength) {
    s32 i;

    data->jointSpeed[27] += (s16)(Rand_CenteredFloat(0x1800) * strength);
    data->jointSpeed[28] += (s16)((0x900 + (Rand_ZeroOne() * 0x500)) * strength);
    data->jointSpeed[29] += (s16)(Rand_CenteredFloat(0x1000) * strength);
    for (i = 30; i < 36; i++) { // Left arm
        data->jointSpeed[i] += (s16)(Rand_CenteredFloat(0x1000) * strength);
    }
    for (i = 39; i < 45; i++) { // Right arm
        data->jointSpeed[i] += (s16)(Rand_CenteredFloat(0xA00) * strength);
    }
    for (i = 48; i < 51; i++) { // Head
        data->jointSpeed[i] += (s16)(Rand_CenteredFloat(0x2000) * strength);
    }
}

// Steps in whatever direction the guard moves, compared to where they face.
static void PoseWalking(Actor* actor, NpcData* data) {
    Vec3s* joints = data->skelAnime->jointTable;
    s16 angle = actor->world.rot.y - actor->shape.rot.y;
    Vec3s pose[WALK_JOINTS];
    Gait gait;
    f32 blend;
    s32 i;

    if (fabsf(actor->speed) < 0.4f) {
        PoseStanding(data, 0.4f);
        return;
    }
    // The steps change direction gradually, also when he suddenly goes the other way.
    data->guardAhead += ((Math_CosS(angle) * actor->speed) - data->guardAhead) * 0.5f;
    data->guardAside += ((Math_SinS(angle) * actor->speed) - data->guardAside) * 0.5f;
    GetGait(data->guardAside, data->guardAhead, &gait);
    data->guardWalk += GetStepSpeed(&gait);
    GetWalkPose(&gait, data->guardWalk, (const Vec3s*)&sLegPoses[LEGS_STAND][6], pose);

    // From whatever pose he was in
    Math_StepToF(&data->guardStride, 1.0f, 0.2f);
    blend = 0.2f + (0.8f * data->guardStride);
    joints[0].x += (s16)((pose[0].x - joints[0].x) * blend);
    joints[0].y += (s16)((pose[0].y - joints[0].y) * blend);
    joints[0].z += (s16)((pose[0].z - joints[0].z) * blend);
    for (i = 1; i < WALK_JOINTS; i++) {
        BlendJoint(&joints[i], &pose[i], blend);
    }
    bzero(data->jointSpeed, LEG_VALUES * sizeof(s16));
    if ((((u16)data->guardWalk) >> 15) != data->guardFoot) {
        data->guardFoot ^= 1;
        Actor_PlaySfx(actor, NA_SE_PL_WALK_GROUND);
    }
}

// Used instead of an animation while a guard runs. Returns false for everyone else.
s32 Guard_PoseRunning(Actor* actor, NpcData* data) {
    if (!Guard_IsGuard(actor) || !CanBePosed(data)) {
        return false;
    }
    StartPosing(data);
    UpdateSway(actor, data, 1.0f, false);
    PoseArms(data, ARMS_READY, 0.3f);
    PoseWalking(actor, data);
    return true;
}

// On one knee, leaning on the spear. Also used while someone finishes him off.
s32 Guard_PoseDowned(Actor* actor, NpcData* data) {
    if (!Guard_IsGuard(actor) || !CanBePosed(data)) {
        return false;
    }
    if (!data->isPosed) {
        StartPosing(data);
        Jolt(data, 1.0f);
    }
    UpdateSway(actor, data, 2.2f, false);
    // He bends forwards or backwards in the middle, instead of tilting like a board.
    sSway[28] -= (s16)(data->tilt * 0.6f);
    sSway[29] += (s16)(data->sway * 0.5f);
    sSway[50] += 0x900; // Hangs his head
    PoseArms(data, (data->kneel > 0.4f) ? ARMS_SLUMP : ARMS_HURT, 0.25f);
    StepJoints(data, 0, LEG_VALUES, sLegPoses[LEGS_STAND], sLegPoses[LEGS_KNEEL], data->kneel, 0.4f, 0.45f);
    actor->shape.rot.x = (s16)(data->tilt * 0.4f);
    actor->shape.rot.y = data->baseRot.y;
    actor->shape.rot.z = (s16)(data->sway * 0.5f);
    return true;
}

// The arm with the spear is the 13th to 15th limb that is drawn.
static s32 HasSpear(NpcData* data) {
    s32 i;

    if (data->isHalved) {
        return false;
    }
    for (i = 0; i < data->pieceCount; i++) {
        if ((data->pieces[i].limb >= 12) && (data->pieces[i].limb <= 14)) {
            return false;
        }
    }
    return true;
}

// Dying guards are ragdolls, like a rider who falls off.

typedef struct {
    PlayState* play;
    Actor* actor;
} RagdollArg;

static s32 GetRagdollGround(void* arg, Vec3f* from, VehicleGround* ground) {
    RagdollArg* ragdollArg = arg;
    CollisionPoly* poly = NULL;
    s32 bgId;

    ground->y = BgCheck_EntityRaycastFloor5(&ragdollArg->play->colCtx, &poly, &bgId, ragdollArg->actor, from);
    if ((ground->y <= BGCHECK_Y_MIN) || (poly == NULL)) {
        return false;
    }
    ground->normal.x = COLPOLY_GET_NORMAL(poly->normal.x);
    ground->normal.y = COLPOLY_GET_NORMAL(poly->normal.y);
    ground->normal.z = COLPOLY_GET_NORMAL(poly->normal.z);
    return true;
}

static s32 GetRagdollWall(void* arg, Vec3f* from, Vec3f* to, Vec3f* hit, Vec3f* normal) {
    RagdollArg* ragdollArg = arg;
    CollisionPoly* poly;
    s32 bgId;

    if (!BgCheck_EntityLineTest1(&ragdollArg->play->colCtx, from, to, hit, &poly, true, false, true, true, &bgId)) {
        return false;
    }
    normal->x = COLPOLY_GET_NORMAL(poly->normal.x);
    normal->y = COLPOLY_GET_NORMAL(poly->normal.y);
    normal->z = COLPOLY_GET_NORMAL(poly->normal.z);
    return true;
}

static GuardRagdoll* FindRagdoll(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_RAGDOLLS; i++) {
        if (sRagdolls[i].owner == actor) {
            return &sRagdolls[i];
        }
    }
    return NULL;
}

// Someone who was cleared away while he was still falling never gives his ragdoll back.
static void FreeLostRagdolls(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_RAGDOLLS; i++) {
        for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
            if (actor == sRagdolls[i].owner) {
                break;
            }
        }
        if ((actor == NULL) || (actor->update == NULL) || (actor->draw == NULL) || !GetNpcData(actor)->isRagdoll) {
            sRagdolls[i].owner = NULL;
        }
    }
}

// One that is free, or the one he already has. The proportions are only right for a guard of the usual size.
static GuardRagdoll* GetRagdoll(PlayState* play, Actor* actor, NpcData* data) {
    GuardRagdoll* ragdoll;

    if (!Guard_IsGuard(actor) || !CanBePosed(data) || (actor->scale.y < 0.0095f) || (actor->scale.y > 0.0105f)) {
        return NULL;
    }
    ragdoll = FindRagdoll(actor);
    if (ragdoll == NULL) {
        ragdoll = FindRagdoll(NULL);
    }
    if (ragdoll == NULL) {
        FreeLostRagdolls(play);
        ragdoll = FindRagdoll(NULL);
    }
    return ragdoll;
}

// Starts from the pose that he has now.
static void BeginRagdoll(PlayState* play, Actor* actor, NpcData* data, GuardRagdoll* ragdoll, Vec3f* velocity,
                         Vec3f* spin) {
    static Vec3f sAxes[] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    VehicleBody body;
    Vec3s joints[SOLDIER_JOINTS];
    Vec3f rootPos;
    Vec3f axes[4];
    CollisionPoly* poly;
    Vec3f above = actor->world.pos;
    f32 floorY;
    s32 i;

    for (i = 0; i < SOLDIER_JOINTS; i++) {
        joints[i] = data->skelAnime->jointTable[i];
    }
    rootPos.x = joints[0].x * actor->scale.x;
    rootPos.y = joints[0].y * actor->scale.y;
    rootPos.z = joints[0].z * actor->scale.z;
    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y + (actor->shape.yOffset * actor->scale.y),
                                 actor->world.pos.z, &actor->shape.rot);
    Matrix_TranslateRotateZYX(&rootPos, &joints[1]);
    for (i = 0; i < 4; i++) {
        Matrix_MultVec3f(&sAxes[i], &axes[i]);
        if (i > 0) {
            axes[i].x -= axes[0].x;
            axes[i].y -= axes[0].y;
            axes[i].z -= axes[0].z;
        }
    }
    Matrix_Pop();
    bzero(&body, sizeof(body));
    body.pos = axes[0];
    body.left = axes[1];
    body.up = axes[2];
    body.forward = axes[3];
    joints[0].x = joints[0].y = joints[0].z = 0;

    above.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
    Ragdoll_StartSoldier(&ragdoll->body, joints, &body, velocity, spin, HasSpear(data), floorY);
    ragdoll->owner = actor;
    data->isRagdoll = true;
    data->isPosed = true;
    data->baseRot = actor->shape.rot;
    data->baseRot.x = data->baseRot.z = 0;
}

// The body moves along with whatever killed him. Returns false for everyone who isn't a guard.
s32 Guard_StartRagdoll(PlayState* play, Actor* actor, NpcData* data) {
    GuardRagdoll* ragdoll;
    Vec3f velocity;
    Vec3f spin;
    s16 yaw = actor->world.rot.y; // Away from the player
    f32 speed = actor->speed;
    f32 up = 2.0f;
    f32 tumble = 0.1f;
    f32 twist = Rand_CenteredFloat(0.08f);

    ragdoll = GetRagdoll(play, actor, data);
    if (ragdoll == NULL) {
        return false;
    }

    switch (data->deathType) {
        case DEATH_BLOWN_AWAY:
            up = actor->velocity.y;
            tumble = 0.16f;
            twist *= 3.0f;
            break;
        case DEATH_FALL_FORWARD:
            yaw = actor->shape.rot.y;
            speed = 2.5f;
            up = 0.0f;
            tumble = 0.08f;
            break;
        case DEATH_FALL_SIDEWAYS:
            yaw += (Rand_ZeroOne() < 0.5f) ? 0x3400 : -0x3400;
            speed = MAX(speed, 4.0f);
            break;
        case DEATH_SPIN:
            speed = MAX(speed, 3.0f);
            up = 2.5f;
            tumble = 0.05f;
            twist = (Rand_ZeroOne() < 0.5f) ? 0.32f : -0.32f;
            break;
        default:
            speed = MAX(speed, 5.0f);
            break;
    }
    velocity.x = Math_SinS(yaw) * speed;
    velocity.y = up;
    velocity.z = Math_CosS(yaw) * speed;
    // The upper body goes first.
    spin.x = Math_CosS(yaw) * tumble;
    spin.y = twist;
    spin.z = -Math_SinS(yaw) * tumble;

    BeginRagdoll(play, actor, data, ragdoll, &velocity, &spin);
    return true;
}

// A bullet or a blow against someone who is already dead. He goes on from how he lies there.
s32 Guard_PushRagdoll(PlayState* play, Actor* actor, NpcData* data, Vec3f* point, Vec3f* move) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    GuardRagdoll* ragdoll;

    if (!data->isRagdoll) {
        return false;
    }
    ragdoll = GetRagdoll(play, actor, data);
    if (ragdoll == NULL) {
        return true; // Too many at once
    }
    if (ragdoll->owner != actor) {
        BeginRagdoll(play, actor, data, ragdoll, &zero, &zero);
    }
    Ragdoll_Push(&ragdoll->body, point, move);
    return true;
}

// Only while he is still moving. The speed is for each update.
void Guard_ThrowRagdoll(Actor* actor, const Vec3f* shift, const Vec3f* velocity) {
    GuardRagdoll* ragdoll = FindRagdoll(actor);

    if (ragdoll != NULL) {
        Ragdoll_Throw(&ragdoll->body, shift, velocity);
    }
}

void Guard_StopRagdoll(Actor* actor) {
    GuardRagdoll* ragdoll = FindRagdoll(actor);

    if (ragdoll != NULL) {
        ragdoll->owner = NULL;
    }
}

s32 Guard_IsFalling(Actor* actor) {
    return FindRagdoll(actor) != NULL;
}

// Returns true once the body lies still.
s32 Guard_UpdateRagdoll(PlayState* play, Actor* actor, NpcData* data) {
    GuardRagdoll* ragdoll = FindRagdoll(actor);
    Ragdoll* body;
    RagdollArg arg;

    data->ragdollImpact = 0.0f;
    if (ragdoll == NULL) {
        return true;
    }
    body = &ragdoll->body;
    arg.play = play;
    arg.actor = actor;
    Ragdoll_Update(body, GetRagdollGround, GetRagdollWall, &arg);
    data->ragdollImpact = body->impact;

    actor->prevPos = actor->world.pos;
    actor->world.pos = body->pos[0];
    if (body->hasFloor && ((body->pos[0].y - body->floorY) < 40.0f)) {
        actor->world.pos.y = body->floorY;
    }
    if (body->hasFloor) {
        actor->floorHeight = body->floorY;
    }
    actor->shape.rot.x = actor->shape.rot.z = 0;
    actor->shape.rot.y = data->baseRot.y;
    actor->shape.yOffset = 0.0f;
    actor->speed = actor->velocity.y = 0.0f;
    Ragdoll_GetSoldierJoints(body, &actor->world.pos, actor->shape.rot.y, data->skelAnime->jointTable);

    // His joints stay as they are now, so the ragdoll is free for the next one.
    if (((body->stillTime > 12) && (body->time > 30)) || (body->time > RAGDOLL_FRAMES)) {
        ragdoll->owner = NULL;
        return true;
    }
    return false;
}

static void StartMove(NpcData* data, GuardMove move) {
    data->guardMove = move;
    data->guardTimer = 0;
}

static void ReleaseSpear(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_SPEARS; i++) {
        if (sSpears[i].owner == actor) {
            sSpears[i].owner = NULL;
        }
    }
}

// Starts a fight, or continues one after being hit. Returns false for anyone who doesn't fight.
s32 Guard_Fight(PlayState* play, Actor* actor, s32 wasHit) {
    NpcData* data = GetNpcData(actor);

    if (!Guard_IsEnabled() || !Guard_IsGuard(actor) || !CanBePosed(data) || !HasSpear(data) || (data->burnTimer > 0) ||
        data->isFloating) {
        return false;
    }
    if (data->state != NPC_STATE_FIGHT) {
        data->state = NPC_STATE_FIGHT;
        StartPosing(data);
        data->wasWanted = false;
        data->startle = 0;
        data->guardLost = 0;
        data->guardDodgeWait = 10;
        StartMove(data, MOVE_CIRCLE);
        data->guardSide = (Rand_ZeroOne() < 0.5f) ? -1 : 1;
        // Now an enemy to lock on to, instead of someone to talk to
        actor->flags |= ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_HOSTILE;
        actor->flags &= ~(ACTOR_FLAG_FRIENDLY | ACTOR_FLAG_LOCK_ON_DISABLED);
        if (!wasHit) {
            Reactions_Shout(actor);
        }
    }
    data->guardLost = 0;
    if (wasHit) {
        StartMove(data, MOVE_HURT);
        actor->world.rot.y = actor->yawTowardsPlayer + 0x8000;
        actor->speed = 5.0f;
        Jolt(data, 1.0f);
        ReleaseSpear(actor);
        Reactions_CryHurt(actor);
    }
    return true;
}

static void StopFighting(Actor* actor, NpcData* data) {
    ReleaseSpear(actor);
    actor->flags &= ~(ACTOR_FLAG_HOSTILE | ACTOR_FLAG_ATTENTION_ENABLED);
    Reactions_Return(actor);
}

static s32 IsAttacking(NpcData* data) {
    return (data->guardMove == MOVE_THRUST) || (data->guardMove == MOVE_SWING) || (data->guardMove == MOVE_LEAP);
}

// Guards take turns, and keep out of each other's way.
static s32 CountOtherAttackers(PlayState* play, Actor* actor) {
    s32 count = 0;
    Actor* other;

    for (other = play->actorCtx.actorLists[ACTORCAT_NPC].first; other != NULL; other = other->next) {
        NpcData* data;
        f32 dist;

        if ((other == actor) || (other->update == NULL) || !Guard_IsGuard(other)) {
            continue;
        }
        data = GetNpcData(other);
        if (data->state != NPC_STATE_FIGHT) {
            continue;
        }
        if (IsAttacking(data)) {
            count++;
        }
        dist = Math_Vec3f_DistXZ(&actor->world.pos, &other->world.pos);
        if (dist < 38.0f) {
            s16 yaw = (dist < 1.0f) ? (s16)((u32)actor >> 4) : Math_Vec3f_Yaw(&other->world.pos, &actor->world.pos);

            actor->world.pos.x += Math_SinS(yaw) * 1.5f;
            actor->world.pos.z += Math_CosS(yaw) * 1.5f;
        }
    }
    return count;
}

// Where the shaft and the point of the spear are, from the joints themselves
static void GetSpearPos(Actor* actor, NpcData* data, Vec3f* shaft, Vec3f* point) {
    static Vec3f sOffsets[] = {
        { 0.0f, 0.0f, 0.0f }, { 1300.0f, 0.0f, -870.0f }, { 1400.0f, 0.0f, 0.0f }, { 850.0f, 0.0f, 0.0f }
    };
    static u8 sLimbs[] = { 9, 13, 14, 15 }; // Torso, shoulder, forearm and hand
    static Vec3f sShaft = { 340.0f, -900.0f, 30.0f };
    static Vec3f sPoint = { 340.0f, -4200.0f, 30.0f };
    Vec3s* joints = data->skelAnime->jointTable;
    Vec3f rootPos;
    s32 i;

    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y + (actor->shape.yOffset * actor->scale.y),
                                 actor->world.pos.z, &actor->shape.rot);
    Matrix_Scale(actor->scale.x, actor->scale.y, actor->scale.z, MTXMODE_APPLY);
    rootPos.x = joints[0].x;
    rootPos.y = joints[0].y;
    rootPos.z = joints[0].z;
    Matrix_TranslateRotateZYX(&rootPos, &joints[1]);
    for (i = 0; i < ARRAY_COUNT(sLimbs); i++) {
        Matrix_TranslateRotateZYX(&sOffsets[i], &joints[sLimbs[i]]);
    }
    Matrix_MultVec3f(&sShaft, shaft);
    Matrix_MultVec3f(&sPoint, point);
    Matrix_Pop();
}

static Spear* FindSpear(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_SPEARS; i++) {
        if (sSpears[i].owner == actor) {
            return &sSpears[i];
        }
    }
    return NULL;
}

static s32 GrabSpear(PlayState* play, Actor* actor) {
    Spear* spear;
    s32 i;

    // Guards can also die or disappear in the middle of an attack.
    for (i = 0; i < MAX_SPEARS; i++) {
        if ((sSpears[i].owner == actor) || ((play->gameplayFrames - sSpears[i].grabFrame) > 200)) {
            sSpears[i].owner = NULL;
        }
    }
    spear = FindSpear(NULL);
    if (spear == NULL) {
        return false;
    }
    spear->owner = actor;
    spear->grabFrame = play->gameplayFrames;
    Collider_InitQuad(play, &spear->quad);
    Collider_SetQuad(play, &spear->quad, actor, &sSpearInit);
    return true;
}

// Makes the spear dangerous for this frame. Once it has touched the player or his shield, it's over.
static void UseSpear(PlayState* play, Actor* actor, NpcData* data, s32 isSweep) {
    Spear* spear = FindSpear(actor);
    Vec3f shaft;
    Vec3f point;
    Vec3f corners[4];

    GetSpearPos(actor, data, &shaft, &point);
    if ((spear == NULL) || Vehicle_IsDriving() || Execution_IsActive()) {
        return;
    }
    if (isSweep) {
        // The area it went through since the last frame
        corners[0] = point;
        corners[1] = shaft;
        corners[2] = data->guardPoint;
        corners[3] = data->guardShaft;
    } else {
        f32 x = Math_CosS(actor->shape.rot.y) * 7.0f;
        f32 z = Math_SinS(actor->shape.rot.y) * 7.0f;

        corners[0] = corners[2] = point;
        corners[1] = corners[3] = shaft;
        corners[0].x += x;
        corners[0].z -= z;
        corners[1].x += x;
        corners[1].z -= z;
        corners[2].x -= x;
        corners[2].z += z;
        corners[3].x -= x;
        corners[3].z += z;
    }
    data->guardPoint = point;
    data->guardShaft = shaft;
    Collider_SetQuadVertices(&spear->quad, &corners[0], &corners[1], &corners[2], &corners[3]);
    CollisionCheck_SetAT(play, &play->colChkCtx, &spear->quad.base);
}

static void Move(PlayState* play, Actor* actor, NpcData* data) {
    Vec3f prev = actor->world.pos;

    actor->gravity = -1.5f;
    actor->terminalVelocity = -20.0f;
    Actor_MoveWithGravity(actor);
    Actor_UpdateBgCheckInfo(play, actor, 26.0f, 16.0f, 0.0f, UPDBGCHECKINFO_FLAG_1 | UPDBGCHECKINFO_FLAG_4);
    // Never leave the level or go down where there's no way back.
    if ((actor->floorHeight <= BGCHECK_Y_MIN) || ((actor->floorHeight - prev.y) < -80.0f)) {
        data->guardSide = -data->guardSide;
        if (actor->floorHeight <= BGCHECK_Y_MIN) {
            Npc_StayInLevel(play, actor, &prev);
        } else {
            actor->world.pos.x = prev.x;
            actor->world.pos.z = prev.z;
        }
    }
}

static void ChooseMove(PlayState* play, Player* player, Actor* actor, NpcData* data, s32 mayAttack, f32 keepAway) {
    f32 dist = actor->xzDistToPlayer;
    s16 facing = actor->yawTowardsPlayer - actor->shape.rot.y;
    s32 wasAttacking = IsAttacking(data);

    if ((ABS_ALT(facing) < 0x2000) && mayAttack && (fabsf(actor->playerHeightRel) < 45.0f)) {
        if ((dist < 92.0f) && (Rand_ZeroOne() < (wasAttacking ? 0.25f : 0.7f)) && GrabSpear(play, actor)) {
            StartMove(data, (Rand_ZeroOne() < 0.6f) ? MOVE_THRUST : MOVE_SWING);
            return;
        }
        if ((dist > 120.0f) && (dist < 210.0f) && (Rand_ZeroOne() < 0.3f) && GrabSpear(play, actor)) {
            StartMove(data, MOVE_LEAP);
            return;
        }
    }
    StartMove(data, (dist > (keepAway + 35.0f)) ? MOVE_WALK : MOVE_CIRCLE);
    if ((data->guardMove == MOVE_CIRCLE) && (Rand_ZeroOne() < 0.35f)) {
        data->guardSide = -data->guardSide;
    }
}

// Jump back when the player swings at them.
static s32 TryDodge(PlayState* play, Player* player, Actor* actor, NpcData* data) {
    s16 facing = actor->yawTowardsPlayer - actor->shape.rot.y;

    if (data->guardDodgeWait > 0) {
        data->guardDodgeWait--;
        return false;
    }
    if ((player->meleeWeaponState == PLAYER_MELEE_WEAPON_STATE_0) || (actor->xzDistToPlayer > 95.0f) ||
        (ABS_ALT(facing) > 0x3000) || !Player_IsFacingActor(actor, 0x2000, play)) {
        return false;
    }
    data->guardDodgeWait = 25;
    if (Rand_ZeroOne() > 0.35f) {
        return false;
    }
    StartMove(data, MOVE_BACKSTEP);
    actor->world.rot.y = actor->yawTowardsPlayer + 0x8000;
    actor->speed = 8.0f;
    actor->velocity.y = 6.0f;
    actor->bgCheckFlags &= ~BGCHECKFLAG_GROUND;
    return true;
}

static void Turn(Actor* actor, s16 step) {
    Math_ScaledStepToS(&actor->shape.rot.y, actor->yawTowardsPlayer, step);
}

static void UpdateThrust(PlayState* play, Actor* actor, NpcData* data) {
    if (data->guardTimer < 9) {
        Turn(actor, 0x700);
        actor->speed = 0.0f;
        PoseArms(data, ARMS_DRAW, 0.4f);
        PoseCrouch(data, 0.9f, 0.4f);
        return;
    }
    if (data->guardTimer == 9) {
        Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
        Reactions_Shout(actor);
        actor->world.rot.y = actor->shape.rot.y;
        actor->speed = 8.0f;
    }
    Math_StepToF(&actor->speed, 0.0f, 1.8f);
    if (data->guardTimer < 18) {
        PoseArms(data, ARMS_THRUST, 0.7f);
        PoseLegs(data, LEGS_LUNGE, 0.6f);
        if ((data->guardTimer >= 10) && (data->guardTimer <= 14)) {
            UseSpear(play, actor, data, false);
        }
    } else {
        PoseArms(data, ARMS_READY, 0.25f);
        PoseStanding(data, 0.3f);
    }
}

static void UpdateSwing(PlayState* play, Actor* actor, NpcData* data) {
    if (data->guardTimer < 10) {
        Turn(actor, 0x700);
        actor->speed = 0.0f;
        PoseArms(data, ARMS_WINDUP, 0.35f);
        PoseCrouch(data, 1.0f, 0.35f);
        if (data->guardTimer == 9) {
            GetSpearPos(actor, data, &data->guardShaft, &data->guardPoint);
        }
        return;
    }
    if (data->guardTimer == 10) {
        Actor_PlaySfx(actor, NA_SE_IT_HAMMER_SWING);
        Reactions_Shout(actor);
        actor->world.rot.y = actor->shape.rot.y;
        actor->speed = 5.0f;
    }
    Math_StepToF(&actor->speed, 0.0f, 1.0f);
    if (data->guardTimer < 19) {
        PoseArms(data, (data->guardTimer < 12) ? ARMS_SWEEP : ARMS_FOLLOW, 0.65f);
        PoseLegs(data, LEGS_LUNGE, 0.35f);
        if (data->guardTimer <= 15) {
            UseSpear(play, actor, data, true);
        }
    } else {
        PoseArms(data, ARMS_READY, 0.25f);
        PoseStanding(data, 0.3f);
    }
}

// Leaps in with the spear first. Returns true once it's over.
static s32 UpdateLeap(PlayState* play, Actor* actor, NpcData* data) {
    if (data->guardTimer < 8) {
        Turn(actor, 0x900);
        actor->speed = 0.0f;
        PoseArms(data, ARMS_DRAW, 0.4f);
        PoseCrouch(data, 1.4f, 0.4f); // Bends his knees to jump
        return false;
    }
    if (data->guardTimer == 8) {
        Reactions_Shout(actor);
        actor->world.rot.y = actor->shape.rot.y;
        // Lands with the point of the spear on the player.
        actor->speed = CLAMP((actor->xzDistToPlayer - 50.0f) / 12.0f, 4.0f, 13.0f);
        actor->velocity.y = 9.5f;
        actor->bgCheckFlags &= ~BGCHECKFLAG_GROUND;
        return false;
    }
    if (data->guardTimer < 100) {
        s32 isFalling = actor->velocity.y < 1.0f;

        PoseArms(data, isFalling ? ARMS_THRUST : ARMS_LEAP, 0.5f);
        PoseLegs(data, LEGS_JUMP, 0.5f);
        if (isFalling) {
            UseSpear(play, actor, data, false);
        }
        if ((data->guardTimer > 10) && (actor->bgCheckFlags & BGCHECKFLAG_GROUND)) {
            data->guardTimer = 100;
            Actor_PlaySfx(actor, NA_SE_PL_LAND_GROUND);
        } else if (data->guardTimer > 60) {
            return true;
        }
        return false;
    }
    Math_StepToF(&actor->speed, 0.0f, 3.0f);
    PoseArms(data, (data->guardTimer < 106) ? ARMS_THRUST : ARMS_READY, 0.35f);
    if (data->guardTimer < 106) {
        PoseLegs(data, LEGS_LUNGE, 0.4f);
    } else {
        PoseStanding(data, 0.3f);
    }
    return data->guardTimer >= 116;
}

static s32 IsPlayerBusy(PlayState* play, Player* player) {
    return Execution_IsActive() || Player_InCsMode(play) || IsTextOpen(play) ||
           (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
           (gSaveContext.save.saveInfo.playerData.health <= 0) || (player->actor.draw == NULL);
}

void Guard_UpdateFight(PlayState* play, Player* player, Actor* actor, NpcData* data) {
    s32 stars = Wanted_GetStars();
    Spear* spear = FindSpear(actor);
    s32 others;
    f32 keepAway;
    f32 dist = actor->xzDistToPlayer;

    if (!HasSpear(data)) {
        ReleaseSpear(actor);
        Reactions_Panic(play, actor);
        return;
    }

    // Give up once the player has got away or is dead.
    if ((dist > ((stars > 0) ? 1700.0f : 550.0f)) || (gSaveContext.save.saveInfo.playerData.health <= 0) ||
        (data->wasWanted && (stars == 0))) {
        data->guardLost++;
    } else {
        data->guardLost = 0;
    }
    if ((data->guardLost > GIVE_UP_FRAMES) && !IsAttacking(data)) {
        StopFighting(actor, data);
        return;
    }

    if (stars > 0) {
        data->wasWanted = true;
    }
    UpdateSway(actor, data, 1.0f, true);
    Actor_SetFocus(actor, 50.0f);
    data->guardTimer++;
    if ((spear != NULL) && (spear->quad.base.atFlags & (AT_BOUNCED | AT_HIT))) {
        s32 wasBlocked = (spear->quad.base.atFlags & AT_BOUNCED) != 0;

        ReleaseSpear(actor);
        if (wasBlocked) {
            // Stopped by the shield, which leaves them open
            StartMove(data, MOVE_HURT);
            data->guardTimer = -6;
            Jolt(data, 0.6f);
            actor->world.rot.y = actor->yawTowardsPlayer + 0x8000;
            actor->speed = 4.0f;
        }
    }

    // Nobody strikes during the argument about the sneakers, or before Tatl has had her say about it.
    if (Sneakers_IsTruce(play) && IsAttacking(data)) {
        ReleaseSpear(actor);
        StartMove(data, MOVE_CIRCLE);
    }
    others = Sneakers_IsTruce(play) ? 99 : CountOtherAttackers(play, actor);
    keepAway = (others > 0) ? 125.0f : 75.0f;
    if (IsPlayerBusy(play, player) && !IsAttacking(data)) {
        Turn(actor, 0x600);
        actor->speed = 0.0f;
        PoseArms(data, ARMS_READY, 0.25f);
        PoseStanding(data, 0.3f);
        Move(play, actor, data);
        return;
    }

    switch (data->guardMove) {
        case MOVE_WALK: {
            s16 yaw = actor->yawTowardsPlayer;

            if (TryDodge(play, player, actor, data)) {
                break;
            }
            // Slide along walls.
            if (actor->bgCheckFlags & BGCHECKFLAG_WALL) {
                s16 toWall = yaw - (s16)(actor->wallYaw + 0x8000);

                if (ABS_ALT(toWall) < 0x3800) {
                    yaw = actor->wallYaw + ((data->guardSide > 0) ? 0x3C00 : -0x3C00);
                    if ((data->guardTimer % 50) == 49) {
                        data->guardSide = -data->guardSide;
                    }
                }
            }
            Math_ScaledStepToS(&actor->shape.rot.y, yaw, 0xC00);
            actor->world.rot.y = actor->shape.rot.y;
            Math_StepToF(&actor->speed, 5.2f + (stars * 0.3f), 0.6f);
            PoseArms(data, ARMS_READY, 0.3f);
            PoseWalking(actor, data);
            if ((dist < keepAway) || ((data->guardTimer >= 20) && (dist < 230.0f)) || (data->guardTimer >= 100)) {
                ChooseMove(play, player, actor, data, others < ((stars >= 4) ? 2 : 1), keepAway);
            }
            break;
        }

        case MOVE_CIRCLE: {
            f32 closer;

            if (TryDodge(play, player, actor, data)) {
                break;
            }
            Turn(actor, 0xBB8);
            if ((actor->bgCheckFlags & BGCHECKFLAG_WALL) && ((data->guardTimer % 10) == 0)) {
                data->guardSide = -data->guardSide;
            }
            closer = CLAMP((dist - keepAway) * 0.15f, -4.0f, 4.0f);
            actor->world.rot.y = actor->shape.rot.y + Math_Atan2S(data->guardSide * 3.2f, closer);
            Math_StepToF(&actor->speed, sqrtf(SQ(3.2f) + SQ(closer)), 1.0f);
            PoseArms(data, ARMS_READY, 0.3f);
            PoseWalking(actor, data);
            if ((data->guardTimer >= 14) && ((data->guardTimer % 6) == 0)) {
                ChooseMove(play, player, actor, data, others < ((stars >= 4) ? 2 : 1), keepAway);
            }
            break;
        }

        case MOVE_THRUST:
            UpdateThrust(play, actor, data);
            if (data->guardTimer >= 26) {
                ReleaseSpear(actor);
                ChooseMove(play, player, actor, data, false, keepAway);
            }
            break;

        case MOVE_SWING:
            UpdateSwing(play, actor, data);
            if (data->guardTimer >= 28) {
                ReleaseSpear(actor);
                ChooseMove(play, player, actor, data, false, keepAway);
            }
            break;

        case MOVE_LEAP:
            if (UpdateLeap(play, actor, data)) {
                ReleaseSpear(actor);
                ChooseMove(play, player, actor, data, false, keepAway);
            }
            break;

        case MOVE_BACKSTEP:
            Turn(actor, 0x800);
            PoseArms(data, ARMS_READY, 0.3f);
            PoseLegs(data, LEGS_JUMP, 0.5f);
            if ((data->guardTimer > 2) && ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) || (data->guardTimer > 30))) {
                actor->speed = 0.0f;
                StartMove(data, MOVE_CIRCLE);
            }
            break;

        default:
            Math_StepToF(&actor->speed, 0.0f, 0.6f);
            // Staggers backwards
            PoseArms(data, (data->guardTimer < 7) ? ARMS_HURT : ARMS_READY, 0.3f);
            PoseWalking(actor, data);
            if (data->guardTimer >= 10) {
                StartMove(data, MOVE_CIRCLE);
            }
            break;
    }
    Move(play, actor, data);
}
