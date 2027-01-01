#include "gun_executions.h"
#include "flesh.h"
#include "link.h"
#include "recompconfig.h"
#include "vehicle_body.h"

// Lets any jointed NPC lose an arm, a leg or its head.
//
// The game places every limb of a skeleton with Matrix_TranslateRotateZYX, always in the same order, so the Nth call
// while an NPC is drawn is always the same limb. A severed limb is shrunk to nothing at its joint, which also closes the
// wound. The loose limb is then drawn by calling the NPC's draw function again with everything else shrunk away.

#define MAX_LIMBS 64
#define SHRUNK 0.0001f
#define STUMP_BLEED_FRAMES 30
#define NO_PARENT 0xFF
#define HALF_BLEED_FRAMES 70
#define LYING 0x4000

typedef enum {
    LIMB_PASS_NONE,
    LIMB_PASS_BODY,
    LIMB_PASS_PIECE,
} LimbPass;

RECOMP_IMPORT("*", void actor_set_interpolation_skipped(Actor* actor));

static LimbPass sPass = LIMB_PASS_NONE;
static NpcData* sData;
static Actor* sActor;
static s32 sPieceIndex;
static s32 sCallCount;
static MtxF sPieceMtx;
static MtxF sShrunkMtx;
static MtxF sLimbMtx[MAX_LIMBS];
static MtxF sPlacedMtx[MAX_LIMBS]; // What each limb should be drawn with in this pass

static s32 sLimbCount;
static u8 sParent[MAX_LIMBS];
static u8 sHasShape[MAX_LIMBS];
static u8 sShapeCount[MAX_LIMBS]; // How many visible parts this limb has, including everything attached to it
static Vec3f sJointPos[MAX_LIMBS]; // Relative to the parent
static Vec3f sBone[MAX_LIMBS];     // From this limb's joint to the next one, or zero at the end of an arm or leg

static s32 sIsKnown;   // The skeleton matches what the draw function does
static s32 sIsForced;  // Ignore how the draw function turns limbs, for example to look at the player
static s32 sIsIgnoring; // Accessories are being placed, not limbs
static s32 sIsPending; // A limb has been placed, but not drawn yet
static s32 sCurrentLimb;
static s32 sIsLimbMtx; // The matrix that is being made is that of a limb
static GraphicsContext* sGfxCtx;
static f32 sLimp;
static Vec3f sBodyUp;
static f32 sBodyFloorY;
static Gfx* sBodyStart; // What the body has been drawn with
static Gfx* sBodyEnd;

s32 Dismember_IsEnabled(void) {
    return GET_SETTING(u32, "dismemberment") == 0;
}

// The player's shield, for example, is placed in the same way as a limb.
void Dismember_IgnoreLimbs(s32 isIgnored) {
    sIsIgnoring = isIgnored;
}

static s32 IsSevered(NpcData* data, s32 limb) {
    s32 i;

    for (i = 0; i < data->pieceCount; i++) {
        if (data->pieces[i].limb == limb) {
            return true;
        }
    }
    return false;
}

static s32 IsAttached(NpcData* data, s32 limb);
static void DropLimb(s32 limb);

// Someone who is held up by an arm and a leg, see goron_grab.c. Found while they are still upright.
static struct {
    Actor* actor;
    s16 side; // Where the arm should be
    u8 isFound;
    u8 isUpperDrawn;
    s16 waist; // -1 if there is none
    s16 limb[2]; // The arm and the leg, or -1
    s16 end[2];  // The forearm and the shin, or whatever else he can hold on to
    f32 stretch;  // 0 to 1
    f32 struggle; // 0 to 1
    BodyTurn turn;
    Vec3f pos[2];
    Vec3f hang; // Where loose limbs point to, or zero for straight down
} sGrip;

static u32 sGripFrame;

static void StretchLimb(s32 limb, const BodyTurn* turn);

// Someone who is posed limb by limb, see gun_executions.c. What each limb is has to be known from before that, because with
// the arms in the air the head isn't the highest one anymore.
typedef enum {
    ROLE_NONE,
    ROLE_CHEST,
    ROLE_HEAD,
    ROLE_ARM,
    ROLE_FOREARM,
    ROLE_THIGH,
    ROLE_SHIN,
} LimbRole;

typedef struct {
    u8 isFound;
    s16 head;
    s16 waist;
    u8 role[MAX_LIMBS];
    s8 side[MAX_LIMBS];
} LimbRoles;

static LimbRoles sAllRoles[GUN_EXEC_SLOTS];
static LimbRoles* sRoles; // Of the one who is being drawn
static const VictimPose* sPose;
static Frame sPoseBody;

static void PoseLimb(s32 limb);

void Dismember_ForgetPose(s32 slot) {
    sAllRoles[slot].isFound = false;
}

static Swell sSwell;
static s32 sHasSwell;
static s32 sIsSwollen;
static MtxF sUnswollenMtx;

static s32 IsGripped(void) {
    return (sGrip.actor != NULL) && (sGrip.actor == sActor);
}

static void RecordGrip(s32 limb, s32 isPiece) {
    s32 i;

    if (!sGrip.isFound) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if (limb == sGrip.end[i]) {
            Vec3f middle;

            // Halfway the forearm or the shin
            middle.x = sBone[limb].x * 0.5f;
            middle.y = sBone[limb].y * 0.5f;
            middle.z = sBone[limb].z * 0.5f;
            Matrix_MultVec3f(&middle, &sGrip.pos[i]);
            if (isPiece) {
                sGrip.isUpperDrawn = true;
            }
        }
    }
}

// Whether this limb is a part of the piece that is being drawn.
static s32 IsInPiece(s32 limb) {
    s32 pieceLimb = sData->pieces[sPieceIndex].limb;

    while (limb != NO_PARENT) {
        if (limb == pieceLimb) {
            return true;
        }
        if (IsSevered(sData, limb)) {
            return false;
        }
        limb = sParent[limb];
    }
    return false;
}

RECOMP_HOOK("Matrix_TranslateRotateZYX") void Dismember_BeforeLimbPlaced(void) {
    if ((sPass != LIMB_PASS_NONE) && !sIsIgnoring && sIsForced && (sCallCount > 0) && (sCallCount < sLimbCount)) {
        Matrix_Put(&sPlacedMtx[sParent[sCallCount]]);
    }
}

RECOMP_HOOK_RETURN("Matrix_TranslateRotateZYX") void Dismember_OnLimbPlaced(void) {
    s32 limb;

    if ((sPass == LIMB_PASS_NONE) || sIsIgnoring) {
        return;
    }
    limb = sCallCount++;
    if (limb >= MAX_LIMBS) {
        return;
    }

    if (sPass == LIMB_PASS_PIECE) {
        if (limb == sData->pieces[sPieceIndex].limb) {
            Matrix_Put(&sPieceMtx);
        } else if (sIsKnown ? !IsInPiece(limb) : ((limb == 0) || IsSevered(sData, limb))) {
            Matrix_Put(&sShrunkMtx);
        } else if (IsGripped() && sIsKnown && sData->pieces[sPieceIndex].isHalf) {
            BodyTurn turn;

            turn.yaw = sData->pieces[sPieceIndex].yaw;
            turn.spin = sData->pieces[sPieceIndex].spin;
            turn.twist = sData->pieces[sPieceIndex].twist;
            StretchLimb(limb, &turn);
            RecordGrip(limb, true);
        } else if (sIsKnown && sData->pieces[sPieceIndex].isHalf && (sLimp > 0.0f)) {
            DropLimb(limb); // Arms and head go limp.
        }
    } else if (!sIsKnown || (limb >= sLimbCount)) {
        Matrix_Get(&sLimbMtx[limb]);
        if (IsSevered(sData, limb)) {
            Matrix_Scale(SHRUNK, SHRUNK, SHRUNK, MTXMODE_APPLY);
        }
    } else if ((limb > 0) && !IsAttached(sData, sParent[limb])) {
        Matrix_Get(&sLimbMtx[limb]);
        Matrix_Put(&sPlacedMtx[sParent[limb]]);
    } else {
        if (sIsForced && IsGripped() && sGrip.isFound) {
            StretchLimb(limb, &sGrip.turn);
            if (!IsSevered(sData, limb)) {
                RecordGrip(limb, false);
            }
        } else if (sIsForced && (sLimp > 0.0f)) {
            DropLimb(limb);
        }
        if (sIsForced && (sPose != NULL) && sRoles->isFound && (sPose->fade > 0.0f)) {
            PoseLimb(limb);
        }
        Matrix_Get(&sLimbMtx[limb]);
        if (IsSevered(sData, limb)) {
            Matrix_Scale(SHRUNK, SHRUNK, SHRUNK, MTXMODE_APPLY);
        }
    }
    Matrix_Get(&sPlacedMtx[limb]);
    sCurrentLimb = limb;
    sIsPending = true;
}

static s32 IsSameMtx(MtxF* a, MtxF* b) {
    s32 i;

    for (i = 0; i < 16; i++) {
        if (((f32*)a)[i] != ((f32*)b)[i]) {
            return false;
        }
    }
    return true;
}

// Many NPCs replace the matrix of their head or chest right after it was placed, to look at the player. That would bring
// a hidden limb back at full size next to every loose piece, and keep the head of a lying body upright.
static void FixLimb(void) {
    MtxF current;
    MtxF below;

    if ((sPass == LIMB_PASS_NONE) || sIsIgnoring || !sIsPending) {
        return;
    }
    sIsPending = false;
    if (!sIsKnown || (sCurrentLimb >= sLimbCount) || !sHasShape[sCurrentLimb]) {
        return;
    }
    Matrix_Get(&current);
    if (IsSameMtx(&current, &sPlacedMtx[sCurrentLimb])) {
        return;
    }

    // Such NPCs replace the matrix below this one too. Anything else is just an accessory with its own position.
    Matrix_Pop();
    Matrix_Get(&below);
    if (!IsSameMtx(&current, &below)) {
        Matrix_Push();
        Matrix_Put(&current);
        return;
    }
    if (sIsForced || !IsAttached(sData, sCurrentLimb)) {
        Matrix_Put(&sPlacedMtx[sCurrentLimb]);
    } else {
        sLimbMtx[sCurrentLimb] = current;
        sPlacedMtx[sCurrentLimb] = current;
    }
    Matrix_Push();
}

// Only the shape of the chest changes, and not what is attached to it. It grows away from the spine.
static void SwellLimb(void) {
    MtxF mtx;
    Vec3f middle;
    f32 sin;
    f32 cos;
    f32* column[4];
    f32 thickness;
    s32 i;

    if ((sPass != LIMB_PASS_BODY) || sIsIgnoring || !sHasSwell || !sIsKnown || (sCallCount == 0) || (sData->swellLimb == 0) ||
        (sCurrentLimb != (sData->swellLimb - 1))) {
        return;
    }
    Matrix_Get(&mtx);
    sUnswollenMtx = mtx;
    sIsSwollen = true;
    sin = Math_SinS(sSwell.yaw);
    cos = Math_CosS(sSwell.yaw);
    thickness = CLAMP(sData->dimHeight * 0.1f, 3.0f, 9.0f);
    middle.x = mtx.xw - (sin * thickness * 0.5f);
    middle.y = mtx.yw + (thickness * 0.8f);
    middle.z = mtx.zw - (cos * thickness * 0.5f);
    column[0] = &mtx.xx;
    column[1] = &mtx.xy;
    column[2] = &mtx.xz;
    column[3] = &mtx.xw;
    for (i = 0; i < 4; i++) {
        f32* v = column[i];
        f32 x = v[0] - ((i == 3) ? middle.x : 0.0f);
        f32 y = v[1] - ((i == 3) ? middle.y : 0.0f);
        f32 z = v[2] - ((i == 3) ? middle.z : 0.0f);
        f32 ahead = (x * sin) + (z * cos);
        f32 aside = (x * cos) - (z * sin);
        f32 moreAhead = ahead * sSwell.forward;
        f32 moreAside = (aside * sSwell.side) + (ahead * sSwell.shift);

        v[0] += (moreAhead * sin) + (moreAside * cos);
        v[1] += y * sSwell.up;
        v[2] += (moreAhead * cos) - (moreAside * sin);
    }
    Matrix_Put(&mtx);
}

RECOMP_HOOK("Matrix_ToMtx") void Dismember_BeforeLimbDrawn(void) {
    sIsLimbMtx = sIsPending && !sIsIgnoring && (sCurrentLimb < sLimbCount) && sHasShape[sCurrentLimb];
    FixLimb();
    FocusView_BeforeMtx();
    SwellLimb();
}

void Dismember_AfterLimbDrawn(void) {
    if (sPass != LIMB_PASS_NONE) {
        LimbSkip_Mark(sGfxCtx->polyOpa.p, sIsLimbMtx ? sCurrentLimb : -1);
    }
    if (sIsSwollen) {
        sIsSwollen = false;
        Matrix_Put(&sUnswollenMtx);
    }
}

static void VisitLimb(void** skeleton, u8* object, s32 index, s32 parent, s32 skeletonSize) {
    while ((index != LIMB_DONE) && (index < skeletonSize) && (sLimbCount < MAX_LIMBS)) {
        StandardLimb* limb = (StandardLimb*)(object + ((u32)skeleton[index] & 0xFFFFFF));
        s32 self = sLimbCount++;

        sParent[self] = parent;
        sHasShape[self] = sShapeCount[self] = (limb->dList != NULL) ? 1 : 0;
        sJointPos[self].x = limb->jointPos.x;
        sJointPos[self].y = limb->jointPos.y;
        sJointPos[self].z = limb->jointPos.z;
        if (limb->child != LIMB_DONE) {
            VisitLimb(skeleton, object, limb->child, self, skeletonSize);
        }
        if (parent == NO_PARENT) {
            break;
        }
        index = limb->sibling;
    }
}

static s32 ReadSkeleton(PlayState* play, NpcData* data) {
    SkelAnime* skelAnime = data->skelAnime;
    u8 largest[MAX_LIMBS];
    u8* object;
    s32 i;

    sLimbCount = 0;
    if (skelAnime == NULL) {
        return false;
    }
    object = FindObjectContaining(play, skelAnime->skeleton);
    if (object == NULL) {
        // Another player wears his own copy of the model, which is selected while he is drawn.
        object = OS_PHYSICAL_TO_K0(gSegments[0x06]);
        if ((sActor == NULL) || (sActor->id != ACTOR_PLAYER) || ((u8*)skelAnime->skeleton < object) ||
            ((u8*)skelAnime->skeleton >= (object + 0x40000))) {
            return false;
        }
    }
    VisitLimb(skelAnime->skeleton, object, 0, NO_PARENT, skelAnime->limbCount);

    for (i = 0; i < sLimbCount; i++) {
        largest[i] = 0;
        sBone[i].x = sBone[i].y = sBone[i].z = 0.0f;
    }
    for (i = sLimbCount - 1; i > 0; i--) {
        s32 parent = sParent[i];

        sShapeCount[parent] += sShapeCount[i];
        // The main part of whatever is attached shows which way a limb points.
        if (sShapeCount[i] >= largest[parent]) {
            largest[parent] = sShapeCount[i];
            sBone[parent] = sJointPos[i];
        }
    }
    return sLimbCount > 0;
}

static s32 IsAttached(NpcData* data, s32 limb) {
    while (limb != NO_PARENT) {
        if (IsSevered(data, limb)) {
            return false;
        }
        limb = sParent[limb];
    }
    return true;
}

// Small enough to be a limb rather than half of the body.
static s32 IsCandidate(NpcData* data, s32 limb) {
    s32 max = sShapeCount[0] / 3;

    return (limb > 0) && (limb < sLimbCount) && (sShapeCount[limb] > 0) && (sShapeCount[limb] <= CLAMP(max, 1, 6)) &&
           IsAttached(data, limb);
}

static s32 IsWholeLimb(NpcData* data, s32 limb) {
    return IsCandidate(data, limb) && !IsCandidate(data, sParent[limb]);
}

static void RotateColumn(f32* x, f32* y, f32* z, Vec3f* axis, f32 cos) {
    f32 dot = ((axis->x * *x) + (axis->y * *y) + (axis->z * *z)) / (1.0f + cos);
    f32 newX = (*x * cos) + ((axis->y * *z) - (axis->z * *y)) + (axis->x * dot);
    f32 newY = (*y * cos) + ((axis->z * *x) - (axis->x * *z)) + (axis->y * dot);
    f32 newZ = (*z * cos) + ((axis->x * *y) - (axis->y * *x)) + (axis->z * dot);

    *x = newX;
    *y = newY;
    *z = newZ;
}

// Lets a limb of a dead body sink to the floor, whatever pose the NPC was in. Limbs are handled from the hips outwards,
// so every joint starts from where the previous one ended up. This gives the same result each frame, so nothing jitters.
static void DropLimb(s32 limb) {
    f32 floorY = sBodyFloorY;
    f32 thickness = CLAMP(sData->dimRadius * 0.3f, 4.0f, 14.0f);
    s32 isTorso = sShapeCount[limb] > CLAMP(sShapeCount[0] / 3, 1, 6);
    MtxF mtx;
    Vec3f joint;
    Vec3f dir;
    Vec3f target;
    Vec3f axis;
    f32 length;
    f32 bias;
    f32 flat;
    f32 cos;

    Matrix_Get(&mtx);
    if (limb == 0) {
        // Someone who was sitting or leaning would hover above the floor or be inside it.
        mtx.yw += ((floorY + thickness) - mtx.yw) * sLimp;
        Matrix_Put(&mtx);
    }
    joint.x = mtx.xw;
    joint.y = mtx.yw;
    joint.z = mtx.zw;

    if ((limb == sData->headLimb) && (limb != 0)) {
        // The head rolls to one side.
        s16 angle = sData->headRoll * sLimp;
        f32 sin = Math_SinS(angle);

        cos = Math_CosS(angle);
        axis.x = sBodyUp.x * sin;
        axis.y = sBodyUp.y * sin;
        axis.z = sBodyUp.z * sin;
    } else {
        Matrix_MultVec3f(&sBone[limb], &dir);
        dir.x -= joint.x;
        dir.y -= joint.y;
        dir.z -= joint.z;
        length = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
        if (length < (isTorso ? MAX(sData->dimHeight * 0.12f, 2.0f) : 2.0f)) {
            return;
        }
        if (!isTorso) {
            thickness *= 0.5f;
        }
        if (((joint.y + dir.y) <= (floorY + thickness + 2.0f)) && ((joint.y + dir.y) >= (floorY + 1.0f))) {
            return;
        }
        dir.x /= length;
        dir.y /= length;
        dir.z /= length;

        // Limbs that point straight up fall along the body: legs away from the head, the rest towards it.
        bias = 0.35f * fabsf(dir.y);
        if (!isTorso && ((((joint.x - sPlacedMtx[0].xw) * sBodyUp.x) + ((joint.y - sPlacedMtx[0].yw) * sBodyUp.y) +
                          ((joint.z - sPlacedMtx[0].zw) * sBodyUp.z)) < (sData->dimHeight * 0.15f))) {
            bias = -bias;
        }
        target.x = dir.x + (sBodyUp.x * bias);
        target.z = dir.z + (sBodyUp.z * bias);
        flat = sqrtf(SQ(target.x) + SQ(target.z));
        if (flat < 0.05f) {
            return;
        }
        target.y = ((floorY + thickness) - joint.y) / length;
        target.y = CLAMP(target.y, -0.9f, 0.9f);
        flat = sqrtf(1.0f - SQ(target.y)) / flat;
        target.x *= flat;
        target.z *= flat;

        // Only part of the way while the body is still settling.
        target.x = dir.x + ((target.x - dir.x) * sLimp);
        target.y = dir.y + ((target.y - dir.y) * sLimp);
        target.z = dir.z + ((target.z - dir.z) * sLimp);
        flat = sqrtf(SQ(target.x) + SQ(target.y) + SQ(target.z));
        if (flat < 0.05f) {
            return;
        }
        target.x /= flat;
        target.y /= flat;
        target.z /= flat;

        cos = (dir.x * target.x) + (dir.y * target.y) + (dir.z * target.z);
        axis.x = (dir.y * target.z) - (dir.z * target.y);
        axis.y = (dir.z * target.x) - (dir.x * target.z);
        axis.z = (dir.x * target.y) - (dir.y * target.x);
    }
    if (cos < -0.98f) {
        return;
    }

    RotateColumn(&mtx.xx, &mtx.yx, &mtx.zx, &axis, cos);
    RotateColumn(&mtx.xy, &mtx.yy, &mtx.zy, &axis, cos);
    RotateColumn(&mtx.xz, &mtx.yz, &mtx.zz, &axis, cos);
    Matrix_Put(&mtx);
}

void BodyTurn_Apply(const BodyTurn* turn, Vec3f* v) {
    Vec3f src = *v;

    Matrix_Push();
    Matrix_RotateYS(turn->yaw, MTXMODE_NEW);
    Matrix_RotateXS(turn->spin, MTXMODE_APPLY);
    Matrix_RotateYS(turn->twist - turn->yaw, MTXMODE_APPLY);
    Matrix_MultVec3f(&src, v);
    Matrix_Pop();
}

void BodyTurn_Undo(const BodyTurn* turn, Vec3f* v) {
    Vec3f src = *v;

    Matrix_Push();
    Matrix_RotateYS(turn->yaw - turn->twist, MTXMODE_NEW);
    Matrix_RotateXS(-turn->spin, MTXMODE_APPLY);
    Matrix_RotateYS(-turn->yaw, MTXMODE_APPLY);
    Matrix_MultVec3f(&src, v);
    Matrix_Pop();
}

void BodyTurn_ToRot(const BodyTurn* turn, Vec3s* rot) {
    MtxF mtx;

    Matrix_Push();
    Matrix_RotateYS(turn->yaw, MTXMODE_NEW);
    Matrix_RotateXS(turn->spin, MTXMODE_APPLY);
    Matrix_RotateYS(turn->twist - turn->yaw, MTXMODE_APPLY);
    Matrix_Get(&mtx);
    Matrix_MtxFToYXZRot(&mtx, rot, false);
    Matrix_Pop();
}

void Dismember_StartGrip(Actor* actor, s16 side) {
    bzero(&sGrip, sizeof(sGrip));
    sGrip.actor = actor;
    sGrip.side = side;
}

void Dismember_SetLoose(Actor* actor, f32 limp, f32 struggle, const Vec3f* direction) {
    bzero(&sGrip, sizeof(sGrip));
    sGrip.actor = actor;
    sGrip.isFound = true;
    sGrip.waist = -1;
    sGrip.limb[0] = sGrip.limb[1] = -1;
    sGrip.end[0] = sGrip.end[1] = -1;
    sGrip.stretch = limp;
    sGrip.struggle = struggle;
    sGrip.hang = *direction;
}

void Dismember_SetGrip(f32 stretch, f32 struggle) {
    sGrip.stretch = stretch;
    sGrip.struggle = struggle;
}

void Dismember_TurnGrip(const BodyTurn* turn) {
    sGrip.turn = *turn;
}

s32 Dismember_GetGrip(Vec3f* pos) {
    if ((sGrip.actor == NULL) || !sGrip.isFound) {
        return false;
    }
    pos[0] = sGrip.pos[0];
    pos[1] = sGrip.pos[1];
    return true;
}

s32 Dismember_CanTearGrip(void) {
    return sGrip.isFound && (sGrip.waist > 0);
}

s32 Dismember_IsUpperDrawn(void) {
    return sGrip.isUpperDrawn;
}

void Dismember_EndGrip(void) {
    sGrip.actor = NULL;
}

static s32 IsPartOf(s32 limb, s32 whole) {
    while (limb != NO_PARENT) {
        if (limb == whole) {
            return true;
        }
        limb = sParent[limb];
    }
    return false;
}

static void TurnTo(MtxF* mtx, Vec3f dir, Vec3f target, f32 k);

// Pulls the arm and the leg he holds straight, and lets the others hang and kick.
static void StretchLimb(s32 limb, const BodyTurn* turn) {
    s32 max = CLAMP(sShapeCount[0] / 3, 1, 6);
    f32 k = sGrip.stretch;
    MtxF mtx;
    Vec3f dir;
    Vec3f target = { 0.0f, 1.0f, 0.0f };
    f32 length;

    Matrix_Get(&mtx);
    Matrix_MultVec3f(&sBone[limb], &dir);
    dir.x -= mtx.xw;
    dir.y -= mtx.yw;
    dir.z -= mtx.zw;
    length = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
    if ((length < 2.0f) || (k <= 0.0f)) {
        return;
    }
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;

    if ((sGrip.limb[0] > 0) && IsPartOf(limb, sGrip.limb[0])) {
        BodyTurn_Apply(turn, &target);
    } else if ((sGrip.limb[1] > 0) && IsPartOf(limb, sGrip.limb[1])) {
        target.y = -1.0f;
        BodyTurn_Apply(turn, &target);
    } else if ((limb > 0) && (sShapeCount[limb] > 0) && (sShapeCount[limb] <= max)) {
        s16 phase = (sGripFrame * 0x1D00) + (limb * 0x2B00);

        s32 isDown = (sGrip.hang.x == 0.0f) && (sGrip.hang.y == 0.0f) && (sGrip.hang.z == 0.0f);

        target.x = sGrip.hang.x + (Math_SinS(phase) * 0.7f * sGrip.struggle);
        target.y = isDown ? -1.0f : sGrip.hang.y;
        target.z = sGrip.hang.z + (Math_CosS(phase + (limb * 0x1100)) * 0.7f * sGrip.struggle);
        k *= 0.7f;
    } else {
        return;
    }
    TurnTo(&mtx, dir, target, k);
    Matrix_Put(&mtx);
}

// Turns a limb that points to dir part of the way to target. Both have a length of 1, or nearly.
static void TurnTo(MtxF* mtx, Vec3f dir, Vec3f target, f32 k) {
    Vec3f axis;
    f32 length;
    f32 cos;

    if (((dir.x * target.x) + (dir.y * target.y) + (dir.z * target.z)) < -0.8f) {
        // Exactly the other way around. Goes around the side instead.
        target.x += 0.5f;
        target.z += 0.3f;
        k = MIN(k, 0.85f);
    }
    target.x = dir.x + ((target.x - dir.x) * k);
    target.y = dir.y + ((target.y - dir.y) * k);
    target.z = dir.z + ((target.z - dir.z) * k);
    length = sqrtf(SQ(target.x) + SQ(target.y) + SQ(target.z));
    if (length < 0.05f) {
        return;
    }
    target.x /= length;
    target.y /= length;
    target.z /= length;
    cos = (dir.x * target.x) + (dir.y * target.y) + (dir.z * target.z);
    if (cos < -0.98f) {
        return;
    }
    axis.x = (dir.y * target.z) - (dir.z * target.y);
    axis.y = (dir.z * target.x) - (dir.x * target.z);
    axis.z = (dir.x * target.y) - (dir.y * target.x);
    RotateColumn(&mtx->xx, &mtx->yx, &mtx->zx, &axis, cos);
    RotateColumn(&mtx->xy, &mtx->yy, &mtx->zy, &axis, cos);
    RotateColumn(&mtx->xz, &mtx->yz, &mtx->zz, &axis, cos);
}

// Around the side of the body, forward
static void LeanLimb(MtxF* mtx, f32 angle) {
    f32 sin = Math_SinF(angle);
    f32 cos = Math_CosF(angle);
    Vec3f axis = sPoseBody.x;

    axis.x *= sin;
    axis.y *= sin;
    axis.z *= sin;
    RotateColumn(&mtx->xx, &mtx->yx, &mtx->zx, &axis, cos);
    RotateColumn(&mtx->xy, &mtx->yy, &mtx->zy, &axis, cos);
    RotateColumn(&mtx->xz, &mtx->yz, &mtx->zz, &axis, cos);
}

// Seen from the body, with x to the side of this limb
static Vec3f FromBody(f32 x, f32 y, f32 z) {
    Vec3f dir = { 0.0f, 0.0f, 0.0f };

    AddScaled(&dir, &sPoseBody.x, x);
    AddScaled(&dir, &sPoseBody.y, y);
    AddScaled(&dir, &sPoseBody.z, z);
    Normalize(&dir);
    return dir;
}

static void TurnBone(MtxF* mtx, s32 limb, const Vec3f* target, f32 k) {
    Vec3f dir;

    if (k <= 0.01f) {
        return;
    }
    dir.x = (mtx->xx * sBone[limb].x) + (mtx->xy * sBone[limb].y) + (mtx->xz * sBone[limb].z);
    dir.y = (mtx->yx * sBone[limb].x) + (mtx->yy * sBone[limb].y) + (mtx->yz * sBone[limb].z);
    dir.z = (mtx->zx * sBone[limb].x) + (mtx->zy * sBone[limb].y) + (mtx->zz * sBone[limb].z);
    if (Normalize(&dir) < 1.0f) {
        return; // It ends here.
    }
    TurnTo(mtx, dir, *target, MIN(k, 1.0f));
}

static void PoseLimb(s32 limb) {
    const VictimPose* pose = sPose;
    s32 role = sRoles->role[limb];
    f32 fade = pose->fade;
    f32 side = sRoles->side[limb];
    f32 time = sGripFrame % 10000;
    f32 phase = (time * 1.45f) + (limb * 2.1f);
    Vec3f target;
    Vec3f drag = pose->hang;
    MtxF mtx;

    if (role == ROLE_NONE) {
        return;
    }
    Matrix_Get(&mtx);
    drag.x += Math_SinF(phase) * 0.7f * pose->struggle;
    drag.z += Math_CosF(phase + limb) * 0.7f * pose->struggle;
    switch (role) {
        case ROLE_CHEST:
            LeanLimb(&mtx, pose->bend * fade);
            break;
        case ROLE_HEAD:
            LeanLimb(&mtx, pose->nod * fade);
            break;
        case ROLE_THIGH:
        case ROLE_SHIN: {
            s32 isShin = role == ROLE_SHIN;
            s32 isLoose = (sPoseBody.y.y < 0.8f) || (pose->limp > 0.8f);

            target = FromBody(0.0f, -1.0f, 0.0f);
            TurnBone(&mtx, limb, &target, pose->stand * (1.0f - pose->kneel) * fade);
            target = isShin ? FromBody(0.0f, -0.05f, -1.0f) : FromBody(0.0f, -1.0f, 0.12f);
            TurnBone(&mtx, limb, &target, pose->kneel * fade);
            if (pose->dance > 0.0f) {
                f32 swing = Math_SinF((pose->dancePhase + ((side > 0.0f) ? 0.5f : 0.0f)) * 6.2831853f);
                f32 up = MAX(swing, 0.0f);

                target = isShin ? FromBody(0.0f, -1.0f, -0.9f * up)
                                : FromBody(0.0f, -1.0f + (0.45f * up), (1.15f * up) - (0.25f * MAX(-swing, 0.0f)));
                TurnBone(&mtx, limb, &target, pose->dance * fade);
            }
            Normalize(&drag);
            TurnBone(&mtx, limb, &drag,
                     pose->limp * (1.0f - pose->kneel) * (1.0f - pose->dance) * (isLoose ? 0.9f : 0.12f) * fade);
            break;
        }
        case ROLE_ARM:
        case ROLE_FOREARM: {
            f32 wave = Math_SinF((time * 1.9f) + (limb * 2.0f)) * 0.35f * pose->struggle;

            Normalize(&drag);
            TurnBone(&mtx, limb, &drag, pose->limp * 0.75f * fade);
            target = (role == ROLE_ARM) ? FromBody(side * 0.85f, 0.55f + wave, 0.1f)
                                        : FromBody(side * (0.1f + wave), 1.0f, 0.15f + wave);
            TurnBone(&mtx, limb, &target, pose->hands * fade);
            break;
        }
        default:
            break;
    }
    Matrix_Put(&mtx);
}

static void GetBodyUp(Actor* actor, Vec3f* up) {
    Vec3f y = { 0.0f, 1.0f, 0.0f };

    Matrix_Push();
    Matrix_RotateYS(actor->shape.rot.y, MTXMODE_NEW);
    Matrix_RotateXS(actor->shape.rot.x, MTXMODE_APPLY);
    Matrix_RotateZS(actor->shape.rot.z, MTXMODE_APPLY);
    Matrix_MultVec3f(&y, up);
    Matrix_Pop();
}

static s32 FindHead(Actor* actor, NpcData* data) {
    Vec3f up;
    f32 headY = -FLT_MAX;
    s32 head = -1;
    s32 i;

    if (actor->id == ACTOR_PLAYER) {
        return ((sLimbCount > PLAYER_LIMB_HEAD) && IsAttached(data, PLAYER_LIMB_HEAD - 1)) ? (PLAYER_LIMB_HEAD - 1) : -1;
    }

    if ((sPose != NULL) && sRoles->isFound) {
        return ((sRoles->head > 0) && IsAttached(data, sRoles->head)) ? sRoles->head : -1;
    }

    for (i = 0; i < data->pieceCount; i++) {
        if (data->pieces[i].isHead) {
            return -1; // Nobody has two. Without this an arm would be next.
        }
    }

    // The head is the limb with the highest joint, seen from the body itself, which may be lying down.
    GetBodyUp(actor, &up);
    for (i = 1; i < sLimbCount; i++) {
        f32 height = (sLimbMtx[i].xw * up.x) + (sLimbMtx[i].yw * up.y) + (sLimbMtx[i].zw * up.z);

        if (IsWholeLimb(data, i) && (height > headY)) {
            headY = height;
            head = i;
        }
    }
    return head;
}

// The head, arm or leg of a player that is closest to where the bullet hit. All forms are built the same way.
static s32 FindNearestPart(Actor* actor, NpcData* data) {
    static const u8 sPlayerParts[] = { PLAYER_LIMB_HEAD - 1, PLAYER_LIMB_LEFT_SHOULDER - 1, PLAYER_LIMB_RIGHT_SHOULDER - 1,
                                       PLAYER_LIMB_LEFT_THIGH - 1, PLAYER_LIMB_RIGHT_THIGH - 1 };
    f32 nearest = FLT_MAX;
    s32 found = -1;
    s32 i;
    s32 k;

    if (sLimbCount < (PLAYER_LIMB_MAX - 1)) {
        return -1;
    }
    for (i = 0; i < ARRAY_COUNT(sPlayerParts); i++) {
        s32 limb = sPlayerParts[i];

        if (!IsAttached(data, limb)) {
            continue;
        }
        // The joints down to the hand or the foot, or the head and the hat
        for (k = limb; k < (limb + ((i == 0) ? 2 : 3)); k++) {
            f32 distSq = SQ(sLimbMtx[k].xw - actor->world.pos.x - data->severPos.x) +
                         SQ(sLimbMtx[k].yw - actor->world.pos.y - data->severPos.y) +
                         SQ(sLimbMtx[k].zw - actor->world.pos.z - data->severPos.z);

            if (distSq < nearest) {
                nearest = distSq;
                found = limb;
            }
        }
    }
    return found;
}

static s32 ChooseLimb(Actor* actor, NpcData* data, SeverRequest request) {
    f32 minArmY = actor->world.pos.y + (data->dimHeight * 0.45f);
    s32 head = FindHead(actor, data);
    s32 chosen = -1;
    s32 found = 0;
    s32 i;

    if (request == SEVER_HEAD) {
        return head;
    }
    if ((request == SEVER_ANY) && (Rand_ZeroOne() < 0.35f)) {
        return head;
    }

    for (i = 1; i < sLimbCount; i++) {
        if ((i == head) || !IsWholeLimb(data, i)) {
            continue;
        }
        if ((request == SEVER_ARM) && (((sPose != NULL) && sRoles->isFound) ? (sRoles->role[i] != ROLE_ARM)
                                                                            : (sLimbMtx[i].yw < minArmY))) {
            continue;
        }
        found++;
        if (Rand_ZeroOne() * found < 1.0f) {
            chosen = i;
        }
    }
    return chosen;
}

// The lowest part of the body that has the arms and the head, but not the legs. Returns -1 for anyone with an unusual
// build, and for children and giants.
static s32 FindWaist(Actor* actor, NpcData* data) {
    f32 originY = actor->world.pos.y + (actor->shape.yOffset * actor->scale.y);
    f32 height = 0.0f;
    s32 waist = -1;
    s32 i;
    s32 k;

    for (i = 1; i < sLimbCount; i++) {
        if (IsAttached(data, i)) {
            height = MAX(height, sLimbMtx[i].yw - originY);
        }
    }
    if ((height < 34.0f) || (height > 100.0f)) {
        return -1;
    }
    for (i = 1; i < sLimbCount; i++) {
        f32 y = sLimbMtx[i].yw - originY;
        s32 hasFeet = false;

        if (!IsAttached(data, i) || (sShapeCount[i] < 3) || ((sShapeCount[0] - sShapeCount[i]) < 2) ||
            (y < (height * 0.28f)) || (y > (height * 0.8f)) || ((waist >= 0) && (sShapeCount[i] <= sShapeCount[waist]))) {
            continue;
        }
        for (k = i + 1; k < sLimbCount; k++) {
            s32 parent = k;

            while ((parent != NO_PARENT) && (parent != i)) {
                parent = sParent[parent];
            }
            if ((parent == i) && ((sLimbMtx[k].yw - originY) < (height * 0.2f))) {
                hasFeet = true;
                break;
            }
        }
        if (!hasFeet) {
            waist = i;
        }
    }
    return waist;
}

// The joint at the end of an arm or leg
static s32 FindEnd(s32 limb) {
    s32 i;

    for (i = limb + 1; i < sLimbCount; i++) {
        if ((sParent[i] == limb) && (sShapeCount[i] > 0) && (sJointPos[i].x == sBone[limb].x) &&
            (sJointPos[i].y == sBone[limb].y) && (sJointPos[i].z == sBone[limb].z)) {
            limb = i;
        }
    }
    return limb;
}

static void GetPoseBody(Actor* actor) {
    static Vec3f sAxes[] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };

    Matrix_Push();
    Matrix_RotateYS(actor->shape.rot.y, MTXMODE_NEW);
    Matrix_RotateXS(actor->shape.rot.x, MTXMODE_APPLY);
    Matrix_RotateZS(actor->shape.rot.z, MTXMODE_APPLY);
    Matrix_MultVec3f(&sAxes[0], &sPoseBody.x);
    Matrix_MultVec3f(&sAxes[1], &sPoseBody.y);
    Matrix_MultVec3f(&sAxes[2], &sPoseBody.z);
    Matrix_Pop();
}

static void FindRoles(Actor* actor, NpcData* data) {
    s32 head = FindHead(actor, data);
    s32 waist = FindWaist(actor, data);
    s32 i;

    bzero(sRoles, sizeof(*sRoles));
    for (i = 1; i < sLimbCount; i++) {
        s32 isUpper = (waist > 0) ? IsPartOf(i, waist) : ((sLimbMtx[i].yw - actor->world.pos.y) > (data->dimHeight * 0.45f));
        s32 end;
        s32 lower;
        Vec3f way;
        f32 side;

        if ((i == head) || !IsWholeLimb(data, i)) {
            continue;
        }
        end = FindEnd(i);
        way.x = sLimbMtx[end].xw - sLimbMtx[i].xw;
        way.y = sLimbMtx[end].yw - sLimbMtx[i].yw;
        way.z = sLimbMtx[end].zw - sLimbMtx[i].zw;
        if ((SQ(way.x) + SQ(way.y) + SQ(way.z)) < SQ(5.0f)) {
            continue; // Hair, or a bag
        }
        way.x = sLimbMtx[i].xw - actor->world.pos.x;
        way.y = sLimbMtx[i].yw - actor->world.pos.y;
        way.z = sLimbMtx[i].zw - actor->world.pos.z;
        side = (Dot(&way, &sPoseBody.x) > 0.0f) ? 1.0f : -1.0f;
        sRoles->role[i] = isUpper ? ROLE_ARM : ROLE_THIGH;
        sRoles->side[i] = side;
        for (lower = i + 1; lower < sLimbCount; lower++) {
            if ((sParent[lower] == i) && (sShapeCount[lower] > 0) && (sJointPos[lower].x == sBone[i].x) &&
                (sJointPos[lower].y == sBone[i].y) && (sJointPos[lower].z == sBone[i].z)) {
                sRoles->role[lower] = isUpper ? ROLE_FOREARM : ROLE_SHIN;
                sRoles->side[lower] = side;
                break;
            }
        }
    }
    if (head > 0) {
        sRoles->role[head] = ROLE_HEAD;
    }
    if (waist > 0) {
        sRoles->role[waist] = ROLE_CHEST;
    }
    sRoles->head = head;
    sRoles->waist = waist;
    sRoles->isFound = true;
}

static void FindGrip(Actor* actor, NpcData* data) {
    f32 sin = Math_SinS(sGrip.side);
    f32 cos = Math_CosS(sGrip.side);
    s32 head = FindHead(actor, data);
    f32 best[2] = { -FLT_MAX, -FLT_MAX };
    f32 lowest = FLT_MAX;
    s32 low = 0;
    s32 i;

    sGrip.waist = FindWaist(actor, data);
    sGrip.limb[0] = sGrip.limb[1] = -1;
    for (i = 1; i < sLimbCount; i++) {
        f32 side = (sLimbMtx[i].xw * sin) + (sLimbMtx[i].zw * cos);
        s32 isUpper = (sGrip.waist > 0) ? IsPartOf(i, sGrip.waist)
                                        : ((sLimbMtx[i].yw - actor->world.pos.y) > (data->dimHeight * 0.45f));
        s32 end;
        f32 length;

        if (!IsAttached(data, i)) {
            continue;
        }
        if (!isUpper && (sLimbMtx[i].yw < lowest)) {
            lowest = sLimbMtx[i].yw;
            low = i;
        }
        if ((i == head) || !IsWholeLimb(data, i)) {
            continue;
        }
        end = FindEnd(i);
        length = sqrtf(SQ(sLimbMtx[end].xw - sLimbMtx[i].xw) + SQ(sLimbMtx[end].yw - sLimbMtx[i].yw) +
                       SQ(sLimbMtx[end].zw - sLimbMtx[i].zw));
        if (length < 5.0f) {
            continue; // Hair, or a bag
        }
        // The arm on one side and the leg on the other
        side *= isUpper ? 1.0f : -1.0f;
        if (side > best[isUpper ? 0 : 1]) {
            best[isUpper ? 0 : 1] = side;
            sGrip.limb[isUpper ? 0 : 1] = i;
            sGrip.end[isUpper ? 0 : 1] = (end == i) ? i : sParent[end];
        }
    }
    // By the neck, or the bottom of a robe
    if (sGrip.limb[0] < 0) {
        sGrip.end[0] = MAX(head, 0);
    }
    if (sGrip.limb[1] < 0) {
        sGrip.end[1] = low;
    }
    for (i = 0; i < 2; i++) {
        sGrip.pos[i].x = sLimbMtx[sGrip.end[i]].xw;
        sGrip.pos[i].y = sLimbMtx[sGrip.end[i]].yw;
        sGrip.pos[i].z = sLimbMtx[sGrip.end[i]].zw;
    }
    sGrip.isFound = true;
}

// Which way a limb points, away from the body. Heads don't have a next joint.
static void GetLimbDir(s32 limb, s32 isHead, Vec3f* dir, f32* length) {
    MtxF* mtx = &sLimbMtx[limb];
    Vec3f* bone = &sBone[limb];

    dir->x = (mtx->xx * bone->x) + (mtx->xy * bone->y) + (mtx->xz * bone->z);
    dir->y = (mtx->yx * bone->x) + (mtx->yy * bone->y) + (mtx->yz * bone->z);
    dir->z = (mtx->zx * bone->x) + (mtx->zy * bone->y) + (mtx->zz * bone->z);
    *length = sqrtf(SQ(dir->x) + SQ(dir->y) + SQ(dir->z));
    if (isHead || (*length < 1.5f)) {
        MtxF* parent = &sLimbMtx[(sParent[limb] == NO_PARENT) ? limb : sParent[limb]];

        dir->x = mtx->xw - parent->xw;
        dir->y = mtx->yw - parent->yw;
        dir->z = mtx->zw - parent->zw;
        *length = sqrtf(SQ(dir->x) + SQ(dir->y) + SQ(dir->z));
    }
    if (*length < 0.5f) {
        dir->x = dir->z = 0.0f;
        dir->y = *length = 1.0f;
    }
    dir->x /= *length;
    dir->y /= *length;
    dir->z /= *length;
}

// So that the wound can be closed with something of the right size
static void MeasureWound(NpcData* data, SeveredPiece* piece) {
    Vec3f joint = piece->stumpPos;
    f32 most = data->dimRadius * (piece->isHalf ? 0.6f : (piece->isHead ? 0.24f : 0.3f));
    f32 length;

    GetLimbDir(piece->limb, piece->isHead, &piece->dir, &length);
    if (piece->isHead) {
        length = data->dimHeight * 0.2f;
    }
    piece->radius = Flesh_Measure(sBodyStart, sBodyEnd, &joint, &piece->dir, length);
    if (piece->radius <= 0.0f) {
        piece->radius = most * 0.75f;
    }
    if (piece->isHead) {
        piece->radius *= 0.62f; // Around the neck there is hair and a chin.
    }
    piece->radius = CLAMP(piece->radius, 0.8f, MAX(most, 1.0f));
}

static void SeverHalf(Actor* actor, NpcData* data, s32 limb) {
    SeveredPiece* piece = &data->pieces[data->pieceCount];

    bzero(piece, sizeof(*piece));
    piece->limb = limb;
    piece->isHalf = true;
    piece->mtx = sLimbMtx[limb];
    piece->pos.x = piece->stumpPos.x = piece->mtx.xw;
    piece->pos.y = piece->stumpPos.y = piece->mtx.yw;
    piece->pos.z = piece->stumpPos.z = piece->mtx.zw;
    piece->mtx.xw = piece->mtx.yw = piece->mtx.zw = 0.0f;
    MeasureWound(data, piece);
    // Slides off the legs, away from the player.
    piece->yaw = actor->yawTowardsPlayer + 0x8000 + (s16)Rand_CenteredFloat(0x4000);
    piece->spinSpeed = 0x80;
    piece->twistSpeed = ((Rand_ZeroOne() < 0.5f) ? -1 : 1) * (0x300 + (s16)(Rand_ZeroOne() * 0x500));
    piece->velocity.x = Math_SinS(piece->yaw) * 3.2f;
    piece->velocity.y = 4.0f + (Rand_ZeroOne() * 2.0f);
    piece->velocity.z = Math_CosS(piece->yaw) * 3.2f;
    piece->bleedTimer = HALF_BLEED_FRAMES;
    data->pieceCount++;
    data->isHalved = true;
}

// An arm of someone against a wall may stick through it, and would fall down on the other side.
static void KeepOutOfWalls(PlayState* play, Actor* actor, SeveredPiece* piece) {
    CollisionPoly* poly;
    Vec3f from = actor->world.pos;
    Vec3f hit;
    Vec3f n;
    s32 bgId;

    from.y = MAX(from.y + 10.0f, piece->pos.y);
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &piece->pos, &hit, &poly, true, false, false, true, &bgId)) {
        CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
        piece->pos.x = hit.x + (n.x * 5.0f);
        piece->pos.y = hit.y + (n.y * 5.0f);
        piece->pos.z = hit.z + (n.z * 5.0f);
    }
}

static void SeverLimb(PlayState* play, Actor* actor, NpcData* data, s32 limb, s32 isHead, f32 force) {
    SeveredPiece* piece;
    s16 yaw;

    if ((limb < 0) || (data->pieceCount >= MAX_PIECES)) {
        return;
    }

    piece = &data->pieces[data->pieceCount];
    piece->limb = limb;
    piece->isHead = isHead;
    piece->isKicked = piece->isHalf = piece->isGone = piece->isHeld = piece->isToppling = false;
    piece->twist = 0;
    piece->damage = 0.0f;
    piece->mtx = sLimbMtx[limb];
    piece->pos.x = piece->stumpPos.x = piece->mtx.xw;
    piece->pos.y = piece->stumpPos.y = piece->mtx.yw;
    piece->pos.z = piece->stumpPos.z = piece->mtx.zw;
    piece->mtx.xw = piece->mtx.yw = piece->mtx.zw = 0.0f;
    MeasureWound(data, piece);
    KeepOutOfWalls(play, actor, piece);

    // Pieces of someone who was blown up fly everywhere, others away from the player.
    if (data->severRequest == SEVER_ALL) {
        yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    } else if (data->severRequest >= SEVER_NEAR) {
        // Where the bullet went, which is the same in every game
        yaw = (s16)(data->linkSeed & 0xFFFF) + (s16)Rand_CenteredFloat(0x6000);
    } else {
        yaw = actor->yawTowardsPlayer + 0x8000 + (s16)Rand_CenteredFloat(0x6000);
    }
    piece->yaw = yaw;
    piece->spin = 0;
    piece->spinSpeed = 0x1000 + (s16)(Rand_ZeroOne() * 0x0C00);
    piece->velocity.x = Math_SinS(yaw) * 4.0f * force;
    piece->velocity.y = (6.0f + (Rand_ZeroOne() * 4.0f)) * ((force + 1.0f) * 0.5f);
    piece->velocity.z = Math_CosS(yaw) * 4.0f * force;
    piece->bleedTimer = STUMP_BLEED_FRAMES;
    if ((sPose != NULL) && sPose->isGentle) {
        piece->velocity.y *= 0.15f; // Just lets go
        piece->spinSpeed /= 4;
    }
    data->pieceCount++;

    if (data->severRequest == SEVER_ALL) {
        // The explosion itself already makes plenty of blood.
        piece->bleedTimer = isHead ? STUMP_BLEED_FRAMES : 0;
    } else if (data->canBleed) {
        Blood_SpawnHit(play, &piece->stumpPos);
    }
}

static void Sever(PlayState* play, Actor* actor, NpcData* data) {
    s32 i;

    // If the NPC's draw function does anything unusual, the limbs can't be told apart.
    if (!data->isSkeletonKnown || (sLimbCount == 0) || (data->pieceCount >= MAX_PIECES)) {
        return;
    }

    // The limbs can lie somewhere else than the NPC, so keep drawing it.
    actor->flags |= ACTOR_FLAG_DRAW_CULLING_DISABLED;
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);

    if (data->severRequest == SEVER_HALF) {
        s32 waist = IsGripped()                              ? sGrip.waist
                    : ((sPose != NULL) && sRoles->isFound) ? sRoles->waist
                                                             : FindWaist(actor, data);

        if (waist > 0) {
            SeverHalf(actor, data, waist);
            if (IsGripped()) {
                SeveredPiece* piece = &data->pieces[data->pieceCount - 1];

                // As if they stood upright, so that it can be turned like the body
                piece->isHeld = true;
                piece->yaw = sGrip.turn.yaw;
                piece->spin = sGrip.turn.spin;
                piece->twist = sGrip.turn.twist;
                BodyTurn_Undo(&sGrip.turn, &piece->dir);
                Matrix_Push();
                Matrix_RotateYS(piece->yaw - piece->twist, MTXMODE_NEW);
                Matrix_RotateXS(-piece->spin, MTXMODE_APPLY);
                Matrix_RotateYS(-piece->yaw, MTXMODE_APPLY);
                Matrix_Mult(&piece->mtx, MTXMODE_APPLY);
                Matrix_Get(&piece->mtx);
                Matrix_Pop();
            }
            return;
        }
        data->severRequest = SEVER_ANY;
    }
    if (data->severRequest == SEVER_ALL) {
        // Every loose piece means drawing the whole NPC once more, so this is what costs the most.
        f32 force = ((sPose != NULL) && sPose->isGentle) ? 0.15f : 1.0f;

        SeverLimb(play, actor, data, FindHead(actor, data), true, 2.0f * force);
        for (i = 1; (i < sLimbCount) && (data->pieceCount < Splatter_GetMaxPieces()); i++) {
            if (IsWholeLimb(data, i)) {
                SeverLimb(play, actor, data, i, false, (1.6f + (Rand_ZeroOne() * 1.4f)) * force);
            }
        }
    } else if ((data->severRequest == SEVER_NEAR) || (data->severRequest == SEVER_NEAR_BURST)) {
        s32 limb = FindNearestPart(actor, data);
        s32 count = data->pieceCount;
        s32 isHead = limb == (PLAYER_LIMB_HEAD - 1);

        SeverLimb(play, actor, data, limb, isHead, 1.0f);
        if (isHead && (data->severRequest == SEVER_NEAR_BURST) && (data->pieceCount > count)) {
            data->pieces[count].isGone = true;
        }
    } else {
        s32 head = FindHead(actor, data);
        s32 limb = ChooseLimb(actor, data, data->severRequest);

        if (data->severRequest == SEVER_HEAD_BURST) {
            s32 count = data->pieceCount;

            SeverLimb(play, actor, data, head, true, 1.0f);
            if (data->pieceCount > count) {
                data->pieces[count].isGone = true;
            }
            return;
        }
        SeverLimb(play, actor, data, limb, limb == head, 1.0f);
    }
}

// What came off in the game of another player, see corpse_link.c
static void SeverMissing(PlayState* play, Actor* actor, NpcData* data) {
    s32 head;
    s32 i;

    if (data->isSkeletonKnown && (sLimbCount > 0)) {
        head = FindHead(actor, data);
        for (i = 1; (i < sLimbCount) && (i < sCallCount); i++) {
            if (((data->lieSever[i / 32] >> (i % 32)) & 1) && IsAttached(data, i)) {
                actor->flags |= ACTOR_FLAG_DRAW_CULLING_DISABLED;
                SeverLimb(play, actor, data, i, i == head, 0.5f);
            }
        }
    }
    data->lieSever[0] = data->lieSever[1] = 0;
}

#define PIECE_LIFT 4.0f // Half of how thick a limb is
#define GROUND_UPDATES 16

// Where something that fell down lies on, or BGCHECK_Y_MIN
static f32 GetGround(PlayState* play, const Vec3f* pos) {
    CollisionPoly* poly;
    Vec3f above = *pos;

    above.y += 20.0f;
    return BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
}

// Where there is no ground at all it keeps falling, until nobody can see it any more.
static s32 HasFallenAway(Actor* actor, SeveredPiece* piece) {
    if (piece->pos.y > (actor->world.pos.y - FALL_AWAY)) {
        return false;
    }
    piece->isGone = true;
    piece->spinSpeed = 0;
    return true;
}

// Whether the ground below something that lies still has gone. There's no need to look at all of them every time.
static s32 HasLostGround(PlayState* play, Actor* actor, NpcData* data, SeveredPiece* piece, f32 lift) {
    return !piece->isGone && (((play->gameplayFrames + ((u32)actor >> 4) + (piece - data->pieces)) % GROUND_UPDATES) == 0) &&
           ((GetGround(play, &piece->pos) + lift) < (piece->pos.y - 2.0f));
}

// An arm or a leg comes down at any angle, often standing on its wound or halfway in the ground. Finds the angle at which it
// lies along the ground, also on a slope. Returns false if it does already.
static s32 FindLyingSpin(PlayState* play, Actor* actor, NpcData* data, SeveredPiece* piece, s16* spin) {
    f32 length = CLAMP(data->dimHeight * 0.3f, 8.0f, 30.0f);
    f32 turnSin = Math_SinS(piece->twist - piece->yaw);
    f32 turnCos = Math_CosS(piece->twist - piece->yaw);
    f32 side = (piece->dir.x * turnCos) + (piece->dir.z * turnSin);
    f32 ahead = (piece->dir.z * turnCos) - (piece->dir.x * turnSin);
    f32 up = piece->dir.y;
    f32 reach = sqrtf(SQ(ahead) + SQ(up));
    f32 rise;
    f32 sin;
    f32 cos;
    Vec3f end = piece->pos;
    s16 start;
    s32 isOther;

    if (reach < 0.3f) {
        return false; // It turns around its own length.
    }
    start = -Math_Atan2S(ahead, up);
    isOther = ABS_ALT((s16)(start + 0x4000 - piece->spin)) > ABS_ALT((s16)(start - 0x4000 - piece->spin));
    *spin = start + (isOther ? -0x4000 : 0x4000);

    sin = Math_SinS(piece->yaw);
    cos = Math_CosS(piece->yaw);
    ahead = (up * Math_SinS(*spin)) + (ahead * Math_CosS(*spin));
    end.x += ((side * cos) + (ahead * sin)) * length;
    end.z += ((ahead * cos) - (side * sin)) * length;
    rise = (GetGround(play, &end) + PIECE_LIFT - piece->pos.y) / (length * reach);
    rise = CLAMP(rise, -0.9f, 0.9f);
    *spin = start + (isOther ? -1 : 1) * Math_Atan2S(sqrtf(1.0f - SQ(rise)), rise);
    return ABS_ALT((s16)(*spin - piece->spin)) > 0x100;
}

// Falls over, faster and faster
static void Topple(PlayState* play, Actor* actor, NpcData* data, SeveredPiece* piece) {
    s16 spin;
    s16 left;
    s32 speed = ABS_ALT(piece->spinSpeed) + 0x1C0;

    if (!FindLyingSpin(play, actor, data, piece, &spin)) {
        piece->spinSpeed = 0;
        piece->isToppling = false;
        return;
    }
    left = spin - piece->spin;
    if (ABS_ALT(left) <= speed) {
        piece->spin = spin;
        piece->spinSpeed = 0;
        piece->isToppling = false;
        return;
    }
    piece->spinSpeed = (left > 0) ? MIN(speed, 0x1800) : -MIN(speed, 0x1800);
    piece->spin += piece->spinSpeed;
}

// The upper half tips over and ends up lying flat, instead of rolling around like the smaller pieces.
static void UpdateHalf(PlayState* play, Actor* actor, NpcData* data, SeveredPiece* piece) {
    Vec3f prev = piece->pos;
    f32 floorY;

    if (piece->isHeld) {
        return;
    }
    if (piece->bleedTimer > 0) {
        piece->bleedTimer--;
        if (data->canBleed) {
            // A little fountain on top of the legs, in time with the heart
            if ((piece->bleedTimer % 2) == 0) {
                f32 strength = (f32)piece->bleedTimer / HALF_BLEED_FRAMES;
                f32 beat = 0.75f + (0.25f * Math_SinS(piece->bleedTimer * 0x1800));

                Blood_SpawnDroplets(play, &piece->stumpPos, 4, 1.3f, 3.0f + (7.5f * strength * beat));
            }
            if ((piece->bleedTimer % 4) == 1) {
                Blood_SpawnDroplets(play, &piece->pos, 2, 1.5f, 1.5f);
            }
        }
    }
    if (piece->spinSpeed == 0) {
        Math_StepToF(&piece->limp, 1.0f, 1.0f / 12.0f);
        if (!HasLostGround(play, actor, data, piece, CLAMP(data->dimRadius * 0.3f, 4.0f, 14.0f))) {
            return;
        }
        piece->spinSpeed = 1;
        piece->velocity.x = piece->velocity.y = piece->velocity.z = 0.0f;
    }

    floorY = GetGround(play, &piece->pos) + CLAMP(data->dimRadius * 0.3f, 4.0f, 14.0f);

    piece->velocity.y -= 1.0f;
    piece->pos.x += piece->velocity.x;
    piece->pos.y += piece->velocity.y;
    piece->pos.z += piece->velocity.z;
    Feral_BounceOffWalls(play, &prev, &piece->pos, &piece->velocity);
    if (HasFallenAway(actor, piece)) {
        return;
    }
    piece->twist += piece->twistSpeed;
    piece->twistSpeed -= piece->twistSpeed / 12;

    if ((piece->pos.y <= floorY) && (piece->velocity.y < 0.0f)) {
        piece->pos.y = floorY;
        piece->velocity.x *= 0.7f;
        piece->velocity.y *= (piece->velocity.y < -5.0f) ? -0.25f : 0.0f;
        piece->velocity.z *= 0.7f;
    }

    piece->spinSpeed += 0xE0;
    if ((piece->spin + piece->spinSpeed) < LYING) {
        piece->spin += piece->spinSpeed;
        return;
    }
    piece->spin = LYING;
    if (!piece->hasLanded) {
        piece->hasLanded = true;
        piece->spinSpeed = -0x390; // Never exactly 0 on the way back, which means that it lies still
        Actor_PlaySfx(actor, NA_SE_EV_HUMAN_BOUND);
        if (data->canBleed) {
            Blood_SpawnDroplets(play, &piece->pos, 6, 3.0f, 4.0f);
        }
    } else if (piece->pos.y <= (floorY + 0.5f)) {
        piece->spinSpeed = 0;
        if (data->canBleed && (data->charred < 0.5f)) {
            Splatter_Pool(play, &piece->pos, 34.0f);
        }
    } else {
        piece->spinSpeed = 1; // Still falling
    }
}

static void UpdatePiece(PlayState* play, Actor* actor, NpcData* data, SeveredPiece* piece) {
    if (piece->isHalf) {
        UpdateHalf(play, actor, data, piece);
        return;
    }
    if (piece->bleedTimer > 0) {
        piece->bleedTimer--;
        if (data->canBleed && ((piece->bleedTimer % 2) == 0)) {
            Blood_SpawnDroplets(play, &piece->stumpPos, 2, 1.5f, 2.0f + (piece->bleedTimer * 0.15f));
        }
    }

    if (piece->isGone) {
        return;
    }
    if ((piece->spinSpeed == 0) && !piece->isHeld && HasLostGround(play, actor, data, piece, PIECE_LIFT)) {
        piece->spinSpeed = 0x400;
        piece->velocity.x = piece->velocity.y = piece->velocity.z = 0.0f;
        piece->isToppling = false;
    }
    if (piece->isToppling && ((piece->velocity.x != 0.0f) || (piece->velocity.y != 0.0f) || (piece->velocity.z != 0.0f))) {
        piece->isToppling = false; // Kicked or shot
    }
    if (piece->spinSpeed != 0) {
        Vec3f prev = piece->pos;
        f32 floorY;

        if (piece->isToppling) {
            Topple(play, actor, data, piece);
            return;
        }
        floorY = GetGround(play, &piece->pos) + PIECE_LIFT;

        piece->velocity.y -= 1.0f;
        piece->pos.x += piece->velocity.x;
        piece->pos.y += piece->velocity.y;
        piece->pos.z += piece->velocity.z;
        piece->spin += piece->spinSpeed;
        Feral_BounceOffWalls(play, &prev, &piece->pos, &piece->velocity);
        if (HasFallenAway(actor, piece)) {
            return;
        }

        if ((piece->pos.y <= floorY) && (piece->velocity.y < 0.0f)) {
            piece->pos.y = floorY;
            if (data->canBleed) {
                Blood_SpawnDroplets(play, &piece->pos, 3, 2.0f, 3.0f);
            }
            if (piece->velocity.y > -2.5f) {
                piece->velocity.x = piece->velocity.y = piece->velocity.z = 0.0f;
                piece->isToppling = !piece->isHead;
                piece->spinSpeed = piece->isHead ? 0 : 1;
                return;
            }
            // A kicked head bounces and rolls further.
            piece->velocity.x *= piece->isKicked ? 0.78f : 0.6f;
            piece->velocity.y *= piece->isKicked ? -0.55f : -0.4f;
            piece->velocity.z *= piece->isKicked ? 0.78f : 0.6f;
            piece->spinSpeed /= 2;
        }
    }
}

static s32 IsPieceVisible(PlayState* play, NpcData* data, SeveredPiece* piece) {
    return !piece->isGone && Camera_CanSee(play, &piece->pos, MAX(data->dimHeight, 60), 3000.0f);
}

// A body with loose pieces isn't left out by the game when it's out of the picture. Most of the time it can be, but some of
// what is found while drawing it is still needed: where it bleeds, and where it can be shot.
static s32 CanSkipBody(PlayState* play, Actor* actor, NpcData* data) {
    Vec3f middle;
    s32 i;

    if ((data->state != NPC_STATE_DYING) || !data->isSkeletonKnown || (data->severRequest != SEVER_NONE) ||
        ((data->lieSever[0] | data->lieSever[1]) != 0) || (data->headLimb == 0) || (data->bodyFrame == 0) || (sGrip.actor == actor)) {
        return false;
    }
    for (i = 0; i < data->pieceCount; i++) {
        if ((data->pieces[i].bleedTimer > 0) || data->pieces[i].isHeld) {
            return false;
        }
    }
    // It may have been pushed since then.
    for (i = 0; i < 2; i++) {
        data->bodyEnds[i].x += actor->world.pos.x - data->bodyPos.x;
        data->bodyEnds[i].y += actor->world.pos.y - data->bodyPos.y;
        data->bodyEnds[i].z += actor->world.pos.z - data->bodyPos.z;
    }
    data->bodyPos = actor->world.pos;
    middle.x = (data->bodyEnds[0].x + data->bodyEnds[1].x) * 0.5f;
    middle.y = (data->bodyEnds[0].y + data->bodyEnds[1].y) * 0.5f;
    middle.z = (data->bodyEnds[0].z + data->bodyEnds[1].z) * 0.5f;
    if (Camera_CanSee(play, &middle, MAX(data->dimHeight, 60) + 40.0f, 3000.0f)) {
        return false;
    }
    data->bodyFrame = MAX(play->gameplayFrames, 1);
    return true;
}

// The two joints that are furthest apart, more or less. That is what can be shot.
static void FindBodyEnds(PlayState* play, Actor* actor, NpcData* data) {
    s32 from = 0;
    s32 end;
    s32 i;

    for (end = 0; end < 2; end++) {
        f32 furthest = -1.0f;
        s32 found = from;

        for (i = 0; i < sLimbCount; i++) {
            f32 distSq = SQ(sLimbMtx[i].xw - sLimbMtx[from].xw) + SQ(sLimbMtx[i].yw - sLimbMtx[from].yw) +
                         SQ(sLimbMtx[i].zw - sLimbMtx[from].zw);

            if ((distSq > furthest) && IsAttached(data, i)) {
                furthest = distSq;
                found = i;
            }
        }
        from = found;
        data->bodyEnds[end].x = sLimbMtx[found].xw;
        data->bodyEnds[end].y = sLimbMtx[found].yw;
        data->bodyEnds[end].z = sLimbMtx[found].zw;
    }
    data->bodyPos = actor->world.pos;
    data->bodyFrame = MAX(play->gameplayFrames, 1);
}

#define CUT_STAND_FRAMES 7

// Draws them the way they stood when the blade came down, and lets flesh.c divide that. It never gets to the screen.
static s32 MakeCut(PlayState* play, Actor* actor, NpcData* data) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* start = gfxCtx->polyOpa.p;
    Gfx* startXlu = gfxCtx->polyXlu.p;
    Vec3f focus = actor->focus.pos;
    Vec3f head;
    s32 headLimb;
    s32 isDone;

    sData = data;
    sActor = actor;
    sIsPending = false;
    sIsKnown = sIsForced = ReadSkeleton(play, data) && data->isSkeletonKnown;
    sLimp = 0.0f;
    sCallCount = 0;
    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y + (data->cutYOffset * actor->scale.y),
                                 actor->world.pos.z, &data->cutRot);
    Matrix_Scale(actor->scale.x, actor->scale.y, actor->scale.z, MTXMODE_APPLY);
    GetBodyUp(actor, &sBodyUp);
    sGfxCtx = gfxCtx;
    LimbSkip_Begin();
    sPass = LIMB_PASS_BODY;
    DrawWithOwnModel(actor, play, data->originalDraw);
    sPass = LIMB_PASS_NONE;
    Matrix_Pop();
    actor->focus.pos = focus;

    head = actor->world.pos;
    head.y += data->dimHeight * 0.75f;
    headLimb = sIsKnown ? FindHead(actor, data) : -1;
    if (headLimb > 0) {
        head.x = sLimbMtx[headLimb].xw;
        head.y = sLimbMtx[headLimb].yw;
        head.z = sLimbMtx[headLimb].zw;
    }
    isDone = Flesh_Cut(actor, data, start, gfxCtx->polyOpa.p, &actor->world.pos, &head);
    gfxCtx->polyOpa.p = start;
    gfxCtx->polyXlu.p = startXlu;
    return isDone;
}

static s32 StartCut(PlayState* play, Actor* actor, NpcData* data) {
    data->cutRot = actor->shape.rot;
    data->cutYOffset = actor->shape.yOffset;
    if (!MakeCut(play, actor, data)) {
        return false;
    }
    data->isCut = true;
    data->cutTimer = 0;
    data->cutAngle[0] = data->cutAngle[1] = 0;
    data->cutSpeed[0] = data->cutSpeed[1] = 0;
    data->cutFall[0] = data->cutFall[1] = 0.0f;
    data->cutHasLanded[0] = data->cutHasLanded[1] = false;
    actor->flags |= ACTOR_FLAG_DRAW_CULLING_DISABLED;
    actor->shape.shadowDraw = NULL;
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
    return true;
}

static void DrawCut(PlayState* play, Actor* actor, NpcData* data) {
    if (!Flesh_HasCut(actor)) {
        // Someone who was already lying here, or there were too many
        Vec3f pos[2];

        pos[0] = data->cutPos[0];
        pos[1] = data->cutPos[1];
        if (!MakeCut(play, actor, data)) {
            data->isEaten = true;
            return;
        }
        data->cutPos[0] = pos[0];
        data->cutPos[1] = pos[1];
    }
    Flesh_DrawHalves(play, actor, data);
}

// Moves both halves. Returns false if this body isn't cut like that.
s32 Dismember_UpdateCut(PlayState* play, Actor* actor, NpcData* data) {
    f32 height = CLAMP(data->dimHeight, 20, 90);
    s32 side;

    if (!data->isCut) {
        if (data->severRequest != SEVER_CLEAVE) {
            return false;
        }
        if (data->timer > 4) {
            data->severRequest = SEVER_NONE; // Nobody saw it
            return false;
        }
        actor->speed = 0.0f;
        return true;
    }
    if (data->isEaten) {
        return true;
    }
    if (data->cutTimer < 250) {
        data->cutTimer++;
    }
    actor->speed = 0.0f;
    if (data->canBleed && (data->cutTimer < 26)) {
        // Out of the whole length of the cut
        Vec3f pos = data->cutPos[0];
        f32 at = Rand_ZeroOne();

        pos.y += height * at * Math_CosS(data->cutAngle[0]);
        Blood_SpawnDroplets(play, &pos, 4, 2.0f, 4.0f);
        if ((data->cutTimer % 3) == 1) {
            Splatter_Jet(&pos, data->cutYaw + ((Rand_ZeroOne() < 0.5f) ? 0 : 0x8000), 5, 8.0f, 6.0f, 8.0f);
        }
        if (data->cutTimer == CUT_STAND_FRAMES) {
            Splatter_Spray(&pos, 26, 7.0f, 9.0f, 9.0f);
            Splatter_ChunksOf(actor, &pos, 5, 5.0f);
            Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
        }
    }

    for (side = 0; side < 2; side++) {
        s16 yaw = data->cutYaw + ((side == 0) ? 0x4000 : -0x4000);
        Vec3f* pos = &data->cutPos[side];
        Vec3f above = *pos;
        CollisionPoly* poly;
        f32 floorY;
        f32 lean;

        if (data->cutTimer < CUT_STAND_FRAMES) {
            continue;
        }
        if (data->cutAngle[side] < 0x4000) {
            // Not both at the same speed
            data->cutSpeed[side] += 0x20 + (side * 0xC) + (s16)(Math_SinS(data->cutAngle[side]) * 0x180);
            data->cutAngle[side] = CLAMP(data->cutAngle[side] + data->cutSpeed[side], 0, 0x4000);
            if (!data->cutHasLanded[side]) {
                pos->x += Math_SinS(yaw) * 0.7f;
                pos->z += Math_CosS(yaw) * 0.7f;
            }
            if (data->cutAngle[side] >= 0x4000) {
                Vec3f middle = *pos;

                middle.x += Math_SinS(yaw) * height * 0.5f;
                middle.y += 5.0f;
                middle.z += Math_CosS(yaw) * height * 0.5f;
                Actor_PlaySfx(actor, data->cutHasLanded[side] ? NA_SE_PL_BODY_HIT : NA_SE_EV_HUMAN_BOUND);
                if (!data->cutHasLanded[side]) {
                    data->cutHasLanded[side] = true;
                    data->cutAngle[side] = 0x3FFF;
                    data->cutSpeed[side] = -0x2C0;
                    if (data->canBleed && (data->charred < 0.5f)) {
                        Blood_SpawnDroplets(play, &middle, 7, 3.0f, 4.0f);
                        Splatter_Spray(&middle, 9, 7.0f, 5.0f, 8.0f);
                        Splatter_Pool(play, &middle, 34.0f);
                    }
                }
            }
        }

        above.x += Math_SinS(yaw) * 8.0f;
        above.y += 25.0f;
        above.z += Math_CosS(yaw) * 8.0f;
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
        if (floorY <= BGCHECK_Y_MIN) {
            floorY = actor->world.pos.y;
        }
        lean = CLAMP(data->cutAngle[side] / (f32)0x1400, 0.0f, 1.0f);
        floorY += Flesh_GetLift(actor, side, data->cutAngle[side]) * lean;
        if (pos->y > (floorY + 1.0f)) {
            data->cutFall[side] += 1.5f;
            pos->y = MAX(pos->y - data->cutFall[side], floorY);
        } else {
            pos->y = floorY;
            data->cutFall[side] = 0.0f;
        }
        // This is where they can be shot.
        data->bodyEnds[side] = *pos;
        lean = height * 0.8f;
        data->bodyEnds[side].x += Math_SinS(yaw) * Math_SinS(data->cutAngle[side]) * lean;
        data->bodyEnds[side].y += Math_CosS(data->cutAngle[side]) * lean;
        data->bodyEnds[side].z += Math_CosS(yaw) * Math_SinS(data->cutAngle[side]) * lean;
        data->bodyPos = actor->world.pos;
        data->bodyFrame = MAX(play->gameplayFrames, 1);
    }
    if (data->cutHasLanded[0] && data->cutHasLanded[1] && !data->hasPool) {
        data->hasPool = data->hasLanded = true;
        if (data->canBleed && (data->charred < 0.5f)) {
            Vec3f pos = actor->world.pos;

            Splatter_Pool(play, &pos, 44.0f);
        }
    }
    return true;
}

// Draws one piece, or the body without them. What was shrunk to nothing isn't sent to the renderer.
static void DrawPass(PlayState* play, Actor* actor, NpcData* data, LimbPass pass) {
    Gfx* start = play->state.gfxCtx->polyOpa.p;
    u32 isHidden[2] = { 0, 0 };
    s32 hasHidden = false;
    s32 i;

    sGfxCtx = play->state.gfxCtx;
    LimbSkip_Begin();
    sPass = pass;
    DrawWithOwnModel(actor, play, data->originalDraw);
    sPass = LIMB_PASS_NONE;
    if (!sIsKnown || (data->pieceCount == 0)) {
        return;
    }
    for (i = 0; i < sLimbCount; i++) {
        if ((pass == LIMB_PASS_PIECE) ? !IsInPiece(i) : !IsAttached(data, i)) {
            isHidden[i / 32] |= 1U << (i % 32);
            hasHidden = true;
        }
    }
    if (hasHidden) {
        LimbSkip_Finish(play, start, play->state.gfxCtx->polyOpa.p, isHidden);
    }
}

static void DrawBodyStumps(PlayState* play, Actor* actor, NpcData* data) {
    s32 i;

    for (i = 0; i < data->pieceCount; i++) {
        SeveredPiece* piece = &data->pieces[i];
        Vec3f pos;
        Vec3f dir;
        f32 length;

        if ((piece->limb >= sLimbCount) || (piece->limb >= sCallCount) || !IsAttached(data, sParent[piece->limb])) {
            continue;
        }
        pos.x = sLimbMtx[piece->limb].xw;
        pos.y = sLimbMtx[piece->limb].yw;
        pos.z = sLimbMtx[piece->limb].zw;
        GetLimbDir(piece->limb, piece->isHead, &dir, &length);
        Flesh_DrawStump(play, actor, &pos, &dir, piece->radius, i);
    }
}

static void DrawPieceStump(PlayState* play, Actor* actor, SeveredPiece* piece) {
    BodyTurn turn;
    Vec3f dir = piece->dir;

    turn.yaw = piece->yaw;
    turn.spin = piece->spin;
    turn.twist = piece->twist;
    BodyTurn_Apply(&turn, &dir);
    dir.x = -dir.x;
    dir.y = -dir.y;
    dir.z = -dir.z;
    Flesh_DrawStump(play, actor, &piece->pos, &dir, piece->radius, MAX_PIECES + (piece - sData->pieces));
}

static f32 Along(const Vec3f* a, f32 x, f32 y, f32 z) {
    return (a->x * x) + (a->y * y) + (a->z * z);
}

// A direction as seen from the chest, or the other way around
static void TurnToLimb(MtxF* mtx, Vec3f* dir) {
    f32 scaleSq = MAX(SQ(mtx->xx) + SQ(mtx->yx) + SQ(mtx->zx), 0.0000001f);
    Vec3f result;

    result.x = Along(dir, mtx->xx, mtx->yx, mtx->zx) / scaleSq;
    result.y = Along(dir, mtx->xy, mtx->yy, mtx->zy) / scaleSq;
    result.z = Along(dir, mtx->xz, mtx->yz, mtx->zz) / scaleSq;
    *dir = result;
}

static void TurnFromLimb(MtxF* mtx, Vec3f* dir) {
    Vec3f result;

    result.x = Along(dir, mtx->xx, mtx->xy, mtx->xz);
    result.y = Along(dir, mtx->yx, mtx->yy, mtx->yz);
    result.z = Along(dir, mtx->zx, mtx->zy, mtx->zz);
    *dir = result;
}

// What is left of a chest that something came out of
static void DrawHole(PlayState* play, Actor* actor, NpcData* data) {
    s32 limb = MAX(data->swellLimb - 1, 0);
    f32 size = CLAMP(data->dimHeight / 62.0f, 0.5f, 1.4f);
    MtxF* mtx = &sLimbMtx[limb];
    Vec3f pos;
    Vec3f dir;
    Vec3f up;

    if ((limb >= sLimbCount) || (limb >= sCallCount) || !IsAttached(data, limb)) {
        return;
    }
    if (data->holeState == HOLE_REQUESTED) {
        f32 depth = CLAMP(data->dimRadius * 0.36f, 4.0f, 10.0f);

        data->holeState = HOLE_OPEN;
        data->holeDir.x = Math_SinS(data->holeYaw);
        data->holeDir.y = 0.0f;
        data->holeDir.z = Math_CosS(data->holeYaw);
        data->holeUp.x = data->holeUp.z = 0.0f;
        data->holeUp.y = 1.0f;
        data->holePos.x = data->holeDir.x * depth;
        data->holePos.y = data->dimHeight * 0.1f;
        data->holePos.z = data->holeDir.z * depth;
        TurnToLimb(mtx, &data->holePos);
        TurnToLimb(mtx, &data->holeDir);
        TurnToLimb(mtx, &data->holeUp);
    }
    pos = data->holePos;
    dir = data->holeDir;
    up = data->holeUp;
    TurnFromLimb(mtx, &pos);
    TurnFromLimb(mtx, &dir);
    TurnFromLimb(mtx, &up);
    pos.x += mtx->xw;
    pos.y += mtx->yw;
    pos.z += mtx->zw;
    Flesh_DrawStump(play, actor, &pos, &dir, 7.0f * size, MAX_PIECES * 2);
    if (Flesh_GetType(actor) == FLESH_MEAT) {
        Sprout_DrawRibs(play, &pos, &dir, &up, size);
    }
}

void Dismember_Draw(Actor* actor, PlayState* play, NpcData* data) {
    MtxF actorMtx;
    u32 drawn = 0;
    s32 isDying = data->state == NPC_STATE_DYING;
    s32 isGripped = sGrip.actor == actor;
    s32 isUnseen;
    s32 hasBody;
    Gfx* xluStart;
    s32 slot = 0;
    s32 i;

    if (data->originalDraw == NULL) {
        return; // Nobody this mod has taken over
    }
    sPose = GunExec_GetPose(actor, &slot);
    sRoles = &sAllRoles[slot];
    if (sPose != NULL) {
        GetPoseBody(actor);
    }
    sHasSwell = Sprout_GetSwell(actor, &sSwell);
    if (!isGripped && (sPose == NULL) && !sHasSwell && (data->pieceCount == 0) && (data->severRequest == SEVER_NONE) && !isDying &&
        (data->state != NPC_STATE_EXECUTED)) { // The sword has to find the head.
        if (!data->isEaten) {
            data->originalDraw(actor, play);
        }
        return;
    }

    if (data->isCut && (data->severRequest == SEVER_ALL)) {
        // Blown up after that. The pieces come from where they stood.
        data->isCut = false;
        actor->shape.rot = data->cutRot;
        actor->shape.yOffset = data->cutYOffset;
        Flesh_ForgetCut(actor);
    }

    if (data->lastPieceFrame != play->gameplayFrames) {
        data->lastPieceFrame = play->gameplayFrames;
        for (i = 0; i < data->pieceCount; i++) {
            UpdatePiece(play, actor, data, &data->pieces[i]);
        }
    }

    for (i = 0; i < data->pieceCount; i++) {
        if (IsPieceVisible(play, data, &data->pieces[i])) {
            drawn |= 1 << i;
        }
    }
    hasBody = !data->isEaten && !data->isCut && !CanSkipBody(play, actor, data);
    // There's nothing left of them, but in another game some of it still lies around. It comes off a body that nobody sees.
    isUnseen = data->isEaten && !data->isCut && ((data->lieSever[0] | data->lieSever[1]) != 0);
    hasBody |= isUnseen;
    if (hasBody && !isUnseen) {
        drawn |= 0x80000000;
    }
    // The port draws extra frames in between by comparing with the previous one. The pieces and the body all look like the
    // same NPC to it, so when one appears or goes, it would mix them up and show limbs where there are none.
    if ((data->pieceCount > 0) && (drawn != data->drawnPieces)) {
        actor_set_interpolation_skipped(actor);
    }
    data->drawnPieces = drawn;
    if (data->isCut && !data->isEaten) {
        Matrix_Push();
        DrawCut(play, actor, data);
        Matrix_Pop();
    }
    if ((drawn == 0) && !isUnseen) {
        data->severRequest = SEVER_NONE;
        return;
    }

    Matrix_Get(&actorMtx);
    sData = data;
    sActor = actor;
    sIsPending = false;
    sIsKnown = ReadSkeleton(play, data) && data->isSkeletonKnown;

    sIsForced = sIsKnown;
    for (i = 0; i < data->pieceCount; i++) {
        SeveredPiece* piece = &data->pieces[i];

        if (!(drawn & (1 << i))) {
            continue;
        }

        Matrix_Push();
        Matrix_Translate(piece->pos.x, piece->pos.y, piece->pos.z, MTXMODE_NEW);
        Matrix_Scale(SHRUNK, SHRUNK, SHRUNK, MTXMODE_APPLY);
        Matrix_Get(&sShrunkMtx);
        Matrix_Translate(piece->pos.x, piece->pos.y, piece->pos.z, MTXMODE_NEW);
        Matrix_RotateYS(piece->yaw, MTXMODE_APPLY);
        Matrix_RotateXS(piece->spin, MTXMODE_APPLY);
        Matrix_RotateYS(piece->twist - piece->yaw, MTXMODE_APPLY);
        Matrix_Mult(&piece->mtx, MTXMODE_APPLY);
        Matrix_Get(&sPieceMtx);

        Matrix_Put(&actorMtx);
        if (piece->isHalf) {
            sLimp = piece->limp * piece->limp * (3.0f - (2.0f * piece->limp));
            sBodyFloorY = piece->pos.y - CLAMP(data->dimRadius * 0.3f, 4.0f, 14.0f);
            sBodyUp.x = Math_SinS(piece->yaw);
            sBodyUp.y = 0.0f;
            sBodyUp.z = Math_CosS(piece->yaw);
        }
        sPieceIndex = i;
        sCallCount = 0;
        DrawPass(play, actor, data, LIMB_PASS_PIECE);
        if (sIsKnown) {
            DrawPieceStump(play, actor, piece);
        }
        Matrix_Pop();
    }

    if (!hasBody) {
        sHasSwell = false;
        data->severRequest = SEVER_NONE;
        Matrix_Put(&actorMtx);
        return;
    }

    // The body comes last, because draw functions also store positions that the game uses later.
    sIsForced = sIsKnown && (isDying || isGripped || (sPose != NULL));
    sGripFrame = play->gameplayFrames;
    sLimp = data->limp * data->limp * (3.0f - (2.0f * data->limp));
    sBodyFloorY = actor->world.pos.y;
    if (sIsForced) {
        GetBodyUp(actor, &sBodyUp);
    }
    Matrix_Put(&actorMtx);
    sIsPending = false;
    sCallCount = 0;
    sBodyStart = play->state.gfxCtx->polyOpa.p;
    xluStart = play->state.gfxCtx->polyXlu.p;
    DrawPass(play, actor, data, LIMB_PASS_BODY);
    sBodyEnd = play->state.gfxCtx->polyOpa.p;
    if (sIsKnown) {
        DrawBodyStumps(play, actor, data);
        if (isDying && (data->holeState != HOLE_NONE)) {
            DrawHole(play, actor, data);
        }
    }
    data->isSkeletonKnown = (sLimbCount > 0) && (sLimbCount == sCallCount);
    if (sHasSwell && data->isSkeletonKnown && (data->swellLimb == 0)) {
        s32 chest = FindHead(actor, data);

        chest = (chest > 0) ? sParent[chest] : 0;
        while ((chest > 0) && !sHasShape[chest]) {
            chest = sParent[chest];
        }
        data->swellLimb = MAX(chest, 0) + 1;
    }
    if (sHasSwell && sIsKnown && (data->swellLimb > 0) && (data->swellLimb <= sCallCount)) {
        MtxF* mtx = &sLimbMtx[data->swellLimb - 1];
        f32 size = CLAMP(data->dimHeight / 62.0f, 0.5f, 1.5f);
        Vec3f pos;

        // Low, below the arms, and half inside
        pos.x = mtx->xw - (Math_SinS(sSwell.yaw) * 1.0f * size);
        pos.y = mtx->yw - (1.0f * size);
        pos.z = mtx->zw - (Math_CosS(sSwell.yaw) * 1.0f * size);
        Sprout_DrawBelly(play, actor, &pos, &sSwell, size * 0.86f);
    }
    sHasSwell = false;
    if (isGripped && !sGrip.isFound && data->isSkeletonKnown) {
        FindGrip(actor, data);
    }
    if ((sPose != NULL) && !sRoles->isFound && data->isSkeletonKnown && (sLimbCount <= MAX_LIMBS)) {
        FindRoles(actor, data);
    }
    if (!isDying && data->isSkeletonKnown) {
        // For headshots. The joint is the neck, so the middle of the head is a bit further up.
        s32 neck = FindHead(actor, data);

        data->headFrame = 0;
        if (neck > 0) {
            GetBodyUp(actor, &sBodyUp);
            data->headFrame = MAX(play->gameplayFrames, 1);
            data->headPos.x = sLimbMtx[neck].xw + (sBodyUp.x * data->dimHeight * 0.13f);
            data->headPos.y = sLimbMtx[neck].yw + (sBodyUp.y * data->dimHeight * 0.13f);
            data->headPos.z = sLimbMtx[neck].zw + (sBodyUp.z * data->dimHeight * 0.13f);
        }
    }
    if (isDying && data->isSkeletonKnown && (data->headLimb == 0)) {
        s32 head = FindHead(actor, data);

        for (i = 0; i < data->pieceCount; i++) {
            if (data->pieces[i].isHead || data->pieces[i].isGone) {
                head = -1;
            }
        }
        data->headLimb = (head > 0) ? head : NO_PARENT;
    }

    if (isDying && data->isSkeletonKnown) {
        FindBodyEnds(play, actor, data);
    }

    for (i = 0; i < data->pieceCount; i++) {
        s32 limb = data->pieces[i].limb;

        if (limb < sCallCount) {
            data->pieces[i].stumpPos.x = sLimbMtx[limb].xw;
            data->pieces[i].stumpPos.y = sLimbMtx[limb].yw;
            data->pieces[i].stumpPos.z = sLimbMtx[limb].zw;
        }
    }

    if ((data->severRequest == SEVER_CLEAVE) && !StartCut(play, actor, data)) {
        data->severRequest = SEVER_HALF; // Too odd to do it with
    }
    if ((data->severRequest != SEVER_NONE) && (data->severRequest != SEVER_CLEAVE)) {
        Link_SeedSever(data);
        Sever(play, actor, data);
        Link_EndSever();
        data->severRequest = SEVER_NONE;
    }
    if ((data->lieSever[0] | data->lieSever[1]) != 0) {
        SeverMissing(play, actor, data);
    }
    if (isUnseen) {
        play->state.gfxCtx->polyOpa.p = sBodyStart;
        play->state.gfxCtx->polyXlu.p = xluStart;
    }
}
