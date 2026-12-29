#include "attack_all_npcs.h"

// The balls of the juggling twins. The game moves them along with the twins, so when one of them stops because he runs or
// dies, his balls would hang in the air forever. Here they fall, bounce and stay on the ground until he picks them up.

// The part of the game's actor that matters here
typedef struct {
    Vec3f pos;
    s16 color;
    s16 time; // 0 to 191
} AirBall;

typedef struct {
    Actor actor;
    SkelAnime skelAnime;
    void* actionFunc;
    ColliderCylinder collider;
    u8 activity; // 1 is juggling, and 0 is not here
    UNK_TYPE1 unk_1D9[0x2B];
    Vec3f throwPos; // 0x204
    Vec3f catchPos;
    Vec3f otherThrowPos;
    Vec3f otherCatchPos;
    AirBall balls[4]; // 0x234
    UNK_TYPE1 unk_274[0xDC];
    u8 unused[4]; // 0x350
    UNK_TYPE1 unk_354[0x24];
} Juggler; // 0x378

_Static_assert(offsetof(Juggler, activity) == 0x1D8, "Juggler");
_Static_assert(offsetof(Juggler, balls) == 0x234, "Juggler");
_Static_assert(offsetof(Juggler, unused) == 0x350, "Juggler");
_Static_assert(sizeof(Juggler) == 0x378, "Juggler");

#define BALL_DL ((Gfx*)0x0600BCC8)
#define TWIN(actor) ((actor)->params & 3)

#define BALLS 4 // Everyone has his own.
#define MAX_LOOSE 24
#define BALL_SIZE 4.0f
#define HAS_JUGGLED(ja) ((ja)->unused[0])
#define HAS_DROPPED(ja) ((ja)->unused[1])

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    u8 isUsed;
    u8 isResting;
    u8 color;
    u8 owner;
} LooseBall;

static LooseBall sLoose[MAX_LOOSE];
static s32 sNextLoose;
static PlayState* sPlay;
static u32 sFrame;

static void AddLoose(Vec3f* pos, Vec3f* velocity, s32 color, s32 owner) {
    LooseBall* ball = &sLoose[sNextLoose];

    sNextLoose = (sNextLoose + 1) % MAX_LOOSE;
    ball->pos = *pos;
    ball->velocity = *velocity;
    ball->velocity.x += Rand_CenteredFloat(1.6f);
    ball->velocity.z += Rand_CenteredFloat(1.6f);
    ball->color = color;
    ball->owner = owner;
    ball->isResting = false;
    ball->isUsed = true;
}

// The same two arcs as in the game: from this twin to the other one, and back.
static void DropAll(Juggler* ja) {
    s32 i;

    for (i = 0; i < BALLS; i++) {
        AirBall* ball = &ja->balls[i];
        s16 time = ball->time;
        Vec3f* from = &ja->throwPos;
        Vec3f* to = &ja->otherCatchPos;
        Vec3f pos = ball->pos;
        Vec3f velocity = { 0.0f, 1.5f, 0.0f };

        if ((time >= 19) && (time < 83)) {
            velocity.x = (to->x - from->x) / 65.0f;
            velocity.y = ((to->y - from->y) / 65.0f) - (0.2272f * ((time - 18) - 32.5f));
            velocity.z = (to->z - from->z) / 65.0f;
        } else if (time >= 103) {
            from = &ja->otherThrowPos;
            to = &ja->catchPos;
            velocity.x = (to->x - from->x) / 89.0f;
            velocity.y = ((to->y - from->y) / 89.0f) - (0.1616f * ((time - 102) - 44.5f));
            velocity.z = (to->z - from->z) / 89.0f;
        } else {
            pos = (time < 19) ? ja->throwPos : ja->otherThrowPos; // In someone's hand
        }
        AddLoose(&pos, &velocity, ball->color, TWIN(&ja->actor));
    }
}

static s32 IsJuggling(Juggler* ja) {
    NpcData* data = GetNpcData(&ja->actor);

    return (ja->actor.update != NULL) && (ja->activity == 1) && !data->defeated && (data->state == NPC_STATE_NORMAL);
}

static s32 HasPartner(PlayState* play, Juggler* ja) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_EN_JA) && (actor != &ja->actor) && IsJuggling((Juggler*)actor)) {
            return true;
        }
    }
    return false;
}

static void Move(PlayState* play, LooseBall* ball) {
    Vec3f next;
    Vec3f hit;
    Vec3f n;
    CollisionPoly* poly;
    s32 isDrawn;
    s32 bgId;
    f32 into;

    ball->velocity.y = MAX(ball->velocity.y - 1.0f, -20.0f);
    next.x = ball->pos.x + ball->velocity.x;
    next.y = ball->pos.y + ball->velocity.y;
    next.z = ball->pos.z + ball->velocity.z;
    if (!Surface_LineTest(play, &ball->pos, &next, &hit, &poly, &bgId, false, &isDrawn)) {
        ball->pos = next;
        if (ball->pos.y < (BGCHECK_Y_MIN + 100.0f)) {
            ball->isUsed = false;
        }
        return;
    }
    CollisionPoly_GetNormalF(poly, &n.x, &n.y, &n.z);
    into = (ball->velocity.x * n.x) + (ball->velocity.y * n.y) + (ball->velocity.z * n.z);
    ball->velocity.x = (ball->velocity.x - (n.x * into * 1.55f)) * 0.86f;
    ball->velocity.y = (ball->velocity.y - (n.y * into * 1.55f)) * 0.86f;
    ball->velocity.z = (ball->velocity.z - (n.z * into * 1.55f)) * 0.86f;
    ball->pos.x = hit.x + (n.x * 0.5f);
    ball->pos.y = hit.y + (n.y * 0.5f);
    ball->pos.z = hit.z + (n.z * 0.5f);
    if ((n.y > 0.85f) && (into > -2.2f) && ((SQ(ball->velocity.x) + SQ(ball->velocity.z)) < 0.3f)) {
        ball->isResting = true;
    }
}

void Juggling_PostUpdate(PlayState* play) {
    Actor* actor;
    s32 i;

    if ((sPlay != play) || (play->gameplayFrames < sFrame)) {
        for (i = 0; i < MAX_LOOSE; i++) {
            sLoose[i].isUsed = false; // Another area
        }
    }
    sPlay = play;
    sFrame = play->gameplayFrames;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        Juggler* ja = (Juggler*)actor;
        s32 canJuggle;

        if ((actor->id != ACTOR_EN_JA) || (ja->activity != 1)) {
            continue;
        }
        canJuggle = IsJuggling(ja) && HasPartner(play, ja);
        if (canJuggle && HAS_DROPPED(ja)) {
            // Everyone has calmed down
            for (i = 0; i < MAX_LOOSE; i++) {
                if (sLoose[i].owner == TWIN(actor)) {
                    sLoose[i].isUsed = false;
                }
            }
            for (i = 0; i < BALLS; i++) {
                ja->balls[i].time = i * 48;
            }
            HAS_DROPPED(ja) = false;
        }
        if (canJuggle) {
            HAS_JUGGLED(ja) = true;
            continue;
        }
        if (!HAS_DROPPED(ja)) {
            // Not from someone who was already dead when Link got here
            if (HAS_JUGGLED(ja)) {
                DropAll(ja);
            }
            HAS_DROPPED(ja) = true;
        }
        for (i = 0; i < BALLS; i++) {
            ja->balls[i].time = 0; // The game doesn't draw these.
        }
        if (GetNpcData(actor)->defeated) {
            ja->activity = 2; // Nothing in his hands either
        }
    }

    for (i = 0; i < MAX_LOOSE; i++) {
        if (sLoose[i].isUsed && !sLoose[i].isResting) {
            Move(play, &sLoose[i]);
        }
    }
}

void Juggling_Draw(PlayState* play) {
    static Color_RGB8 sColors[BALLS] = { { 0, 0, 255 }, { 255, 0, 0 }, { 0, 0, 255 }, { 255, 255, 0 } };
    s32 slot = Object_GetSlot(&play->objectCtx, OBJECT_BOJ);
    void* object;
    s32 isReady = false;
    s32 i;

    if ((sPlay != play) || (slot <= OBJECT_SLOT_NONE) || !Object_IsLoaded(&play->objectCtx, slot)) {
        return;
    }
    object = play->objectCtx.slots[slot].segment;

    OPEN_DISPS(play->state.gfxCtx);
    for (i = 0; i < MAX_LOOSE; i++) {
        LooseBall* ball = &sLoose[i];

        if (!ball->isUsed) {
            continue;
        }
        if (!isReady) {
            isReady = true;
            Gfx_SetupDL25_Opa(play->state.gfxCtx);
            gSPSegment(POLY_OPA_DISP++, 0x06, object);
            Matrix_Push();
        }
        Matrix_Translate(ball->pos.x, ball->pos.y + BALL_SIZE, ball->pos.z, MTXMODE_NEW);
        Matrix_Mult(&play->billboardMtxF, MTXMODE_APPLY);
        Matrix_Scale(0.01f, 0.01f, 0.01f, MTXMODE_APPLY);
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sColors[ball->color % BALLS].r, sColors[ball->color % BALLS].g,
                        sColors[ball->color % BALLS].b, 255);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, BALL_DL);
    }
    if (isReady) {
        Matrix_Pop();
    }
    CLOSE_DISPS(play->state.gfxCtx);
}
