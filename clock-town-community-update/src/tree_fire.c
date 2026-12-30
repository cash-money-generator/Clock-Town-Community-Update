#include "base.h"
#include "link.h"

#include "overlays/actors/ovl_En_Wood02/z_en_wood02.h"

// A fire arrow sets a tree on fire. The flames climb up, the leaves burn away, and a black, bare tree is left until the three
// days start over.

#define ARROW_TYPE_FIRE 3 // See z_en_arrow.h, which can't be included here
#define MAX_FIRES 12
#define MAX_BURNT 32
#define FLAMES 14
#define LEAVES_TIME 170 // When they are gone
#define FIRE_TIME 290   // When there's nothing left to burn
#define TREE_BODY_DL ((Gfx*)0x06000680) // gTreeBodyDL in object_tree

typedef struct {
    Actor* actor; // NULL if it's empty
    ActorFunc draw;
    Vec3f home;
    s16 time;
    f32 fire;    // 0 to 1
    f32 charred; // 0 to 1
    s32 hasLeaves;
    s32 isThere;
    LightNode* light;
    LightInfo lightInfo;
} TreeFire;

// Areas are loaded again as they were, so remember which ones burnt.
typedef struct {
    s16 scene; // -1 if it's empty
    s16 id;
    u32 time;
    Vec3f home;
    u8 known; // See link.h
} BurntTree;

static TreeFire sFires[MAX_FIRES];
static BurntTree sBurnt[MAX_BURNT];
static s32 sNextBurnt;
static s32 sIsReady;

static f32 RandRange(f32 min, f32 max) {
    return min + (Rand_ZeroOne() * (max - min));
}

static TreeFire* GetFire(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_FIRES; i++) {
        if (sFires[i].actor == actor) {
            return &sFires[i];
        }
    }
    return NULL;
}

s32 TreeFire_HasLeaves(Actor* actor) {
    TreeFire* fire = GetFire(actor);

    return (fire == NULL) || fire->hasLeaves;
}

// Somewhere on the tree, from 0 at the ground to 1 at the top. It may have fallen over.
static void GetTreePos(Actor* actor, f32 up, Vec3f* pos) {
    Vec3f offset = { 0.0f, 0.0f, 0.0f };

    offset.y = Destruction_GetTreeLength(actor) * up;
    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y, actor->world.pos.z, &actor->shape.rot);
    Matrix_MultVec3f(&offset, pos);
    Matrix_Pop();
}

static void PutOutLight(PlayState* play, TreeFire* fire) {
    if (fire->light != NULL) {
        LightContext_RemoveLight(play, &play->lightCtx, fire->light);
        fire->light = NULL;
    }
}

static void TreeFire_Draw(Actor* thisx, PlayState* play) {
    // Sideways and upwards, as parts of the length
    static const Vec3f sFlames[FLAMES] = {
        { 0.02f, 0.02f, 0.05f },   { -0.05f, 0.14f, -0.03f }, { 0.06f, 0.26f, -0.04f }, { -0.16f, 0.42f, 0.10f },
        { 0.18f, 0.45f, 0.08f },   { 0.02f, 0.40f, -0.20f },  { 0.0f, 0.55f, 0.22f },   { -0.22f, 0.60f, -0.06f },
        { 0.22f, 0.62f, -0.10f },  { 0.08f, 0.70f, 0.14f },   { -0.12f, 0.76f, 0.12f }, { -0.04f, 0.80f, -0.14f },
        { 0.12f, 0.86f, -0.02f },  { 0.0f, 0.95f, 0.0f },
    };
    static Vec3f sFlamePos[FLAMES];
    TreeFire* fire = GetFire(thisx);
    f32 length = Destruction_GetTreeLength(thisx);
    s32 count;
    s32 i;

    if (fire == NULL) {
        return;
    }
    if (fire->fire > 0.0f) {
        for (i = 0; i < FLAMES; i++) {
            Vec3f offset;

            offset.x = sFlames[i].x * length / MAX(thisx->scale.x, 0.001f);
            offset.y = sFlames[i].y * length / MAX(thisx->scale.y, 0.001f);
            offset.z = sFlames[i].z * length / MAX(thisx->scale.z, 0.001f);
            Matrix_MultVec3f(&offset, &sFlamePos[i]);
        }
    }

    OPEN_DISPS(play->state.gfxCtx);
    {
        Gfx* leaves;
        // Thick fog in the colour of charcoal, but the bark still shows
        s32 fogEnd = 1330 + (s32)((1.0f - fire->charred) * 3500.0f);

        if (fire->charred > 0.0f) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetFogColor(POLY_OPA_DISP++, 17, 14, 12, 255);
            gSPFogPosition(POLY_OPA_DISP++, 0, fogEnd);
            gDPPipeSync(POLY_XLU_DISP++);
            gDPSetFogColor(POLY_XLU_DISP++, 17, 14, 12, 255);
            gSPFogPosition(POLY_XLU_DISP++, 0, fogEnd);
        }
        leaves = POLY_XLU_DISP;
        if ((thisx->id == ACTOR_OBJ_TREE) && !fire->hasLeaves) {
            Gfx_SetupDL25_Opa(play->state.gfxCtx);
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
            gSPDisplayList(POLY_OPA_DISP++, TREE_BODY_DL);
        } else {
            fire->draw(thisx, play);
            if ((thisx->id == ACTOR_EN_WOOD02) && !fire->hasLeaves &&
                ((thisx->params & 0xFF) != WOOD_TREE_KAKARIKO_ADULT)) {
                POLY_XLU_DISP = leaves; // Only they are in there. That one is all in one piece.
            }
        }
        if (fire->charred > 0.0f) {
            POLY_OPA_DISP = Play_SetFog(play, POLY_OPA_DISP);
            POLY_XLU_DISP = Play_SetFog(play, POLY_XLU_DISP);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);

    if (fire->fire > 0.0f) {
        // They climb up from the ground.
        count = CLAMP((s32)(fire->time * 0.22f) + 3, 0, FLAMES);
        Matrix_Push();
        Actor_DrawDamageEffects(play, NULL, sFlamePos, count, length * 0.0125f, 0.0f, fire->fire, ACTOR_DRAW_DMGEFF_FIRE);
        Matrix_Pop();
    }
}

static TreeFire* AddFire(Actor* actor) {
    TreeFire* fire = GetFire(actor);

    if (fire != NULL) {
        return fire;
    }
    fire = GetFire(NULL);
    if (fire == NULL) {
        return NULL;
    }
    bzero(fire, sizeof(TreeFire));
    fire->actor = actor;
    fire->home = actor->home.pos;
    fire->draw = actor->draw;
    fire->hasLeaves = true;
    actor->draw = TreeFire_Draw;
    return fire;
}

static void Ignite(PlayState* play, Actor* actor) {
    TreeFire* fire = AddFire(actor);
    BurntTree* burnt = &sBurnt[sNextBurnt];

    if ((fire == NULL) || (fire->time > 0)) {
        return;
    }
    fire->time = 1;
    sNextBurnt = (sNextBurnt + 1) % MAX_BURNT;
    burnt->scene = play->sceneId;
    burnt->id = actor->id;
    burnt->time = Respawn_GetTime();
    burnt->home = actor->home.pos;
    burnt->known = Link_GetKnown();
    Actor_PlaySfx(actor, NA_SE_EV_FLAME_IGNITION);
}

static f32 GetDistToTree(Actor* actor, Vec3f* pos) {
    Vec3f base;
    Vec3f top;
    Vec3f near;
    f32 length = Destruction_GetTreeLength(actor);
    f32 up;

    GetTreePos(actor, 0.0f, &base);
    GetTreePos(actor, 1.0f, &top);
    up = (((pos->x - base.x) * (top.x - base.x)) + ((pos->y - base.y) * (top.y - base.y)) +
          ((pos->z - base.z) * (top.z - base.z))) / SQ(length);
    up = CLAMP(up, 0.0f, 1.0f);
    near.x = base.x + ((top.x - base.x) * up);
    near.y = base.y + ((top.y - base.y) * up);
    near.z = base.z + ((top.z - base.z) * up);
    // The trunk, and then everything around it
    return Math_Vec3f_DistXYZ(&near, pos) - ((up < 0.35f) ? 28.0f : (length * 0.3f));
}

static void FindArrows(PlayState* play) {
    Actor* arrow;
    Actor* actor;
    s32 i;

    for (arrow = play->actorCtx.actorLists[ACTORCAT_ITEMACTION].first; arrow != NULL; arrow = arrow->next) {
        // Not one that is still on the bow
        if ((arrow->id != ACTOR_EN_ARROW) || (arrow->params != ARROW_TYPE_FIRE) || (arrow->update == NULL) ||
            (arrow->parent != NULL)) {
            continue;
        }
        for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
            if ((Destruction_GetTreeLength(actor) == 0) || (actor->draw == NULL) || (actor->init != NULL) ||
                (Math_Vec3f_DistXZ(&arrow->world.pos, &actor->world.pos) > 600.0f)) {
                continue;
            }
            for (i = 0; i <= 8; i++) {
                f32 part = i / 8.0f;
                Vec3f pos;

                pos.x = arrow->prevPos.x + ((arrow->world.pos.x - arrow->prevPos.x) * part);
                pos.y = arrow->prevPos.y + ((arrow->world.pos.y - arrow->prevPos.y) * part);
                pos.z = arrow->prevPos.z + ((arrow->world.pos.z - arrow->prevPos.z) * part);
                if (GetDistToTree(actor, &pos) < 0.0f) {
                    Ignite(play, actor);
                    break;
                }
            }
        }
    }
}

void TreeFire_IgniteAt(PlayState* play, Vec3f* pos, s32 isBurning) {
    Actor* actor;

    if (!isBurning) {
        return;
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        if ((actor->draw != NULL) && (actor->init == NULL) && (Destruction_GetTreeLength(actor) != 0) &&
            (Math_Vec3f_DistXZ(pos, &actor->world.pos) < 200.0f) && (GetDistToTree(actor, pos) < 0.0f)) {
            Ignite(play, actor);
        }
    }
}

static void Smoke(PlayState* play, Vec3f* pos, f32 size) {
    static Color_RGBA8 sPrim = { 50, 46, 44, 170 };
    static Color_RGBA8 sEnv = { 15, 14, 14, 170 };
    Vec3f velocity = { 0.0f, 4.0f, 0.0f };
    Vec3f accel = { 0.0f, 0.12f, 0.0f };

    velocity.x = Rand_CenteredFloat(2.0f);
    velocity.z = Rand_CenteredFloat(2.0f);
    func_800B0EB0(play, pos, &velocity, &accel, &sPrim, &sEnv, (s16)size, 16, 28);
}

// Glowing bits that fly up, or that fall down when the leaves come off
static void Ember(PlayState* play, Vec3f* pos, f32 up) {
    static Color_RGBA8 sPrim = { 255, 200, 70, 255 };
    static Color_RGBA8 sEnv = { 255, 70, 0, 255 };
    Vec3f velocity;
    Vec3f accel = { 0.0f, 0.0f, 0.0f };

    velocity.x = Rand_CenteredFloat(4.0f);
    velocity.y = up;
    velocity.z = Rand_CenteredFloat(4.0f);
    accel.y = (up > 0.0f) ? 0.05f : -0.12f;
    func_800B0EB0(play, pos, &velocity, &accel, &sPrim, &sEnv, 22, -1, 24);
}

static void GetRandomPos(Actor* actor, f32 min, f32 max, Vec3f* pos) {
    f32 width = Destruction_GetTreeLength(actor) * 0.45f;

    GetTreePos(actor, RandRange(min, max), pos);
    pos->x += Rand_CenteredFloat(width);
    pos->z += Rand_CenteredFloat(width);
}

static void Burn(PlayState* play, TreeFire* fire) {
    Actor* actor = fire->actor;
    Vec3f pos;
    s32 i;

    fire->time++;
    if (fire->time < FIRE_TIME) {
        Math_StepToF(&fire->fire, 1.0f, 1.0f / 25.0f);
    } else {
        Math_StepToF(&fire->fire, 0.0f, 1.0f / 60.0f);
    }
    if (fire->time > 25) {
        Math_StepToF(&fire->charred, 1.0f, 1.0f / (LEAVES_TIME - 45));
    }
    if (fire->time == LEAVES_TIME) {
        fire->hasLeaves = false;
        for (i = 0; i < 16; i++) {
            GetRandomPos(actor, 0.45f, 0.95f, &pos);
            Ember(play, &pos, -RandRange(0.5f, 2.0f));
        }
    }
    if ((fire->time % 3) == 0) {
        GetRandomPos(actor, 0.6f, 1.05f, &pos);
        Smoke(play, &pos, RandRange(180.0f, 320.0f));
    }
    if ((fire->fire > 0.4f) && ((fire->time % 4) == 0)) {
        GetRandomPos(actor, 0.3f, 1.0f, &pos);
        Ember(play, &pos, RandRange(3.0f, 6.5f));
    }
    if (fire->fire > 0.05f) {
        Actor_PlaySfx(actor, NA_SE_EV_BURN_OUT - SFX_FLAG);
        if (fire->light == NULL) {
            fire->light = LightContext_InsertLight(play, &play->lightCtx, &fire->lightInfo);
        }
        GetTreePos(actor, 0.4f, &pos);
        Lights_PointNoGlowSetInfo(&fire->lightInfo, pos.x, pos.y, pos.z, 255, 145, 50,
                                  (s16)((330.0f + Rand_CenteredFloat(50.0f)) * fire->fire));
    }
    if ((fire->time > FIRE_TIME) && (fire->fire <= 0.0f)) {
        PutOutLight(play, fire);
        fire->time = 0x4000; // Done
    }
}

static void Check(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_FIRES; i++) {
        sFires[i].isThere = false;
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_PROP].first; actor != NULL; actor = actor->next) {
        TreeFire* fire;

        if ((actor->init != NULL) || (actor->draw == NULL) || (Destruction_GetTreeLength(actor) == 0)) {
            continue;
        }
        fire = GetFire(actor);
        if ((fire != NULL) && (Math_Vec3f_DistXYZ(&fire->home, &actor->home.pos) < 1.0f)) {
            fire->isThere = true;
            continue;
        }
        if (fire != NULL) {
            continue; // Another one that was put in the same memory. Next time.
        }
        for (i = 0; i < MAX_BURNT; i++) {
            if ((sBurnt[i].scene == play->sceneId) && (sBurnt[i].id == actor->id) &&
                (Math_Vec3f_DistXYZ(&sBurnt[i].home, &actor->home.pos) < 5.0f)) {
                fire = AddFire(actor);
                if (fire != NULL) {
                    fire->time = 0x4000;
                    fire->charred = 1.0f;
                    fire->hasLeaves = false;
                    fire->isThere = true;
                }
                break;
            }
        }
    }
    for (i = 0; i < MAX_FIRES; i++) {
        if ((sFires[i].actor != NULL) && !sFires[i].isThere) {
            PutOutLight(play, &sFires[i]);
            sFires[i].actor = NULL;
        }
    }
}

void TreeFire_Update(PlayState* play) {
    s32 i;

    if (!sIsReady) {
        TreeFire_ForgetAll();
    }
    if ((gSaveContext.gameMode != GAMEMODE_NORMAL) || (play->roomCtx.status != 0)) {
        return;
    }
    Check(play);
    FindArrows(play);
    for (i = 0; i < MAX_FIRES; i++) {
        if ((sFires[i].actor != NULL) && (sFires[i].time > 0) && (sFires[i].time < 0x4000)) {
            Burn(play, &sFires[i]);
        }
    }
}

void TreeFire_Forget(u32 time) {
    s32 i;

    for (i = 0; i < MAX_BURNT; i++) {
        if (sBurnt[i].time > time) {
            sBurnt[i].scene = -1;
        }
    }
}

void TreeFire_ForgetAll(void) {
    s32 i;

    for (i = 0; i < MAX_BURNT; i++) {
        sBurnt[i].scene = -1;
    }
    sIsReady = true;
}

void TreeFire_Tell(void) {
    s32 i;

    for (i = 0; sIsReady && (i < MAX_BURNT); i++) {
        if ((sBurnt[i].scene >= 0) && Link_CanTell(sBurnt[i].known)) {
            sBurnt[i].known |= gLinkTell;
            Link_Tell(MEM_BURNT, sBurnt[i].time, &sBurnt[i], sizeof(BurntTree));
        }
    }
}

void TreeFire_Learn(void* data, s32 bytes) {
    BurntTree* news = data;
    s32 i;

    if (!MEM_IS(BurntTree, bytes)) {
        return;
    }
    if (!sIsReady) {
        TreeFire_ForgetAll();
    }
    for (i = 0; i < MAX_BURNT; i++) {
        if ((sBurnt[i].scene == news->scene) && (sBurnt[i].id == news->id) &&
            (Math_Vec3f_DistXYZ(&sBurnt[i].home, &news->home) < 5.0f)) {
            return;
        }
    }
    sBurnt[sNextBurnt] = *news;
    sBurnt[sNextBurnt].known = 0xFF;
    sNextBurnt = (sNextBurnt + 1) % MAX_BURNT;
}

void TreeFire_MarkKnown(u8 set, u8 clear) {
    s32 i;

    for (i = 0; i < MAX_BURNT; i++) {
        LINK_MARK(sBurnt[i].known, set, clear);
    }
}

// The area is left, with all of its lights.
void TreeFire_Reset(void) {
    s32 i;

    for (i = 0; i < MAX_FIRES; i++) {
        sFires[i].actor = NULL;
        sFires[i].light = NULL;
    }
}
