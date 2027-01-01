#include "flesh.h"
#include "recompconfig.h"

// A horizontal sword slash takes a Bomber's head off.
//
// The Bomber's own draw function is called twice: once with the head hidden, and once with everything except the head
// hidden and the whole model moved to where the head has flown. That keeps the right face, bandana and textures.

#define BOMBER_HEAD_LIMB 0x11
#define BOMBER_LIMB_COUNT 0x14
#define BODY_FALL_START 10
#define BLEED_FRAMES 36
#define BODY_REMOVE_FRAME 100
#define NECK_RADIUS 4.2f

typedef enum {
    PASS_NONE,
    PASS_BODY,
    PASS_HEAD,
} DrawPass;

RECOMP_IMPORT("*", void actor_set_interpolation_skipped(Actor* actor));

static DrawPass sPass = PASS_NONE;
static u8 sIsHeadLimb[BOMBER_LIMB_COUNT + 1]; // Indexed like OverrideLimbDraw, where the root limb is 1
static Vec3f sDrawnNeckPos;
static s32 sHookLimbIndex;
static Gfx** sHookDList;

s32 Decapitate_IsBomber(Actor* actor) {
    return (actor->id == ACTOR_EN_BOMBERS) || (actor->id == ACTOR_EN_BOMBERS2) || (actor->id == ACTOR_EN_BOMJIMA) ||
           (actor->id == ACTOR_EN_BOMJIMB);
}

s32 Decapitate_ShouldTrigger(Player* player, Actor* actor, Collider* attack) {
    if (!Decapitate_IsBomber(actor) ||
        ((attack != &player->meleeWeaponQuads[0].base) && (attack != &player->meleeWeaponQuads[1].base))) {
        return false;
    }

    switch (player->meleeWeaponAnimation) {
        case PLAYER_MWA_RIGHT_SLASH_1H:
        case PLAYER_MWA_RIGHT_SLASH_2H:
        case PLAYER_MWA_RIGHT_COMBO_1H:
        case PLAYER_MWA_RIGHT_COMBO_2H:
            return true;
        default:
            return false;
    }
}

static void OnOverrideLimbDraw(s32 limbIndex, Gfx** dList, Vec3f* pos) {
    if (sPass == PASS_NONE) {
        return;
    }
    sHookLimbIndex = limbIndex;
    sHookDList = dList;
    if ((sPass == PASS_BODY) && (limbIndex == BOMBER_HEAD_LIMB)) {
        // The current matrix is still the parent limb's, so this is the joint between the head and the body.
        Matrix_MultVec3f(pos, &sDrawnNeckPos);
    }
}

static void OnOverrideLimbDrawReturn(void) {
    if ((sPass == PASS_NONE) || (sHookLimbIndex > BOMBER_LIMB_COUNT)) {
        return;
    }
    if (sIsHeadLimb[sHookLimbIndex] != (sPass == PASS_HEAD)) {
        *sHookDList = NULL;
    }
}

#define HOOK_BOMBER_LIMBS(name)                                                                               \
    RECOMP_HOOK(#name "_OverrideLimbDraw")                                                                    \
    void Decapitate_##name##Limb(PlayState* play, s32 limbIndex, Gfx** dList, Vec3f* pos) {                   \
        OnOverrideLimbDraw(limbIndex, dList, pos);                                                            \
    }                                                                                                         \
    RECOMP_HOOK_RETURN(#name "_OverrideLimbDraw") void Decapitate_##name##LimbReturn(void) {                  \
        OnOverrideLimbDrawReturn();                                                                           \
    }

HOOK_BOMBER_LIMBS(EnBombers)
HOOK_BOMBER_LIMBS(EnBombers2)
HOOK_BOMBER_LIMBS(EnBomjima)
HOOK_BOMBER_LIMBS(EnBomjimb)

// Marks a limb, everything attached to it and, for limbs below the head, its siblings.
static void MarkHeadLimbs(void** skeleton, s32 index, s32 includeSiblings) {
    while (index < BOMBER_LIMB_COUNT) {
        StandardLimb* limb = Lib_SegmentedToVirtual(skeleton[index]);

        sIsHeadLimb[index + 1] = true;
        if (limb->child != LIMB_DONE) {
            MarkHeadLimbs(skeleton, limb->child, true);
        }
        if (!includeSiblings) {
            break;
        }
        index = limb->sibling;
    }
}

// Turns the second point into the direction to it.
static void GetDir(const Vec3f* from, Vec3f* to) {
    f32 length;

    to->x -= from->x;
    to->y -= from->y;
    to->z -= from->z;
    length = MAX(sqrtf(SQ(to->x) + SQ(to->y) + SQ(to->z)), 0.000001f);
    to->x /= length;
    to->y /= length;
    to->z /= length;
}

static void DecapitatedBomber_Draw(Actor* thisx, PlayState* play) {
    NpcData* data = GetNpcData(thisx);
    SkelAnime* skelAnime = (SkelAnime*)(thisx + 1); // Directly follows the actor in all four Bomber types
    static const Vec3f sUp = { 0.0f, 1.0f, 0.0f };
    static const Vec3f sZero = { 0.0f, 0.0f, 0.0f };
    MtxF actorMtx;
    Vec3f from;
    Vec3f dir;
    Vec3f pos;
    s32 hasBody;
    s32 hasHead;
    u32 drawn;
    s32 i;

    // Leave out what isn't on the screen, once nothing depends on it anymore.
    pos = thisx->world.pos;
    hasBody = !data->headReady ||
              (!data->isEaten && ((data->timer < BLEED_FRAMES) || Grab_IsVictim(thisx) || Camera_CanSee(play, &pos, 100.0f, 3000.0f)));
    pos.x = data->severedNeckPos.x + data->headOffset.x;
    pos.y = data->severedNeckPos.y + data->headOffset.y;
    pos.z = data->severedNeckPos.z + data->headOffset.z;
    hasHead = !data->headReady || (!data->isHeadGone && Camera_CanSee(play, &pos, 60.0f, 3000.0f));
    drawn = (hasBody ? 1 : 0) | (hasHead ? 2 : 0);
    if (data->headReady && (drawn != data->drawnPieces)) {
        actor_set_interpolation_skipped(thisx); // See Dismember_Draw.
    }
    data->drawnPieces = drawn;
    if (drawn == 0) {
        return;
    }

    for (i = 0; i <= BOMBER_LIMB_COUNT; i++) {
        sIsHeadLimb[i] = false;
    }
    MarkHeadLimbs(skelAnime->skeleton, BOMBER_HEAD_LIMB - 1, false);

    Matrix_Get(&actorMtx);
    if (hasBody) {
        sPass = PASS_BODY;
        data->bomberDraw(thisx, play);
        data->neckPos = sDrawnNeckPos;
        sPass = PASS_NONE;
        Matrix_Put(&actorMtx);
        Matrix_MultVec3f((Vec3f*)&sZero, &from);
        Matrix_MultVec3f((Vec3f*)&sUp, &dir);
        GetDir(&from, &dir);
        Flesh_DrawStump(play, thisx, &sDrawnNeckPos, &dir, NECK_RADIUS, (MAX_PIECES * 2) + 1);
    }

    if (!data->headReady) {
        data->headReady = true;
        data->severedMtx = actorMtx;
        data->severedNeckPos = sDrawnNeckPos;
    }

    if (!hasHead) {
        Matrix_Put(&actorMtx);
        return;
    }

    // Spin the severed model around its neck, then move it along with the head.
    Matrix_Push();
    Matrix_Translate(data->severedNeckPos.x + data->headOffset.x, data->severedNeckPos.y + data->headOffset.y,
                     data->severedNeckPos.z + data->headOffset.z, MTXMODE_NEW);
    Matrix_RotateYS(data->headYaw, MTXMODE_APPLY);
    Matrix_RotateXS(data->headSpin, MTXMODE_APPLY);
    Matrix_RotateYS(data->headTwist - data->headYaw, MTXMODE_APPLY);
    Matrix_Translate(-data->severedNeckPos.x, -data->severedNeckPos.y, -data->severedNeckPos.z, MTXMODE_APPLY);
    Matrix_Mult(&data->severedMtx, MTXMODE_APPLY);
    Matrix_MultVec3f((Vec3f*)&sUp, &from); // The other way around: the wound is on the bottom.
    Matrix_MultVec3f((Vec3f*)&sZero, &dir);
    GetDir(&from, &dir);
    sPass = PASS_HEAD;
    DrawWithOwnModel(thisx, play, data->bomberDraw);
    sPass = PASS_NONE;
    pos.x = data->severedNeckPos.x + data->headOffset.x;
    pos.y = data->severedNeckPos.y + data->headOffset.y;
    pos.z = data->severedNeckPos.z + data->headOffset.z;
    Flesh_DrawStump(play, thisx, &pos, &dir, NECK_RADIUS, (MAX_PIECES * 2) + 2);
    Matrix_Pop();
}

static void UpdateHead(PlayState* play, Actor* actor, NpcData* data) {
    CollisionPoly* poly;
    f32 floorY;
    Vec3f prev;
    Vec3f pos;

    if (data->headSpinSpeed == 0) {
        return;
    }

    prev.x = data->severedNeckPos.x + data->headOffset.x;
    prev.y = data->severedNeckPos.y + data->headOffset.y + 20.0f;
    prev.z = data->severedNeckPos.z + data->headOffset.z;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &prev);
    floorY += 5.0f;
    prev.y -= 20.0f;

    data->headVelocity.y -= 1.0f;
    data->headOffset.x += data->headVelocity.x;
    data->headOffset.y += data->headVelocity.y;
    data->headOffset.z += data->headVelocity.z;
    data->headSpin += data->headSpinSpeed;

    pos.x = data->severedNeckPos.x + data->headOffset.x;
    pos.y = data->severedNeckPos.y + data->headOffset.y;
    pos.z = data->severedNeckPos.z + data->headOffset.z;
    if (Feral_BounceOffWalls(play, &prev, &pos, &data->headVelocity)) {
        data->headOffset.x = pos.x - data->severedNeckPos.x;
        data->headOffset.y = pos.y - data->severedNeckPos.y;
        data->headOffset.z = pos.z - data->severedNeckPos.z;
    }

    if (pos.y < (actor->world.pos.y - FALL_AWAY)) {
        data->isHeadGone = true; // There is no ground here.
        data->headSpinSpeed = 0;
        return;
    }
    if ((pos.y <= floorY) && (data->headVelocity.y < 0.0f)) {
        data->headOffset.y = floorY - data->severedNeckPos.y;
        pos.y = floorY;
        Blood_SpawnDroplets(play, &pos, 4, 2.0f, 4.0f);

        if (data->headVelocity.y > -2.5f) {
            data->headSpinSpeed = 0;
            return;
        }
        data->headVelocity.x *= data->headIsKicked ? 0.78f : 0.6f;
        data->headVelocity.y *= data->headIsKicked ? -0.55f : -0.45f;
        data->headVelocity.z *= data->headIsKicked ? 0.78f : 0.6f;
        data->headSpinSpeed /= 2;
    } else if ((data->timer % 2) == 0) {
        Blood_SpawnDroplets(play, &pos, 1, 1.0f, 1.0f);
    }
}

static void DecapitatedBomber_Update(Actor* thisx, PlayState* play) {
    NpcData* data = GetNpcData(thisx);

    data->timer++;

    if (data->timer >= BODY_REMOVE_FRAME) {
        if (Respawn_BodiesVanish()) {
            DefeatNpc(play, GET_PLAYER(play), thisx);
            return;
        }
        data->timer = BODY_REMOVE_FRAME;
    }

    if (data->timer >= BODY_FALL_START) {
        // Fall onto the back, raised a little so the body doesn't sink into the floor.
        Math_ScaledStepToS(&thisx->shape.rot.x, -0x4000, 0x600);
        Math_StepToF(&thisx->shape.yOffset, 500.0f, 50.0f);
    }
    Corpse_UpdateBomber(play, thisx, data);

    if (data->headReady) {
        UpdateHead(play, thisx, data);
        if ((data->timer < BLEED_FRAMES) && ((data->timer % 2) == 0)) {
            f32 strength = 1.0f - ((f32)data->timer / BLEED_FRAMES);

            Blood_SpawnDroplets(play, &data->neckPos, 3, 1.5f, 3.0f + (7.0f * strength));
        }
    }
}

void Decapitate_TakeOver(Actor* actor) {
    // The head can be somewhere else than the body, so keep drawing them when the body is out of the picture.
    actor->flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_DRAW_CULLING_DISABLED;
    actor->draw = DecapitatedBomber_Draw;
    actor->update = DecapitatedBomber_Update;
}

void Decapitate_Start(PlayState* play, Player* player, Actor* actor) {
    NpcData* data = GetNpcData(actor);
    s16 yaw = actor->yawTowardsPlayer + 0x8000 + 0x1800; // Away from the player and a bit to the side

    DetachNpcFromPlayer(player, actor);
    FreezeFrames_OnKill(play, actor);
    Respawn_OnDeath(play, actor);

    data->timer = 0;
    data->bomberDraw = actor->draw;
    data->headYaw = yaw;
    data->headSpinSpeed = 0x1400;
    data->headVelocity.x = Math_SinS(yaw) * 3.5f;
    data->headVelocity.y = 9.0f;
    data->headVelocity.z = Math_CosS(yaw) * 3.5f;

    Decapitate_TakeOver(actor);
    Splatter_Pool(play, &actor->world.pos, 45.0f);
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
}
