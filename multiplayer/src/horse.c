#include "modding.h"
#include "horse.h"
#include "share.h"
#include "z64skin.h"
#include "net.h"
#include "recomputils.h"

// Everybody has his own horse, and sees the other one's too. That one is only looked at: it's drawn the way it stands in the
// other game.

RECOMP_IMPORT("*", void actor_set_interpolation_skipped(Actor* actor));

void SkelAnime_GetFrameData(AnimationHeader* animation, s32 frame, s32 limbCount, Vec3s* frameTable);
void Skin_Setup(Skin* skin);
void Skin_Init(GameState* gameState, Skin* skin, SkeletonHeader* skeletonHeader, AnimationHeader* animationHeader);
void Skin_Free(GameState* gameState, Skin* skin);

// From z_en_horse.h, which needs files that aren't here
typedef struct {
    Actor actor;
    s32 action;
    s32 noInputTimer;
    s32 noInputTimerMax;
    s32 type;
    s8 objectSlot;
    Skin skin;
    s32 stateFlags;
    s32 unk_1EC;
    Vec3f lastPos;
    s16 lastYaw;
    s32 curRaceWaypoint;
    s32 boostSpeed;
    s32 playerControlled;
    s32 animIndex;
} RealHorse;

#define TYPE_EPONA 2
#define FLAG_JUMPING (1 << 2)
#define FLAG_INACTIVE (1 << 13)
#define EPONA_SKELETON 0x0600A480
#define SHELL_ACTOR ACTOR_OBJ_SOUND

enum { ANIM_IDLE, ANIM_WHINNY, ANIM_STOP, ANIM_REAR, ANIM_WALK, ANIM_TROT, ANIM_GALLOP, ANIM_LOW_JUMP, ANIM_HIGH_JUMP, ANIMS };

static const u32 sAnims[ANIMS] = {
    0x06006D44, 0x06007468, 0x06005F64, 0x06004DE8, 0x06007D50, 0x060043AC, 0x06002F98, 0x060035B0, 0x06003D38,
};

static Actor* sShells[MAX_PLAYERS];
static Skin sSkins[MAX_PLAYERS];
static u32 sInfos[MAX_PLAYERS];
#define sShell sShells[gPeer]
#define sSkin sSkins[gPeer]
#define sInfo sInfos[gPeer]

static s32 Choose(Actor* shell) {
    s32 i;

    for (i = 0; i < MAX_PLAYERS; i++) {
        if (sShells[i] == shell) {
            gPeer = i;
            return true;
        }
    }
    return false;
}

#define PACK(a, b) (((u32)(u16)(a) << 16) | (u16)(b))
#define HIGH(word) ((s16)((word) >> 16))
#define LOW(word) ((s16)(word))

static u32 FloatWord(f32 value) {
    union { f32 f; u32 w; } both;

    both.f = value;
    return both.w;
}

static f32 WordFloat(u32 word) {
    union { f32 f; u32 w; } both;

    both.w = word;
    return both.f;
}

static s32 IsEpona(Actor* actor) {
    RealHorse* horse = (RealHorse*)actor;

    return (actor != NULL) && (actor->id == ACTOR_EN_HORSE) && (actor->update != NULL) && (actor->init == NULL) &&
           (actor->draw != NULL) && (horse->type == TYPE_EPONA) && !(horse->stateFlags & FLAG_INACTIVE) &&
           (horse->skin.skelAnime.jointTable != NULL) && (horse->animIndex >= 0) && (horse->animIndex < ANIMS);
}

// The one he rides, or else the one that stands around
void Horse_Describe(PlayState* play, Player* player, u32* words) {
    Actor* actor = player->rideActor;
    RealHorse* horse;

    if (!IsEpona(actor)) {
        for (actor = play->actorCtx.actorLists[ACTORCAT_BG].first; actor != NULL; actor = actor->next) {
            if (IsEpona(actor)) {
                break;
            }
        }
    }
    if (actor == NULL) {
        words[ST_HORSE_INFO] = 0;
        words[ST_HORSE_X] = words[ST_X];
        words[ST_HORSE_Y] = words[ST_Y];
        words[ST_HORSE_Z] = words[ST_Z];
        words[ST_HORSE_ROT] = 0;
        return;
    }
    horse = (RealHorse*)actor;
    words[ST_HORSE_X] = FloatWord(actor->world.pos.x);
    words[ST_HORSE_Y] = FloatWord(actor->world.pos.y);
    words[ST_HORSE_Z] = FloatWord(actor->world.pos.z);
    words[ST_HORSE_ROT] = PACK(actor->shape.rot.x, actor->shape.rot.y);
    words[ST_HORSE_INFO] = ((u32)(horse->animIndex + 1) << 24) | ((horse->stateFlags & FLAG_JUMPING) ? 0x10000 : 0) |
                           (u16)CLAMP(horse->skin.skelAnime.curFrame, 0.0f, 1000.0f);
}

static void Horse_Update(Actor* thisx, PlayState* play) {
}

static void Horse_Draw(Actor* thisx, PlayState* play) {
    s32 anim;
    AnimationHeader* header;
    s32 frame;

    if (!Choose(thisx)) {
        return;
    }
    anim = (s32)(sInfo >> 24) - 1;
    frame = sInfo & 0xFFFF;
    if ((anim < 0) || (anim >= ANIMS) || (sSkin.skelAnime.jointTable == NULL)) {
        return;
    }
    header = (AnimationHeader*)sAnims[anim];
    SkelAnime_GetFrameData(header, MIN(frame, Animation_GetLastFrame(header)), sSkin.skelAnime.limbCount,
                           sSkin.skelAnime.jointTable);
    Gfx_SetupDL25_Opa(play->state.gfxCtx);
    func_80138228(thisx, play, &sSkin, NULL, (sInfo & 0x10000) == 0);
}

static void Horse_Destroy(Actor* thisx, PlayState* play) {
    if (Choose(thisx)) {
        Skin_Free(&play->state, &sSkin);
        sShell = NULL;
    }
}

void Horse_Reset(void) {
    bzero(sShells, sizeof(sShells));
}

static void MakeSounds(Actor* actor, s32 anim) {
    static s16 sTimers[MAX_PLAYERS];
    static u8 sLastAnims[MAX_PLAYERS];

    if ((anim == ANIM_REAR) && (sLastAnims[gPeer] != ANIM_REAR)) {
        Actor_PlaySfx(actor, NA_SE_EV_KID_HORSE_NEIGH);
    }
    sLastAnims[gPeer] = anim;
    if ((anim < ANIM_WALK) || (anim > ANIM_GALLOP)) {
        sTimers[gPeer] = 0;
    } else if (--sTimers[gPeer] <= 0) {
        sTimers[gPeer] = (anim == ANIM_WALK) ? 9 : (anim == ANIM_TROT) ? 6 : 4;
        Actor_PlaySfx(actor, (anim == ANIM_WALK) ? NA_SE_EV_KID_HORSE_WALK : NA_SE_EV_KID_HORSE_RUN);
    }
}

void Horse_Show(PlayState* play, u32* words, s32 isHere) {
    s32 anim = (s32)(words[ST_HORSE_INFO] >> 24) - 1;
    s32 slot = OBJECT_SLOT_NONE;
    Vec3f pos;

    if (isHere && (anim >= 0) && (anim < ANIMS)) {
        slot = Friend_FindObject(play, OBJECT_HORSE_LINK_CHILD);
    }
    if (slot <= OBJECT_SLOT_NONE) {
        if (sShell != NULL) {
            sShell->draw = NULL;
            sShell->shape.shadowDraw = NULL;
        }
        return;
    }
    pos.x = WordFloat(words[ST_HORSE_X]);
    pos.y = WordFloat(words[ST_HORSE_Y]);
    pos.z = WordFloat(words[ST_HORSE_Z]);
    if (sShell == NULL) {
        sShell = Actor_Spawn(&play->actorCtx, play, SHELL_ACTOR, pos.x, pos.y, pos.z, 0, 0, 0, 0);
        if (sShell == NULL) {
            return;
        }
        sShell->update = Horse_Update;
        sShell->destroy = Horse_Destroy;
        sShell->room = -1;
        sShell->objectSlot = slot;
        Actor_ChangeCategory(play, &play->actorCtx, sShell, ACTORCAT_BG);
        sShell->flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_DRAW_CULLING_DISABLED;
        Actor_SetScale(sShell, 0.00648f);
        Actor_SetObjectDependency(play, sShell);
        bzero(&sSkin, sizeof(sSkin));
        Skin_Setup(&sSkin);
        Skin_Init(&play->state, &sSkin, (SkeletonHeader*)EPONA_SKELETON, (AnimationHeader*)sAnims[ANIM_IDLE]);
        sShell->draw = NULL;
    }
    if ((sShell->draw == NULL) || (Math_Vec3f_DistXYZ(&pos, &sShell->world.pos) > 300.0f)) {
        sShell->draw = Horse_Draw;
        ActorShape_Init(&sShell->shape, 0.0f, ActorShadow_DrawHorse, 20.0f);
        sShell->shape.shadowAlpha = 255;
        actor_set_interpolation_skipped(sShell);
    }
    sInfo = words[ST_HORSE_INFO];
    sShell->objectSlot = slot;
    sShell->prevPos = sShell->world.pos;
    sShell->world.pos = pos;
    sShell->floorHeight = pos.y;
    sShell->focus.pos = pos;
    sShell->shape.rot.x = HIGH(words[ST_HORSE_ROT]);
    sShell->shape.rot.y = LOW(words[ST_HORSE_ROT]);
    MakeSounds(sShell, anim);
}
