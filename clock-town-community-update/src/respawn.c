#include "flesh.h"
#include "link.h"
#include "recompconfig.h"

// Whether the dead come back.
//
// The game places everyone again whenever an area is loaded. With respawning off, whoever has died is remembered and is
// taken away before anyone can see them, until the three days start over. Bodies can also be remembered: then the person
// is placed as usual, but goes straight back to lying where they died.
//
// People are recognized by who they are and where the game puts them. All of this is gone when the game is closed.

#define MAX_DEAD 600
#define MAX_BODIES 200
#define MAX_PLACED 64 // Bodies in one area, so there is always room for the living
#define MAX_JOINTS 40
#define STILL_TIME 4 // Looked at every fourth update

typedef enum { RESPAWN_ON, RESPAWN_OFF, RESPAWN_OFF_KEEP } RespawnSetting;

typedef struct {
    s16 id;
    s16 params;
    s16 scene;
    Vec3f pos;
} PersonKey;

typedef struct {
    u8 isUsed;
    PersonKey key;
    u32 time;
    u8 known; // See link.h
} DeadPerson;

typedef struct {
    u8 isUsed;
    u8 isSent;
    u8 isFalling;
    u8 hasShadow;
    s8 room;
    u8 tries;
    u8 jointCount;
    s16 objectId;
    PersonKey key;
    Vec3s homeRot;
    u32 time;
    u32 liveUpdate; // When it was last seen in the area
    u32 failedVisit;
    Vec3f pos;
    Vec3f scale;
    Vec3s worldRot;
    Vec3s shapeRot;
    f32 yOffset;
    f32 gravity;
    NpcData data;
    Vec3s joints[MAX_JOINTS];
    u8 known;
    u8 still; // How long he has been lying like that
} Body;
_Static_assert(sizeof(Body) <= (MEM_WORDS * 4), "too long for a message");

static DeadPerson sDead[MAX_DEAD];
static s32 sNextDead;
static Body sBodies[MAX_BODIES];
static s32 sPlaceIndex;

static u32 sUpdates = 1000;
static u32 sVisit = 1;
static s32 sVisitUpdates; // Since the area was loaded
static s32 sIsOver;       // The three days have ended, but the area is still there
static s32 sWasElsewhere = true; // On the title screen or the file selection
static s32 sLastFile = -1;
static s32 sLastCycle;
static s32 sLastDay;

static u32 GetSetting(void) {
    return GET_SETTING(u32, "respawn");
}

s32 Respawn_KeepsBodies(void) {
    return (GetSetting() == RESPAWN_OFF_KEEP) && !sIsOver;
}

// Whether bodies disappear after a few seconds
s32 Respawn_BodiesVanish(void) {
    return (GET_SETTING(u32, "bodies") != 0) && !Respawn_KeepsBodies();
}

// respawn time begin
// Since the first day. Days start at six in the morning.
u32 Respawn_GetTime(void) {
    return (gSaveContext.save.day * 0x10000) + (u16)(gSaveContext.save.time - CLOCK_TIME(6, 0));
}
// respawn time end

// Forgets everything that happened after this moment.
static void Forget(u32 time) {
    s32 i;

    for (i = 0; i < MAX_DEAD; i++) {
        if (sDead[i].time > time) {
            sDead[i].isUsed = false;
        }
    }
    for (i = 0; i < MAX_BODIES; i++) {
        if (sBodies[i].time > time) {
            sBodies[i].isUsed = false;
        }
    }
    Splatter_Forget(time);
    Destruction_Forget(time);
    TreeFire_Forget(time);
}

static void ForgetAll(void) {
    s32 i;

    for (i = 0; i < MAX_DEAD; i++) {
        sDead[i].isUsed = false;
    }
    for (i = 0; i < MAX_BODIES; i++) {
        sBodies[i].isUsed = false;
    }
    Splatter_ForgetAll();
    Destruction_ForgetAll();
    TreeFire_ForgetAll();
}

// The three days start over with the Song of Time and when the moon falls. Loading a save can also go back in time.
static void CheckTime(void) {
    s32 file = gSaveContext.fileNum;
    s32 cycle = gSaveContext.save.saveInfo.playerData.threeDayResetCount;
    s32 day = gSaveContext.save.day;
    s32 hasChanged = false;

    if (gSaveContext.gameMode != GAMEMODE_NORMAL) {
        sWasElsewhere = true;
        return;
    }
    if ((file != sLastFile) || (cycle != sLastCycle)) {
        ForgetAll();
        hasChanged = true;
    } else if (sWasElsewhere || (day < sLastDay)) {
        Forget(Respawn_GetTime());
        hasChanged = day < sLastDay;
    }
    if (hasChanged && (sVisitUpdates > 1)) {
        sIsOver = true; // Those who are still lying here don't count anymore.
    }
    sLastFile = file;
    sLastCycle = cycle;
    sLastDay = day;
    sWasElsewhere = false;
}

// There is only one of these people, wherever they go. Returns 0 for everyone else.
static s16 GetPersonality(s16 id) {
    switch (id) {
        case ACTOR_EN_PM:      // Postman
        case ACTOR_EN_AN:      // Anju
        case ACTOR_EN_NB:      // Her grandmother
        case ACTOR_EN_AL:      // Madame Aroma
        case ACTOR_EN_DT:      // Mayor Dotour
        case ACTOR_EN_TAB:     // Mr. Barten
        case ACTOR_EN_GM:      // Gorman
        case ACTOR_EN_TOTO:    // Toto
        case ACTOR_EN_SUTTARI: // Sakon
        case ACTOR_EN_BAL:     // Tingle
        case ACTOR_EN_MA_YTO:  // Cremia
            return id;
        case ACTOR_EN_MA4: // Romani
        case ACTOR_EN_MA_YTS:
            return ACTOR_EN_MA4;
        default:
            return 0;
    }
}

static s32 IsSamePlace(PersonKey* a, PersonKey* b) {
    return (a->id == b->id) && (a->params == b->params) && (a->scene == b->scene) && (fabsf(a->pos.x - b->pos.x) < 3.0f) &&
           (fabsf(a->pos.y - b->pos.y) < 3.0f) && (fabsf(a->pos.z - b->pos.z) < 3.0f);
}

static s32 IsDead(PersonKey* key) {
    s16 personality = GetPersonality(key->id);
    s32 i;

    for (i = 0; i < MAX_DEAD; i++) {
        if (sDead[i].isUsed && (IsSamePlace(&sDead[i].key, key) ||
                                ((personality != 0) && (GetPersonality(sDead[i].key.id) == personality)))) {
            return true;
        }
    }
    return false;
}

static void GetKey(PlayState* play, Actor* actor, NpcData* data, PersonKey* key) {
    key->id = actor->id;
    key->params = data->spawnParams;
    key->scene = play->sceneId;
    key->pos = data->spawnPos;
}

void Respawn_OnDeath(PlayState* play, Actor* actor) {
    NpcData* data = GetNpcData(actor);
    DeadPerson* dead = NULL;
    s32 i;

    // Guards who were sent after the player have no place of their own to come back to.
    if ((GetSetting() == RESPAWN_ON) || data->isSent || !data->isSeen || data->isRemembered || sIsOver ||
        !Reactions_IsLiving(actor)) {
        return;
    }
    data->isRemembered = true;
    for (i = 0; (i < MAX_DEAD) && (dead == NULL); i++) {
        if (!sDead[i].isUsed) {
            dead = &sDead[i];
        }
    }
    if (dead == NULL) {
        dead = &sDead[sNextDead];
        sNextDead = (sNextDead + 1) % MAX_DEAD;
    }
    dead->isUsed = true;
    dead->time = Respawn_GetTime();
    dead->known = Link_GetKnown();
    GetKey(play, actor, data, &dead->key);
}

static s32 IsLive(Body* body) {
    return (sUpdates - body->liveUpdate) <= 3;
}

static Body* FindBody(PersonKey* key) {
    s32 i;

    for (i = 0; i < MAX_BODIES; i++) {
        if (sBodies[i].isUsed && !sBodies[i].isSent && IsSamePlace(&sBodies[i].key, key)) {
            return &sBodies[i];
        }
    }
    return NULL;
}

s32 Respawn_HasBody(PlayState* play, s16 id, s16 params, Vec3f* home) {
    PersonKey key;

    key.id = id;
    key.params = params;
    key.scene = play->sceneId;
    key.pos = *home;
    return Respawn_KeepsBodies() && (FindBody(&key) != NULL);
}

// A free one, or else the oldest one that isn't in this area
static Body* NewBody(void) {
    Body* oldest = NULL;
    s32 i;

    for (i = 0; i < MAX_BODIES; i++) {
        Body* body = &sBodies[i];

        if (!body->isUsed) {
            return body;
        }
        if (!IsLive(body) && ((oldest == NULL) || (body->time < oldest->time))) {
            oldest = body;
        }
    }
    return oldest;
}

static s32 IsBody(Actor* actor, NpcData* data) {
    return data->defeated && (actor->draw != NULL) && ((data->bomberDraw != NULL) || (data->state == NPC_STATE_DYING));
}

static SkelAnime* GetSkelAnime(Actor* actor, NpcData* data) {
    return (data->bomberDraw != NULL) ? (SkelAnime*)(actor + 1) : data->skelAnime;
}

static void Remember(PlayState* play, Actor* actor, NpcData* data) {
    SkelAnime* skelAnime = GetSkelAnime(actor, data);
    Body* body;
    s32 isNew = data->bodyIndex == 0;
    s32 hasMoved;
    s32 i;

    if (isNew) {
        body = NewBody();
        if ((body == NULL) || (skelAnime == NULL) || (skelAnime->limbCount > MAX_JOINTS)) {
            return;
        }
        body->isUsed = true;
        body->time = Respawn_GetTime();
        body->failedVisit = 0;
        body->known = Link_GetKnown();
        body->still = 0;
        body->isSent = data->isSent;
        body->homeRot = data->spawnRot;
        body->objectId = play->objectCtx.slots[actor->objectSlot].id;
        GetKey(play, actor, data, &body->key);
        data->bodyIndex = (body - sBodies) + 1;
        actor->halfDaysBits = HALFDAYBIT_ALL; // Doesn't get up and leave at nightfall
    } else {
        body = &sBodies[data->bodyIndex - 1];
        body->liveUpdate = sUpdates;
        // Spread out, because there can be a lot of them
        if (((sUpdates + data->bodyIndex) & 3) != 0) {
            return;
        }
    }
    body->liveUpdate = sUpdates;
    hasMoved = isNew || (Math_Vec3f_DistXYZ(&body->pos, &actor->world.pos) > 0.5f) ||
               (body->data.pieceCount != data->pieceCount) || (body->data.isHalved != data->isHalved) ||
               (body->data.isCut != data->isCut) || (body->data.holeState != data->holeState) ||
               (body->data.isEaten != data->isEaten);
    if (!hasMoved) {
        body->still = MIN(body->still + 1, 100);
    } else {
        if (!isNew && (body->still >= STILL_TIME)) {
            body->known = Link_GetKnown(); // Not like that anymore
        }
        body->still = 0;
    }
    body->room = actor->room;
    body->pos = actor->world.pos;
    body->scale = actor->scale;
    body->worldRot = actor->world.rot;
    body->shapeRot = actor->shape.rot;
    body->yOffset = actor->shape.yOffset;
    body->gravity = actor->gravity;
    body->hasShadow = actor->shape.shadowDraw != NULL;
    body->isFalling = Guard_IsFalling(actor);
    body->data = *data;
    body->jointCount = skelAnime->limbCount;
    for (i = 0; i < body->jointCount; i++) {
        body->joints[i] = skelAnime->jointTable[i];
    }
}

// Lets someone who has just been placed lie down exactly like they did before.
static s32 LieDown(PlayState* play, Actor* actor, Body* body) {
    NpcData* data = GetNpcData(actor);
    static NpcData fresh; // Too big for the stack
    SkelAnime* skelAnime;
    s32 i;

    if (body->data.bomberDraw != NULL) {
        fresh = *data;
        fresh.bomberDraw = actor->draw;
        skelAnime = (SkelAnime*)(actor + 1);
    } else {
        if (!Reactions_TakeOver(play, actor, NULL)) {
            return false;
        }
        fresh = *data;
        skelAnime = data->skelAnime;
    }
    if ((skelAnime->jointTable == NULL) || (skelAnime->limbCount != body->jointCount)) {
        return false;
    }

    Flesh_ForgetCut(actor);
    *data = body->data;
    // Everything that points into memory is different now, and so is the time.
    data->skelAnime = fresh.skelAnime;
    data->originalDraw = fresh.originalDraw;
    data->bomberDraw = fresh.bomberDraw;
    data->saved = fresh.saved;
    data->canAnimate = fresh.canAnimate;
    data->animObjectId = fresh.animObjectId;
    data->isSeen = true;
    data->isRemembered = true;
    data->isDoomed = false;
    data->bodyIndex = (body - sBodies) + 1;
    data->lastHitFrame = data->lastBloodFrame = data->lastPieceFrame = data->headFrame = data->bodyFrame = 0;
    data->drawnPieces = 0;
    data->lieOwner = data->lieTouch = data->lieStill = 0;
    data->lieIsSent = data->lieArePiecesSent = data->lieIsWatched = false;
    data->lieAsked = data->lieWait = data->lieSever[0] = data->lieSever[1] = 0;
    if (body->isFalling) {
        // The area was left while he was still falling, so let him fall again.
        data->isRagdoll = false;
        data->timer = data->isHalved ? 19 : 0;
    }
    for (i = 0; i < body->jointCount; i++) {
        skelAnime->jointTable[i] = body->joints[i];
    }
    if (data->bomberDraw != NULL) {
        Decapitate_TakeOver(actor);
    }

    DetachNpcFromPlayer(GET_PLAYER(play), actor);
    actor->world.pos = actor->prevPos = body->pos;
    actor->world.rot = body->worldRot;
    actor->shape.rot = body->shapeRot;
    actor->shape.yOffset = body->yOffset;
    actor->scale = body->scale;
    actor->gravity = body->gravity;
    actor->terminalVelocity = -20.0f;
    actor->floorHeight = body->pos.y;
    actor->room = body->room;
    actor->halfDaysBits = HALFDAYBIT_ALL;
    if (!body->hasShadow) {
        actor->shape.shadowDraw = NULL;
    }
    body->liveUpdate = sUpdates;
    return true;
}

// Someone who died before has been placed again.
static void HandleDead(PlayState* play, Actor* actor, NpcData* data) {
    PersonKey key;
    Body* body;

    if (Respawn_KeepsBodies()) {
        GetKey(play, actor, data, &key);
        body = FindBody(&key);
        if ((body != NULL) && !IsLive(body)) {
            if (actor->draw == NULL) {
                return; // Still getting ready
            }
            if (LieDown(play, actor, body)) {
                return;
            }
            body->failedVisit = sVisit;
        }
    }
    data->isDoomed = false;
    data->defeated = true;
    HideNpc(play, GET_PLAYER(play), actor);
}

// Has to come before anyone new is drawn, and before they do anything
void Respawn_Check(PlayState* play) {
    s32 setting = GetSetting();
    s32 category;

    if ((GET_PLAYER(play) == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL)) {
        return;
    }
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            NpcData* data;

            if ((actor->init != NULL) || (actor->update == NULL) || !IsPerson(actor)) {
                continue;
            }
            data = GetNpcData(actor);
            if (!data->isSeen) {
                PersonKey key;

                data->isSeen = true;
                data->spawnPos = actor->home.pos;
                data->spawnRot = actor->home.rot;
                data->spawnParams = actor->params;
                if ((setting == RESPAWN_ON) || data->isSent || data->defeated || sIsOver) {
                    continue;
                }
                GetKey(play, actor, data, &key);
                data->isDoomed = IsDead(&key);
            }
            if (data->isDoomed) {
                HandleDead(play, actor, data);
            }
        }
    }
}

void Respawn_PreUpdate(PlayState* play) {
    sUpdates++;
    sVisitUpdates++;
    CheckTime();
    Respawn_Check(play);
}

// Bodies of people the game hasn't placed this time, such as guards who were sent, or someone who only works at night
static void PlaceMissing(PlayState* play, s32 liveCount) {
    Body* body = &sBodies[sPlaceIndex];
    Actor* actor;

    sPlaceIndex = (sPlaceIndex + 1) % MAX_BODIES;
    if (!body->isUsed || (body->key.scene != play->sceneId) || IsLive(body) || (body->failedVisit == sVisit) ||
        ((body->room >= 0) && (body->room != play->roomCtx.curRoom.num)) || (liveCount >= MAX_PLACED) ||
        (play->actorCtx.totalLoadedActors > 200)) {
        return;
    }
    // Others may not be ready for being placed at any time.
    if ((body->key.id == ACTOR_EN_INVADEPOH) || (body->key.id == ACTOR_EN_CNE_01)) { // See townsfolk.c for the latter
        body->failedVisit = sVisit;
        return;
    }
    if (body->isSent) {
        if (Wanted_HasGuard(play, &body->key.pos)) {
            body->isUsed = false; // Another player has already told about him.
            return;
        }
        if (!Wanted_LoadGuardModel(play)) {
            if (++body->tries > 40) {
                body->tries = 0;
                body->failedVisit = sVisit; // No room for him here
            }
            return;
        }
        actor = Wanted_SpawnGuard(play, &body->key.pos, body->homeRot.y);
    } else {
        s32 slot = Object_GetSlot(&play->objectCtx, body->objectId);

        // Only if the area has loaded what they look like
        if ((slot <= OBJECT_SLOT_NONE) || !Object_IsLoaded(&play->objectCtx, slot)) {
            body->failedVisit = sVisit;
            return;
        }
        actor = Actor_Spawn(&play->actorCtx, play, body->key.id, body->key.pos.x, body->key.pos.y, body->key.pos.z,
                            body->homeRot.x, body->homeRot.y, body->homeRot.z, body->key.params);
    }
    body->tries = 0;
    if ((actor == NULL) || (actor->update == NULL)) {
        body->failedVisit = sVisit; // Not at this time of the story
        return;
    }
    if ((actor->init != NULL) || (actor->draw == NULL) || !LieDown(play, actor, body)) {
        body->failedVisit = sVisit;
        Actor_Kill(actor);
        actor->draw = NULL;
    }
}

void Respawn_PostUpdate(PlayState* play) {
    s32 count = 0;
    s32 category;

    if ((GET_PLAYER(play) == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL)) {
        return;
    }
    if (!Respawn_KeepsBodies() || sIsOver) {
        return;
    }
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            NpcData* data;

            if ((actor->init != NULL) || (actor->update == NULL) || !IsPerson(actor)) {
                continue;
            }
            data = GetNpcData(actor);
            if (IsBody(actor, data)) {
                Remember(play, actor, data);
                count++;
            }
        }
    }
    if ((sVisitUpdates > 20) && (play->roomCtx.status == 0) && (play->transitionTrigger == TRANS_TRIGGER_OFF) &&
        (play->transitionMode == TRANS_MODE_OFF)) {
        s32 i;

        // All of them within a second
        for (i = 0; i < 10; i++) {
            PlaceMissing(play, count);
        }
    }
}

// The body is about to be cleared away for good.
void Respawn_RemoveBody(Actor* actor) {
    NpcData* data = GetNpcData(actor);

    if (data->bodyIndex != 0) {
        sBodies[data->bodyIndex - 1].isUsed = false;
        data->bodyIndex = 0;
    }
}

// For those who are somewhere else, see link.h

void Respawn_Tell(void) {
    static Body sNews; // Too big for the stack
    s32 i;

    if (GetSetting() == RESPAWN_ON) {
        return;
    }
    for (i = 0; i < MAX_DEAD; i++) {
        if (sDead[i].isUsed && Link_CanTell(sDead[i].known)) {
            sDead[i].known |= gLinkTell;
            Link_Tell(MEM_DEAD, sDead[i].time, &sDead[i], sizeof(DeadPerson));
        }
    }
    if (!Respawn_KeepsBodies()) {
        return;
    }
    for (i = 0; i < MAX_BODIES; i++) {
        Body* body = &sBodies[i];

        if (!body->isUsed || !Link_CanTell(body->known) || (IsLive(body) && (body->still < STILL_TIME))) {
            continue;
        }
        body->known |= gLinkTell;
        sNews = *body;
        // Where things are in memory means nothing to them. Only whether this one is there matters.
        sNews.data.bomberDraw = (body->data.bomberDraw != NULL) ? (ActorFunc)1 : NULL;
        sNews.data.skelAnime = NULL;
        sNews.data.originalDraw = NULL;
        bzero(&sNews.data.saved, sizeof(sNews.data.saved));
        Link_Tell(MEM_BODY, body->time, &sNews, sizeof(Body));
    }
}

// Someone who is in the area right now
static s32 IsPresent(PlayState* play, PersonKey* key) {
    Actor* actor;
    s32 i;

    if (key->scene != play->sceneId) {
        return false;
    }
    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if ((actor->id == key->id) && (Math_Vec3f_DistXYZ(&actor->home.pos, &key->pos) < 3.0f)) {
                return true;
            }
        }
    }
    return false;
}

static void LearnBody(PlayState* play, Body* news) {
    Body* body = NULL;
    s32 i;

    // The link takes care of those who are here.
    if ((news->jointCount > MAX_JOINTS) || IsPresent(play, &news->key)) {
        return;
    }
    if (!news->isSent) {
        body = FindBody(&news->key);
    } else {
        for (i = 0; i < MAX_BODIES; i++) {
            if (sBodies[i].isUsed && sBodies[i].isSent && IsSamePlace(&sBodies[i].key, &news->key)) {
                body = &sBodies[i];
            }
        }
    }
    if (body == NULL) {
        body = NewBody();
    }
    if ((body == NULL) || (body->isUsed && IsLive(body))) {
        return;
    }
    *body = *news;
    body->isUsed = true;
    body->liveUpdate = sUpdates - 100;
    body->failedVisit = 0;
    body->tries = 0;
    body->known = 0xFF;
}

void Respawn_Learn(PlayState* play, MemoryKind kind, void* data, s32 bytes) {
    if ((kind == MEM_BODY) && MEM_IS(Body, bytes)) {
        LearnBody(play, data);
    } else if ((kind == MEM_DEAD) && MEM_IS(DeadPerson, bytes)) {
        DeadPerson* news = data;
        DeadPerson* dead = NULL;
        s32 i;

        for (i = 0; i < MAX_DEAD; i++) {
            if (sDead[i].isUsed && IsSamePlace(&sDead[i].key, &news->key)) {
                return;
            }
            if (!sDead[i].isUsed && (dead == NULL)) {
                dead = &sDead[i];
            }
        }
        if (dead == NULL) {
            dead = &sDead[sNextDead];
            sNextDead = (sNextDead + 1) % MAX_DEAD;
        }
        *dead = *news;
        dead->isUsed = true;
        dead->known = 0xFF;
    }
}

void Respawn_MarkKnown(u8 set, u8 clear) {
    s32 i;

    for (i = 0; i < MAX_DEAD; i++) {
        LINK_MARK(sDead[i].known, set, clear);
    }
    for (i = 0; i < MAX_BODIES; i++) {
        LINK_MARK(sBodies[i].known, set, clear);
    }
}

// We join someone else's game, and leave behind what we did on our own.
void Respawn_ForgetElsewhere(s32 scene) {
    s32 i;

    for (i = 0; i < MAX_DEAD; i++) {
        if (sDead[i].key.scene != scene) {
            sDead[i].isUsed = false;
        }
    }
    for (i = 0; i < MAX_BODIES; i++) {
        if (!IsLive(&sBodies[i])) {
            sBodies[i].isUsed = false;
        }
    }
}

void Respawn_OnPlayDestroy(void) {
    sVisit++;
    sVisitUpdates = 0;
    sIsOver = false;
    sUpdates += 100; // Nobody is here anymore
}
