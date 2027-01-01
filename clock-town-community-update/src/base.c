#include "gun_executions.h"
#include "flesh.h"
#include "link.h"
#include "base.h"
#include "brawl.h"
#include "emotes.h"
#include "lens.h"
#include "sneakers.h"
#include "tracks.h"
#include "gun_wheel.h"
#include "guns.h"
#include "corpses.h"
#include "recomputils.h"
#include "recompconfig.h"
#include "z64recomp_api.h"

// Lets the player hurt and defeat every NPC.
//
// Most NPCs only have a "push" (OC) collider, so attacks pass straight through them. After all actors have updated, each
// NPC is given an extra "can be hit" (AC) cylinder. The game's own hit detection then handles swords, arrows, bombs, etc.
//
// Defeated NPCs stay as a body or are hidden, but are never deleted. Other actors often keep pointers to story NPCs,
// so freeing one could crash the game. Whether they come back is up to respawn.c.

#define MAX_NPC_COLLIDERS 60
#define INVINCIBILITY_FRAMES 12

typedef enum {
    ON_DEFEAT_DISAPPEAR,
    ON_DEFEAT_NEVER,
} OnDefeatOption;

typedef struct {
    Actor* actor;
    DamageTable* damageTable;
} SavedDamageTable;

static ActorExtensionId sNpcDataId;
static ColliderCylinder sNpcColliders[MAX_NPC_COLLIDERS];
static SavedDamageTable sSavedTables[MAX_NPC_COLLIDERS];
static s32 sSavedTableCount;
static PlayState* sUpdatePlay;
static PlayState* sHitPlay;
static PlayState* sRestrictionsPlay;

static ColliderCylinderInit sNpcCylinderInit = {
    {
        COL_MATERIAL_HIT3,
        AT_NONE,
        AC_ON | AC_TYPE_PLAYER,
        OC1_NONE,
        OC2_NONE,
        COLSHAPE_CYLINDER,
    },
    {
        ELEM_MATERIAL_UNK0, // The sound of a sword that most enemies have. Others can't drown it out.
        { 0x00000000, 0x00, 0x00 },
        { 0xF7CFFFFF, 0x00, 0x00 },
        ATELEM_NONE,
        // NO_DAMAGE keeps this collider from writing to the NPC's own damage fields.
        ACELEM_ON | ACELEM_NO_DAMAGE,
        OCELEM_NONE,
    },
    { 20, 60, 0, { 0, 0, 0 } },
};

RECOMP_IMPORT("*", void recomp_get_mouse_deltas(f32* x, f32* y));
RECOMP_IMPORT("*", void recomp_get_camera_inputs(f32* x, f32* y));

// The game itself sets this once it has a picture to show behind the inventory, and Multiplayer for as long as it's open.
s32 IsMenuOpen(void) {
    return R_PAUSE_BG_PRERENDER_STATE == PAUSE_BG_PRERENDER_READY;
}

void ReadCameraStick(f32* x, f32* y) {
    recomp_get_camera_inputs(x, y);
    if (IsMenuOpen()) {
        *x = *y = 0.0f;
    }
}

void ReadMouse(f32* x, f32* y) {
    recomp_get_mouse_deltas(x, y);
    if (IsMenuOpen()) {
        *x = *y = 0.0f;
    }
}

RECOMP_CALLBACK("*", recomp_on_init) void AttackNpcs_OnInit(void) {
    sNpcDataId = z64recomp_extend_actor_all(sizeof(NpcData));
}

static u32 sSettingTime = 1;

s32 Setting_IsFresh(u32* time) {
    if (*time == sSettingTime) {
        return true;
    }
    *time = sSettingTime;
    return false;
}

NpcData* GetNpcData(Actor* actor) {
    return (NpcData*)z64recomp_get_extended_actor_data(actor, sNpcDataId);
}

// Some characters also draw something from another object file, and leave that one selected. The carpenter on Milk Road does,
// for the chips that fly off the boulder. Drawing them again, for a loose arm for example, would then read their own model
// from the wrong file, which crashes the game.
void DrawWithOwnModel(Actor* actor, PlayState* play, ActorFunc draw) {
    void* object = ((actor->objectSlot >= 0) && (actor->objectSlot < play->objectCtx.numEntries))
                       ? play->objectCtx.slots[actor->objectSlot].segment
                       : NULL;

    if ((actor->id == ACTOR_PLAYER) && (actor != &GET_PLAYER(play)->actor)) {
        object = NULL; // Another player, whose own model is already selected
    }
    if (object != NULL) {
        OPEN_DISPS(play->state.gfxCtx);
        gSPSegment(POLY_OPA_DISP++, 0x06, object);
        gSPSegment(POLY_XLU_DISP++, 0x06, object);
        CLOSE_DISPS(play->state.gfxCtx);
        gSegments[0x06] = OS_K0_TO_PHYSICAL(object);
    }
    draw(actor, play);
}

static void DefeatedNpc_Update(Actor* thisx, PlayState* play) {
}

static s32 IsNpc(Actor* actor) {
    switch (actor->id) {
        // In the NPC category, but not characters. Hiding these would only break things.
        case ACTOR_EFF_DUST:
        case ACTOR_EN_FISHING:
        case ACTOR_EN_INVISIBLE_RUPPE:
        case ACTOR_EN_SC_RUPPE:
        case ACTOR_EN_SCOPECOIN:
        case ACTOR_ITEM_INBOX:
        case ACTOR_OBJ_DORA:
        case ACTOR_OBJ_KENDO_KANBAN:
        case ACTOR_OBJ_UM: // Cremia's wagon, which the player rides on
        case ACTOR_EN_GIANT:
        // Enemies that can already be fought.
        case ACTOR_EN_SW:
        case ACTOR_EN_HINT_SKB:
            return false;

        // Characters that are not in the NPC category.
        case ACTOR_EN_DG: // Dogs
        case ACTOR_EN_HG: // Pamela's father as a Gibdo
            return true;

        case ACTOR_EN_INVADEPOH:
            switch ((actor->params >> 4) & 0xF) {
                case 5:  // Romani, wandering the ranch
                case 7:  // Romani, night 1
                case 8:  // Romani, in the barn
                case 9:  // Romani, giving the reward
                case 10: // Dog
                case 11: // Cremia, night 3
                case 12: // Romani, night 3
                    return true;
                default:
                    return false;
            }

        default:
            return actor->category == ACTORCAT_NPC;
    }
}

// Counts the updates in which something can be hit. Unlike gameplayFrames, it stands still during freeze frames, so the swing
// that caused them doesn't hit bystanders a second time.
static u32 sHitFrame;

s32 IsPerson(Actor* actor) {
    return IsNpc(actor);
}

// Anju, the postman and others who go somewhere else at some time of the day are still there while they're away. They just
// don't draw anything. Nobody should hit, burn or eat them then, so watch what the game draws for each of them.
static Actor* sDrawnActor;
static Gfx* sDrawnFrom[2];
static Gfx* sDrawnTo[2];
static PlayState* sDrawnPlay;

RECOMP_HOOK("Actor_Draw") void AttackNpcs_BeforeDraw(PlayState* play, Actor* actor) {
    sDrawnActor = IsNpc(actor) ? actor : NULL;
    sDrawnPlay = play;
    sDrawnFrom[0] = sDrawnTo[0] = NULL;
}

// The last thing before the first command that belongs to this actor
RECOMP_HOOK("Actor_SetObjectDependency") void AttackNpcs_BeforeOwnDraw(PlayState* play, Actor* actor) {
    if ((actor == sDrawnActor) && (sDrawnActor != NULL) && (sDrawnFrom[0] == NULL)) {
        sDrawnFrom[0] = play->state.gfxCtx->polyOpa.p;
        sDrawnFrom[1] = play->state.gfxCtx->polyXlu.p;
    }
}

static void EndOwnDraw(Actor* actor) {
    if ((actor == sDrawnActor) && (sDrawnActor != NULL) && (sDrawnTo[0] == NULL)) {
        sDrawnTo[0] = sDrawnPlay->state.gfxCtx->polyOpa.p;
        sDrawnTo[1] = sDrawnPlay->state.gfxCtx->polyXlu.p;
    }
}

// They still have a shadow, even if it can't be seen.
RECOMP_HOOK("ActorShadow_Draw") void AttackNpcs_BeforeShadow(Actor* actor) {
    EndOwnDraw(actor);
}

RECOMP_HOOK("ActorShadow_DrawFeet") void AttackNpcs_BeforeFeetShadow(Actor* actor) {
    EndOwnDraw(actor);
}

RECOMP_HOOK_RETURN("Actor_Draw") void AttackNpcs_AfterDraw(void) {
    Actor* actor = sDrawnActor;

    if (actor == NULL) {
        return;
    }
    EndOwnDraw(actor);
    sDrawnActor = NULL;
    // The game selects their object file with one command, and the recompiled version puts its own marks around everything. That
    // makes three in each list. Even the simplest model needs a few more.
    if ((sDrawnFrom[0] != NULL) && (actor->colorFilterTimer == 0) && ((sDrawnTo[0] - sDrawnFrom[0]) <= 4) &&
        ((sDrawnTo[1] - sDrawnFrom[1]) <= 4)) {
        GetNpcData(actor)->awayTime = sSettingTime;
    }
}

static s32 IsAway(Actor* actor) {
    u32 time = GetNpcData(actor)->awayTime;

    return (time != 0) && ((sSettingTime - time) <= 2);
}

s32 IsAttackable(Actor* actor, Player* player) {
    // The army's tanks and helicopters have no extra data, so look at what it is first.
    return (actor->init == NULL) && (actor->update != NULL) && (actor->draw != NULL) && (actor != &player->actor) &&
           (actor->parent != &player->actor) && IsNpc(actor) && !GetNpcData(actor)->defeated &&
           !IsAway(actor);
}

s32 CanBeKilled(void) {
    return GET_SETTING(u32, "on_defeat") == ON_DEFEAT_DISAPPEAR;
}

// Whether there is text on the screen that holds everything up. The name of an area doesn't, it only fades by.
s32 IsTextOpen(PlayState* play) {
    s32 mode = play->msgCtx.msgMode;

    return (mode != MSGMODE_NONE) && !Sneakers_IsRemark(play) &&
           !((mode >= MSGMODE_SCENE_TITLE_CARD_FADE_IN_BACKGROUND) && (mode <= MSGMODE_SCENE_TITLE_CARD_FADE_OUT_BACKGROUND));
}

// Defeating an NPC during a conversation or cutscene would leave the game waiting for it forever.
s32 IsSafeToAttack(PlayState* play, Player* player) {
    return !Execution_IsActive() && (play->csCtx.state == CS_STATE_IDLE) && (CutsceneManager_GetCurrentCsId() == CS_ID_NONE) &&
           !IsTextOpen(play) && (play->transitionTrigger == TRANS_TRIGGER_OFF) &&
           (play->transitionMode == TRANS_MODE_OFF) && !(player->stateFlags1 & PLAYER_STATE1_TALKING) &&
           !(player->actor.flags & ACTOR_FLAG_TALK) && !Player_InCsMode(play);
}

static Collider* FindCollider(Collider** list, s32 count, Actor* actor) {
    s32 i;

    for (i = 0; i < count; i++) {
        if ((list[i] != NULL) && (list[i]->actor == actor)) {
            return list[i];
        }
    }
    return NULL;
}

// The NPC's own collider that player attacks can already hit, if it has one.
static Collider* FindOwnHurtbox(CollisionCheckContext* colChkCtx, Actor* actor) {
    s32 i;

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];

        if ((col != NULL) && (col->actor == actor) && (col->acFlags & AC_ON) && (col->acFlags & AC_TYPE_PLAYER)) {
            return col;
        }
    }
    return NULL;
}

static void SetCylinderFromSphere(Cylinder16* dim, Sphere16* sphere) {
    dim->radius = sphere->radius;
    dim->height = sphere->radius * 2;
    dim->yShift = -sphere->radius;
    dim->pos = sphere->center;
}

// Returns false if the NPC doesn't seem to be present, e.g. when it's hidden by its schedule.
static s32 GetNpcDimensions(CollisionCheckContext* colChkCtx, Actor* actor, Collider* ownHurtbox, Cylinder16* dim) {
    Collider* body = ownHurtbox;
    NpcData* data = GetNpcData(actor);

    // A panicking NPC doesn't update its own colliders.
    if (data->state != NPC_STATE_NORMAL) {
        dim->radius = data->dimRadius;
        dim->height = data->dimHeight * ((data->state == NPC_STATE_DOWNED) ? 0.8f : 1.0f);
        dim->yShift = data->dimYShift;
        dim->pos.x = actor->world.pos.x;
        dim->pos.y = actor->world.pos.y;
        dim->pos.z = actor->world.pos.z;
        return true;
    }

    if (body == NULL) {
        body = FindCollider(colChkCtx->colOC, colChkCtx->colOCCount, actor);
    }

    if (body != NULL) {
        if (body->shape == COLSHAPE_CYLINDER) {
            *dim = ((ColliderCylinder*)body)->dim;
        } else if (body->shape == COLSHAPE_SPHERE) {
            SetCylinderFromSphere(dim, &((ColliderSphere*)body)->dim.worldSphere);
        } else if ((body->shape == COLSHAPE_JNTSPH) && (((ColliderJntSph*)body)->count > 0)) {
            SetCylinderFromSphere(dim, &((ColliderJntSph*)body)->elements[0].dim.worldSphere);
        } else {
            body = NULL;
        }
    }

    if ((body == NULL) || (dim->radius <= 0) || (dim->height <= 0)) {
        f32 height = actor->focus.pos.y - actor->world.pos.y;

        if (!(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
            return false;
        }

        dim->radius = 20;
        dim->height = CLAMP(height, 30.0f, 120.0f) + 10.0f;
        dim->yShift = 0;
        dim->pos.x = actor->world.pos.x;
        dim->pos.y = actor->world.pos.y;
        dim->pos.z = actor->world.pos.z;
    }
    return true;
}

RECOMP_HOOK("Actor_UpdateAll") void AttackNpcs_PreUpdateAll(PlayState* play, ActorContext* actorCtx) {
    sUpdatePlay = play;
    sSettingTime++;
    DebugMenu_PreUpdate(play);
    Emotes_PreUpdate(play);
    GunWheel_SeeInput(play);
    SkipDekuIntro_Update(play);
    Respawn_PreUpdate(play);
    DogRace_PreUpdate(play);
    Wanted_PreUpdate(play); // First, because it can take away button presses
    Props_PreUpdate(play);
    Lens_Update(play);
    Sneakers_PreUpdate(play); // Takes away button presses as well
    Npc_UpdateSilenced(play, GET_PLAYER(play));
    Guns_PreUpdate(play); // Also takes away button presses
    Bloody_PreUpdate(play);
    Grab_PreUpdate(play); // So does this
    Burrow_PreUpdate(play);
    Sprout_PreUpdate(play);
    Vest_PreUpdate(play); // Before eating, which uses the same button
    Feral_PreUpdate(play);
    Vehicle_PreUpdate(play);
    GunWheel_TakeInput(play);
    Brawl_PreUpdate(play); // Last, with what the others left
}

static PlayState* sDrawPlay;

RECOMP_HOOK("Actor_DrawAll") void AttackNpcs_PreDrawAll(PlayState* play, ActorContext* actorCtx) {
    sDrawPlay = play;
    Link_SetQuiet(1); // What is drawn is drawn in both games.
    Feral_PreDraw(play);
    Destruction_Draw(play); // Below the blood
    Splatter_Draw(play);
    Juggling_Draw(play);
    Vehicle_Draw(play);
    Vehicle_DrawFriend(play);
    Army_Draw(play);
    Sprout_Draw(play);
    HatMan_Draw(play);
    Water_Draw(play);
    Guns_Draw(play);
    Wanted_Draw(play);
    DebugMenu_Draw(play);
}

RECOMP_HOOK_RETURN("Actor_DrawAll") void AttackNpcs_PostDrawAll(void) {
    Lens_Draw(sDrawPlay);
    Link_SetQuiet(-1);
}

// Give every NPC a hurtbox. The game tests these against attacks at the start of the next frame.
// During an execution nobody can be hit, but others do have to see it: then this only lists who is there (isWatching).
static void AddNpcColliders(PlayState* play, s32 isWatching) {
    Player* player = GET_PLAYER(play);
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 colliderCount = 0;
    s32 category;

    if ((player == NULL) || (!isWatching && !IsSafeToAttack(play, player))) {
        return;
    }

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            ColliderCylinder* collider;
            Collider* ownHurtbox;
            Cylinder16 dim;

            if (colliderCount >= MAX_NPC_COLLIDERS) {
                return;
            }
            if (!IsAttackable(actor, player)) {
                continue;
            }

            // An extra collider with the same shape never takes hits away from the NPC's own one, because the game only
            // replaces a sword hit with a strictly closer one. Other shapes could, so leave those NPCs as they are.
            ownHurtbox = FindOwnHurtbox(colChkCtx, actor);
            if (!GetNpcDimensions(colChkCtx, actor, ownHurtbox, &dim)) {
                continue;
            }
            if (!isWatching) {
                Targeting_Enable(actor, GetNpcData(actor), &dim);
            }
            if ((ownHurtbox != NULL) && (ownHurtbox->shape != COLSHAPE_CYLINDER)) {
                continue;
            }

            collider = &sNpcColliders[colliderCount];
            Collider_InitAndSetCylinder(play, collider, actor, &sNpcCylinderInit);
            collider->dim = dim;
            // The blade is still in there, which would start the sound of the hit all over again.
            if (GetNpcData(actor)->wasHit && ((sHitFrame - GetNpcData(actor)->lastHitFrame) < 4)) {
                collider->elem.acElemFlags |= ACELEM_NO_HITMARK;
            }
            if (!isWatching && (GetNpcData(actor)->state == NPC_STATE_FIGHT)) {
                // The player can't walk through a guard who stands his ground.
                collider->base.ocFlags1 = OC1_ON | OC1_TYPE_PLAYER;
                collider->base.ocFlags2 = OC2_TYPE_1;
                collider->elem.ocElemFlags = OCELEM_ON;
                CollisionCheck_SetOC(play, colChkCtx, &collider->base);
            }
            if (CollisionCheck_SetAC(play, colChkCtx, &collider->base) < 0) {
                return;
            }
            colliderCount++;
        }
    }
}

// Whoever is near an execution sees it, also those who come by while it goes on.
static void ShowExecution(PlayState* play) {
    static s32 sWait;
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 count = colChkCtx->colACCount;

    if (!Execution_IsActive()) {
        sWait = 0;
        return;
    }
    if (Execution_IsPublic() && (--sWait <= 0)) {
        sWait = 8;
        Reactions_AlarmLater(&GET_PLAYER(play)->actor);
    }
    if (Reactions_HasAlarm()) {
        AddNpcColliders(play, true);
        Reactions_UpdateAlarm(play, GET_PLAYER(play));
        colChkCtx->colACCount = count;
    }
}

RECOMP_HOOK_RETURN("Actor_UpdateAll") void AttackNpcs_PostUpdateAll(void) {
    PlayState* play = sUpdatePlay;

    Townsfolk_PostUpdate(play);
    Respawn_Check(play);
    Splatter_Update(play);
    Vest_PostUpdate(play);
    Vehicle_PostUpdate(play);
    Softlocks_PostUpdate(play);
    Juggling_PostUpdate(play);
    Wanted_Update(play);
    Sneakers_PostUpdate(play);
    Army_Update(play);
    AddNpcColliders(play, false);
    Pvp_AddColliders(play);
    ShowExecution(play);
    Reactions_UpdateAlarm(play, GET_PLAYER(play));
    Army_ScarePeople(play, GET_PLAYER(play));
    Sprout_Update(play); // Late as well, for the same reason
    Corpse_Update(play);
    GunExec_PostUpdate(play);
    Guns_PostUpdate(play); // Late, because bullets need to know where everyone is
    Destruction_Update(play); // After everything that can explode
    Tracks_Update(play);
    Water_Update(play);
    BeanShop_Update(play);
    TreeFire_Update(play);
    Respawn_PostUpdate(play);
}

// Many NPCs have a damage table that makes them immune to everything, and the game drops those hits before they register.
// Take the tables away during hit detection, except from NPCs that use theirs to react to attacks.
static s32 ShouldIgnoreDamageTable(CollisionCheckContext* colChkCtx, Actor* actor) {
    s32 i;

    switch (actor->id) {
        // These have their own hurtbox but are immune to swords.
        case ACTOR_EN_FG:
        case ACTOR_EN_RU:
        case ACTOR_EN_TG:
        case ACTOR_EN_ZO:
            return true;
        default:
            break;
    }

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];

        if ((col != NULL) && (col->actor == actor) &&
            !((col >= &sNpcColliders[0].base) && (col <= &sNpcColliders[MAX_NPC_COLLIDERS - 1].base))) {
            return false;
        }
    }
    return true;
}

RECOMP_HOOK("CollisionCheck_AT") void AttackNpcs_PreHitDetection(PlayState* play, CollisionCheckContext* colChkCtx) {
    sHitFrame++;
    s32 i;

    sHitPlay = play;
    sSavedTableCount = 0;

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];

        if ((col >= &sNpcColliders[0].base) && (col <= &sNpcColliders[MAX_NPC_COLLIDERS - 1].base)) {
            Actor* actor = col->actor;

            if ((actor->update != NULL) && (actor->colChkInfo.damageTable != NULL) &&
                ShouldIgnoreDamageTable(colChkCtx, actor) && (sSavedTableCount < MAX_NPC_COLLIDERS)) {
                sSavedTables[sSavedTableCount].actor = actor;
                sSavedTables[sSavedTableCount].damageTable = actor->colChkInfo.damageTable;
                sSavedTableCount++;
                actor->colChkInfo.damageTable = NULL;
            }
        }
    }
}

// The element of this collider that was hit this frame, or NULL if it wasn't hit.
ColliderElement* GetHitElement(Collider* col) {
    ColliderElement* elem = NULL;
    s32 i;

    if (!(col->acFlags & AC_HIT)) {
        return NULL;
    }

    switch (col->shape) {
        case COLSHAPE_CYLINDER:
            elem = &((ColliderCylinder*)col)->elem;
            break;
        case COLSHAPE_SPHERE:
            elem = &((ColliderSphere*)col)->elem;
            break;
        case COLSHAPE_QUAD:
            elem = &((ColliderQuad*)col)->elem;
            break;
        case COLSHAPE_JNTSPH:
            for (i = 0; i < ((ColliderJntSph*)col)->count; i++) {
                if (((ColliderJntSph*)col)->elements[i].base.acElemFlags & ACELEM_HIT) {
                    elem = &((ColliderJntSph*)col)->elements[i].base;
                    break;
                }
            }
            break;
        case COLSHAPE_TRIS:
            for (i = 0; i < ((ColliderTris*)col)->count; i++) {
                if (((ColliderTris*)col)->elements[i].base.acElemFlags & ACELEM_HIT) {
                    elem = &((ColliderTris*)col)->elements[i].base;
                    break;
                }
            }
            break;
        default:
            break;
    }

    if ((elem == NULL) || (elem->acHit == NULL) || (elem->acHitElem == NULL)) {
        return NULL;
    }
    return elem;
}

static Actor* sSilenced; // Died in the middle of a conversation, by someone else's hand
static s16 sSilencedTicks;

// The game goes on looking at whoever was talked to until the text is closed, so only then he is let go of.
void Npc_UpdateSilenced(PlayState* play, Player* player) {
    MessageContext* msgCtx = &play->msgCtx;

    if (sSilenced == NULL) {
        return;
    }
    if ((player == NULL) || (player->talkActor != sSilenced)) {
        sSilenced = NULL;
        return;
    }
    if (sSilencedTicks == 0) {
        if ((player->csActor == sSilenced) && (player->csAction != PLAYER_CSACTION_NONE)) {
            Player_SetCsAction(play, NULL, PLAYER_CSACTION_END); // He was busy with something more than talk, such as selling.
        }
        // What every shopkeeper puts back at the end of a visit
        player->stateFlags2 &= ~PLAYER_STATE2_20000000;
        play->interfaceCtx.bButtonInterfaceDoActionActive = false;
        play->interfaceCtx.bButtonInterfaceDoAction = 0;
        Interface_SetHudVisibility(HUD_VISIBILITY_ALL);
        if (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) {
            CutsceneManager_Stop(CutsceneManager_GetCurrentCsId());
        }
        player->exchangeItemAction = PLAYER_IA_NONE;
    }
    sSilencedTicks++;
    if ((msgCtx->msgMode != MSGMODE_NONE) && (msgCtx->msgMode != MSGMODE_TEXT_CLOSING)) {
        Message_CloseTextbox(play);
    }
    if (!(player->stateFlags1 & PLAYER_STATE1_TALKING) && !(player->actor.flags & ACTOR_FLAG_TALK)) {
        player->talkActor = NULL;
        player->talkActorDistance = FLT_MAX;
        sSilenced = NULL;
    } else if ((msgCtx->msgMode == MSGMODE_NONE) && (sSilencedTicks > 10)) {
        // The text was gone before he could see it close.
        msgCtx->msgLength = 1;
        Message_CloseTextbox(play);
        sSilencedTicks = 1;
    }
}

// Ends a conversation with someone who stops acting like himself: he would never answer again.
s32 Npc_Silence(Player* player, Actor* actor) {
    if ((player == NULL) || (player->talkActor != actor) ||
        (!(player->stateFlags1 & PLAYER_STATE1_TALKING) && !(player->actor.flags & ACTOR_FLAG_TALK))) {
        return false;
    }
    if (sSilenced != actor) {
        sSilenced = actor;
        sSilencedTicks = 0;
    }
    return true;
}

// Make sure the player isn't left locked onto, talking to or receiving an item from an NPC that no longer responds.
void DetachNpcFromPlayer(Player* player, Actor* actor) {
    if (player->focusActor == actor) {
        Player_ReleaseLockOn(player);
    }
    if (!Npc_Silence(player, actor) && (player->talkActor == actor)) {
        player->talkActor = NULL;
        player->talkActorDistance = FLT_MAX;
        player->exchangeItemAction = PLAYER_IA_NONE;
    }
    if (player->interactRangeActor == actor) {
        player->interactRangeActor = NULL;
        player->getItemId = GI_NONE;
    }

    actor->flags &= ~(ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_TALK | ACTOR_FLAG_TALK_OFFER_AUTO_ACCEPTED |
                      ACTOR_FLAG_OCARINA_INTERACTION);
    actor->speed = 0.0f;
    actor->velocity.x = actor->velocity.y = actor->velocity.z = 0.0f;
}

void HideNpc(PlayState* play, Player* player, Actor* actor) {
    Softlocks_OnLost(play, actor);
    DetachNpcFromPlayer(player, actor);
    actor->draw = NULL;
    actor->update = DefeatedNpc_Update;
}

void DefeatNpc(PlayState* play, Player* player, Actor* actor) {
    static Color_RGBA8 sFlamePrim = { 255, 255, 255, 255 };
    static Color_RGBA8 sFlameEnv = { 100, 100, 255, 255 };
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f pos = actor->world.pos;

    pos.y += 30.0f;
    EffectSsDeadDb_Spawn(play, &pos, &zero, &zero, &sFlamePrim, &sFlameEnv, 200, 0, 13);
    SoundSource_PlaySfxAtFixedWorldPos(play, &actor->world.pos, 30, NA_SE_EN_EXTINCT);

    Respawn_OnDeath(play, actor);
    HideNpc(play, player, actor);
}

// There are a lot of guards, so most of them just die.
#define GUARD_EXECUTION_CHANCE 0.4f

// A Goron's fists, pound and rolling are too much for someone as small as a Bomber.
static s32 IsGoronCrush(Player* player, Actor* actor, u32 dmgFlags) {
    return (player->transformation == PLAYER_FORM_GORON) && Decapitate_IsBomber(actor) &&
           (dmgFlags & (DMG_GORON_PUNCH | DMG_GORON_POUND | DMG_GORON_SPIKES | DMG_NORMAL_ROLL));
}

// Charged up or not, with the blade itself or the light around it
static s32 IsSpinSlash(Player* player, ColliderElement* elem) {
    u32 dmgFlags = elem->acHitElem->atDmgInfo.dmgFlags;

    return (dmgFlags & DMG_SPIN_ATTACK) ||
           ((dmgFlags & DMG_SWORD) && (player->meleeWeaponAnimation >= PLAYER_MWA_SPIN_ATTACK_1H) &&
            (player->meleeWeaponAnimation <= PLAYER_MWA_BIG_SPIN_2H) &&
            ((elem->acHit == &player->meleeWeaponQuads[0].base) || (elem->acHit == &player->meleeWeaponQuads[1].base)));
}

// The jump attack comes down from above.
static s32 IsCleave(Player* player, ColliderElement* elem) {
    return (elem->acHitElem->atDmgInfo.dmgFlags & DMG_SWORD) &&
           ((player->meleeWeaponAnimation == PLAYER_MWA_JUMPSLASH_START) ||
            (player->meleeWeaponAnimation == PLAYER_MWA_JUMPSLASH_FINISH)) &&
           ((elem->acHit == &player->meleeWeaponQuads[0].base) || (elem->acHit == &player->meleeWeaponQuads[1].base));
}

// Cuts someone in two, from the head down. Both halves stay up for a moment, and then fall away from each other.
static void CleaveNpc(PlayState* play, Player* player, Actor* actor, NpcData* data, Vec3f* hitPos) {
    data->severRequest = SEVER_CLEAVE;
    data->cutYaw = player->actor.shape.rot.y;
    if (data->canBleed) {
        Blood_SpawnHit(play, hitPos);
        Splatter_Jet(hitPos, data->cutYaw, 16, 11.0f, 7.0f, 9.0f);
        Splatter_Jet(hitPos, data->cutYaw + 0x8000, 12, 8.0f, 7.0f, 8.0f);
        Blood_SplashPlayer(play, hitPos, 110.0f, 4, 1.1f);
    }
    Reactions_DieAs(play, player, actor, DEATH_FALL_BACK);
    Actor_RequestQuakeAndRumble(&player->actor, play, 4, 6);
}

// Cuts someone in half at the waist. The legs stay up for a moment.
static void SliceNpc(PlayState* play, Player* player, Actor* actor, NpcData* data, Vec3f* hitPos) {
    data->severRequest = SEVER_HALF;
    if (data->canBleed) {
        Blood_SpawnHit(play, hitPos);
        Splatter_Spray(hitPos, 22, 13.0f, 3.0f, 9.0f);
        Blood_SplashPlayer(play, hitPos, 110.0f, 3, 1.1f);
    }
    Reactions_DieAs(play, player, actor, (Rand_ZeroOne() < 0.5f) ? DEATH_FALL_FORWARD : DEATH_FALL_SIDEWAYS);
}

static void DamageNpc(PlayState* play, Player* player, Actor* actor, Collider* hurtbox, ColliderElement* elem) {
    NpcData* data = GetNpcData(actor);
    s32 canDefeat = GET_SETTING(u32, "on_defeat") == ON_DEFEAT_DISAPPEAR;
    u32 dmgFlags = elem->acHitElem->atDmgInfo.dmgFlags;
    s32 isFatal;
    s32 isExplosion = (dmgFlags & (DMG_EXPLOSIVES | DMG_POWDER_KEG)) || IsGoronCrush(player, actor, dmgFlags);
    s32 isRunOver;
    // A bat breaks bones, but doesn't cut.
    s32 isBat = Props_HasBat(player) && (dmgFlags & (DMG_SWORD | DMG_SPIN_ATTACK));
    s32 canSever = Dismember_IsEnabled() && !isBat;
    s32 isSlice = canSever && IsSpinSlash(player, elem);
    s32 isCleave = canSever && IsCleave(player, elem);
    Vec3f hitPos;

    Math_Vec3s_ToVec3f(&hitPos, &elem->acDmgInfo.hitPos);

    if (data->state == NPC_STATE_DOWNED) {
        // Still the hit that brought them down
        if (((sHitFrame - data->lastHitFrame) < INVINCIBILITY_FRAMES) && !Brawl_IsHeavy(actor)) {
            return;
        }
        data->lastHitFrame = sHitFrame;
        if (isExplosion) {
            Reactions_Gib(play, player, actor);
        } else if (dmgFlags & DMG_FIRE_ARROW) {
            Reactions_Ignite(play, actor, true);
        } else if (isSlice) {
            SliceNpc(play, player, actor, data, &hitPos);
        } else if (isCleave) {
            CleaveNpc(play, player, actor, data, &hitPos);
        } else if (!Execution_TryStart(play, player, actor, elem->acHit) && !Izuna_TryStart(play, player, actor, elem->acHit)) {
            if (data->canBleed) {
                Blood_SpawnHit(play, &hitPos);
            }
            if (Brawl_IsHeavy(actor)) {
                Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
                Brawl_Throw(player, actor);
            } else {
                Reactions_Die(play, player, actor, dmgFlags);
            }
        }
        return;
    }

    if (canDefeat && !isBat && Decapitate_ShouldTrigger(player, actor, elem->acHit)) {
        data->defeated = true;
        Wanted_AddCrime(actor, true);
        Blood_SpawnHit(play, &hitPos);
        Blood_SplashPlayer(play, &hitPos, 110.0f, 3, 1.1f);
        Decapitate_Start(play, player, actor);
        return;
    }

    // A single swing overlaps its target for several frames.
    if (data->wasHit && ((sHitFrame - data->lastHitFrame) < INVINCIBILITY_FRAMES) && !Brawl_IsNewHit(actor)) {
        return;
    }

    data->wasHit = true;
    data->lastHitFrame = sHitFrame;
    data->damageTaken += elem->acHitElem->atDmgInfo.damage;
    isRunOver = Vehicle_IsAttack(elem->acHit);
    isFatal = canDefeat && ((data->damageTaken >= (s32)GET_SETTING(double, "npc_health")) || isExplosion ||
                            (isRunOver && (Vehicle_GetSpeed() > 11.0f)));

    if (actor->id != ACTOR_EN_KAKASI) { // The scarecrow is made of straw
        Blood_SpawnHit(play, &hitPos);
        Blood_SplashPlayer(play, &hitPos, 80.0f, 1, 0.9f);
    }

    Wanted_AddCrime(actor, false);

    if (!Reactions_TakeOver(play, actor, hurtbox)) {
        if (isFatal) {
            data->defeated = true;
            FreezeFrames_OnKill(play, actor);
            DefeatNpc(play, player, actor);
            return;
        }
    } else if (isFatal && (isExplosion || (isRunOver && (Vehicle_GetSpeed() > 22.0f)))) {
        Reactions_Gib(play, player, actor);
    } else if (isFatal && isRunOver) {
        Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
        actor->world.rot.y = Vehicle_GetMoveYaw();
        actor->speed = Vehicle_GetSpeed() * 0.8f;
    } else if (dmgFlags & DMG_FIRE_ARROW) {
        // Fire always kills, but only after a while.
        Reactions_Ignite(play, actor, canDefeat);
    } else if (isFatal && Brawl_IsHeavy(actor)) {
        Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
        Brawl_Throw(player, actor);
    } else if (isFatal && isSlice) {
        SliceNpc(play, player, actor, data, &hitPos);
    } else if (isFatal && isCleave) {
        CleaveNpc(play, player, actor, data, &hitPos);
    } else if (isFatal && Execution_IsEnabled() && Reactions_CanBeDowned(data) &&
               (!Guard_IsGuard(actor) || (Rand_ZeroOne() < GUARD_EXECUTION_CHANCE))) {
        if (canSever && (Rand_ZeroOne() < 0.35f)) {
            data->severRequest = SEVER_ARM;
        }
        Reactions_Down(play, actor);
    } else {
        if (canSever && (Rand_ZeroOne() < (isFatal ? 0.7f : 0.3f))) {
            data->severRequest = isFatal ? SEVER_ANY : SEVER_ARM;
        }
        if (isFatal) {
            Reactions_Die(play, player, actor, dmgFlags);
        } else if (!Guard_Fight(play, actor, true)) {
            Reactions_Panic(play, actor);
        }
    }

    Actor_SetColorFilter(actor, COLORFILTER_COLORFLAG_RED, 255, COLORFILTER_BUFFLAG_OPA, 8);
}

// The flamethrower. Someone who already burns only gets darker, and so do bodies.
void BurnNpc(PlayState* play, Player* player, Actor* actor, Collider* collider) {
    NpcData* data = GetNpcData(actor);

    if (data->state == NPC_STATE_DYING) {
        if (!data->isEaten && (data->charred < 1.0f)) {
            data->burnTimer = MAX(data->burnTimer, 1);
            data->fire = 1.0f;
        }
        return;
    }
    if (data->defeated || (data->burnTimer > 0) || (actor->id == ACTOR_EN_KAKASI) || !IsSafeToAttack(play, player)) {
        return;
    }
    data->wasHit = true;
    data->lastHitFrame = sHitFrame;
    Wanted_AddCrime(actor, false);
    if (Reactions_TakeOver(play, actor, collider)) {
        Reactions_Ignite(play, actor, CanBeKilled());
    }
    Reactions_Alarm(play, player, actor);
}

// Bullets don't wait for someone to recover from the last one, and a headshot always kills.
void ShootNpc(PlayState* play, Player* player, GunHit* hit) {
    Actor* actor = hit->actor;
    NpcData* data = GetNpcData(actor);
    s32 canDefeat = CanBeKilled();
    s32 canSever = Dismember_IsEnabled();
    s32 isFatal;
    s16 yaw = Math_Atan2S(hit->dir.x, hit->dir.z);

    data->wasHit = true;
    data->lastHitFrame = sHitFrame;
    data->damageTaken += (s32)(hit->damage + 0.5f);
    isFatal = canDefeat && (hit->isHead || (data->state == NPC_STATE_DOWNED) ||
                            (data->damageTaken >= (s32)GET_SETTING(double, "npc_health")));

    if (actor->id != ACTOR_EN_KAKASI) {
        Blood_SpawnHit(play, &hit->pos);
        Splatter_Jet(&hit->pos, yaw, (hit->isShotgun || hit->isHeavy) ? 14 : 6, hit->isHeavy ? 17.0f : hit->isShotgun ? 12.0f : 9.0f,
                     2.5f, 7.0f);
        if (hit->isHeavy && data->canBleed) {
            // Out of a big hole in their back
            Splatter_Spray(&hit->pos, 18, 12.0f, 7.0f, 10.0f);
            Splatter_ChunksOf(actor, &hit->pos, 5, 9.0f);
        }
        if (data->canBleed) {
            f32 power = hit->isHeavy ? 1.2f : hit->isShotgun ? CLAMP(hit->count * 0.14f, 0.3f, 1.1f) : 0.35f;

            Splatter_Exit(play, &hit->pos, &hit->dir, hit->isHead ? (power + 0.4f) : power, Flesh_GetType(actor) == FLESH_WOOD);
        }
        Blood_SplashPlayer(play, &hit->pos, hit->isShotgun ? 170.0f : 130.0f, hit->isShotgun ? 3 : 1, 0.9f);
    }
    Wanted_AddCrime(actor, false);

    if (!Reactions_TakeOver(play, actor, hit->col)) {
        if (isFatal) {
            data->defeated = true;
            FreezeFrames_OnKill(play, actor);
            DefeatNpc(play, player, actor);
        }
    } else if (!isFatal) {
        if (!Guard_Fight(play, actor, true)) {
            Reactions_Panic(play, actor);
        }
        Actor_SetColorFilter(actor, COLORFILTER_COLORFLAG_RED, 255, COLORFILTER_BUFFLAG_OPA, 6);
    } else if (hit->isShotgun && !hit->isHead && (hit->count >= 7) && (actor->xyzDistToPlayerSq < SQ(130.0f)) &&
               (Rand_ZeroOne() < 0.5f)) {
        // Point blank
        Reactions_Gib(play, player, actor);
    } else {
        if (hit->isHead) {
            if (canSever) {
                data->severRequest = SEVER_HEAD_BURST;
            }
            if (data->canBleed) {
                Splatter_ChunksOf(actor, &hit->pos, 14, 9.0f);
                Splatter_Spray(&hit->pos, 26, 12.0f, 9.0f, 9.0f);
                Splatter_Jet(&hit->pos, yaw, 14, 15.0f, 4.0f, 10.0f);
                Blood_SplashPlayer(play, &hit->pos, 160.0f, 3, 1.1f);
            }
            Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
        } else if (canSever && (Rand_ZeroOne() < (hit->isHeavy ? 0.85f : hit->isShotgun ? 0.7f : 0.2f))) {
            data->severRequest = SEVER_ANY;
        }
        if (hit->isHeavy) {
            // Nobody stays on their feet.
            Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
            actor->velocity.y = 6.0f;
            actor->speed = 12.5f;
        } else if (hit->isShotgun) {
            Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
            actor->velocity.y = 7.0f;
            actor->speed = CLAMP(hit->count * 1.6f, 5.0f, 13.0f);
        } else {
            Reactions_DieAs(play, player, actor,
                            (Rand_ZeroOne() < 0.6f) ? DEATH_FALL_BACK : (DeathType)(Rand_ZeroOne() * 3.99f));
        }
        actor->world.rot.y = yaw;
    }
    Reactions_Alarm(play, player, actor);
}

RECOMP_HOOK_RETURN("CollisionCheck_AT") void AttackNpcs_PostHitDetection(void) {
    PlayState* play = sHitPlay;
    Player* player = GET_PLAYER(play);
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    for (i = 0; i < sSavedTableCount; i++) {
        sSavedTables[i].actor->colChkInfo.damageTable = sSavedTables[i].damageTable;
    }
    sSavedTableCount = 0;

    Blood_ProcessHits(play, colChkCtx);

    if ((player == NULL) || !IsSafeToAttack(play, player)) {
        return;
    }

    Brawl_ProcessHits(play, player);
    Army_ProcessHits(play);
    Pvp_ProcessHits(play);

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        ColliderElement* elem;

        // This also skips NPCs that were already defeated earlier in this loop.
        if ((col == NULL) || (col->actor == NULL) || Link_IsFriend(col->actor) || !IsAttackable(col->actor, player)) {
            continue;
        }

        elem = GetHitElement(col);
        if ((elem != NULL) && Sprout_IsSprout(elem->acHit->actor)) {
            continue; // It does that by itself.
        }
        if ((elem != NULL) && (elem->acHit->atFlags & AT_TYPE_PLAYER) && (elem->acHitElem->atDmgInfo.damage > 0)) {
            NpcData* data = GetNpcData(col->actor);

            // Whoever the army hits isn't the player's fault.
            Wanted_SetPaused(Army_IsBlast(play, elem->acHit->actor));
            DamageNpc(play, player, col->actor, col, elem);
            Wanted_SetPaused(false);
            if (data->defeated || (data->wasHit && (data->lastHitFrame == sHitFrame))) {
                Reactions_Alarm(play, player, col->actor);
            }
        }
    }
}

RECOMP_HOOK("Interface_DrawCButtonIcons") void AttackNpcs_PreDrawButtonIcons(PlayState* play) {
    Guns_BeforeButtonIcons(play);
}

RECOMP_HOOK_RETURN("Interface_DrawCButtonIcons") void AttackNpcs_PostDrawButtonIcons(void) {
    Guns_AfterButtonIcons();
}

// Shops, houses and other interiors normally disable the B button, and "all" stands for bombs, arrows and other tools.
RECOMP_HOOK("Interface_SetSceneRestrictions") void AttackNpcs_PreSetRestrictions(PlayState* play) {
    sRestrictionsPlay = play;
}

RECOMP_HOOK_RETURN("Interface_SetSceneRestrictions") void AttackNpcs_PostSetRestrictions(void) {
    sRestrictionsPlay->interfaceCtx.restrictions.bButton = 0;
    sRestrictionsPlay->interfaceCtx.restrictions.all = 0;
}
