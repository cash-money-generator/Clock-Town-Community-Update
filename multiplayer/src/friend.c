#include "modding.h"
#include "global.h"
#include "recomputils.h"
#include "recompconfig.h"
#include "net.h"
#include "menu.h"
#include "world.h"
#include "share.h"
#include "looks.h"
#include "chat.h"
#include "goods.h"
#include "horse.h"
#include "maps.h"

// Shows the other player. Everybody's own Link stays exactly as it is in the normal game: he is only looked at here, and
// what the other game says about its own Link is drawn as a second one.

RECOMP_IMPORT(".", void coop_send(u32* words));
RECOMP_IMPORT(".", s32 coop_play(u32* words, s32 peer));
RECOMP_IMPORT(".", void coop_info(u32* info, s32 peer));

RECOMP_IMPORT("*", void actor_set_interpolation_skipped(Actor* actor));

extern Gfx** sPlayerDListGroups[PLAYER_MODELTYPE_MAX];
void func_801229FC(Player* player);
void* ZeldaArena_Malloc(size_t size);

// An actor that does nothing by itself, to have a place in the area
#define SHELL_ACTOR ACTOR_OBJ_SOUND
#define MASK_OBJECT_SIZE 0x3800

// What can be passed on without the rest of what belongs to it
#define SAFE_FLAGS1 PLAYER_STATE1_8000000                     // swimming
#define SAFE_FLAGS3 (PLAYER_STATE3_1000 | PLAYER_STATE3_8000) // rolling as a Goron, swimming fast as a Zora

extern PlayerAnimationHeader gPlayerAnim_pn_kakku;
extern PlayerAnimationHeader gPlayerAnim_pn_kakkufinish;
extern PlayerAnimationHeader gPlayerAnim_pn_rakkafinish;
extern PlayerAnimationHeader gPlayerAnim_pn_batabata;

// The flowers in a Deku Scrub's hands. The game only shows them during these animations, and gets their size from how far
// along those are. They fit in the parts of the flags that nobody looked at before.
static PlayerAnimationHeader* sFlights[] = { NULL, &gPlayerAnim_pn_kakku, &gPlayerAnim_pn_kakkufinish,
                                             &gPlayerAnim_pn_rakkafinish, &gPlayerAnim_pn_batabata };
#define FLIGHT_FRAME_MAX 0x3FF // In quarters
#define FLIGHT_CLOSED 0x8000
#define IS_DEAD 0x10000 // In the first flags as well

// Everything here is about one of the others at a time: the one with this number.
s32 gPeer;

static Actor* sShells[MAX_PLAYERS];
static Player sFriends[MAX_PLAYERS];
static u32 sAllWords[MAX_PLAYERS][ST_WORDS];
static s32 sAreShown[MAX_PLAYERS];
static void* sMaskSegments[MAX_PLAYERS];
static Actor* sAllHeld[MAX_PLAYERS]; // What the other one carries, in our game
#define sShell sShells[gPeer]
#define sFriend sFriends[gPeer]
#define sWords sAllWords[gPeer]
#define sIsShown sAreShown[gPeer]
#define sMaskSegment sMaskSegments[gPeer]
#define sHeld sAllHeld[gPeer]

static s32 sTicksHere; // since this area was loaded
u32 gInfo[INFO_WORDS];
u32 gPeerInfo[MAX_PLAYERS][INFO_WORDS];

Player* Friend_Get(s32 peer) {
    return &sFriends[peer];
}

s32 Friend_IsHere(s32 peer) {
    return sAreShown[peer] && (sShells[peer] != NULL);
}

static s32 FindPeer(Actor* shell) {
    s32 i;

    for (i = 0; i < MAX_PLAYERS; i++) {
        if ((sShells[i] == shell) && (shell != NULL)) {
            return i;
        }
    }
    return -1;
}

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

#define PACK(a, b) (((u32)(u16)(a) << 16) | (u16)(b))
#define HIGH(word) ((s16)((word) >> 16))
#define LOW(word) ((s16)(word))
#define BYTE(word, n) ((u8)((word) >> (24 - ((n) * 8))))
#define PACK_BYTES(a, b, c, d) (((u32)(u8)(a) << 24) | ((u32)(u8)(b) << 16) | ((u32)(u8)(c) << 8) | (u8)(d))

// ---- Our own Link ----

static s32 IsAlive(PlayState* play, Actor* wanted) {
    s32 i;
    Actor* actor;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if (actor == wanted) {
                return actor->update != NULL;
            }
        }
    }
    return false;
}

#define LET_GO_TICKS 40

// What our Link carries, and for a while after that how he threw it
static void DescribeHeld(PlayState* play, Player* player, u32* words) {
    static Actor* sCarried;
    static u32 sLast[5];
    static s32 sTicks;
    Actor* held = (player->stateFlags1 & PLAYER_STATE1_CARRYING_ACTOR) ? player->heldActor : NULL;
    s32 i;

    if ((held != NULL) && IsAlive(play, held)) {
        sCarried = held;
        sTicks = LET_GO_TICKS;
        sLast[0] = PACK(held->id, held->params);
        sLast[1] = PACK((s16)held->home.pos.x, (s16)held->home.pos.y);
        sLast[2] = PACK((s16)held->home.pos.z, held->shape.rot.y);
        sLast[3] = 0;
        sLast[4] = HELD_CARRIED;
    } else if (sLast[4] == HELD_CARRIED) {
        sLast[4] = HELD_LET_GO;
        if ((sCarried != NULL) && IsAlive(play, sCarried)) {
            sLast[2] = PACK(HIGH(sLast[2]), sCarried->world.rot.y);
            sLast[3] = PACK((s16)(CLAMP(sCarried->speed, -100.0f, 100.0f) * 256.0f),
                            (s16)(CLAMP(sCarried->velocity.y, -100.0f, 100.0f) * 256.0f));
        }
        sCarried = NULL;
    } else if ((sTicks > 0) && (--sTicks == 0)) {
        sLast[0] = 0;
    }
    for (i = 0; i < 5; i++) {
        words[ST_HELD + i] = sLast[i];
    }
}

static u32 DescribeFlight(Player* player) {
    u32 flight;

    if (player->transformation != PLAYER_FORM_DEKU) {
        return 0;
    }
    for (flight = 1; flight < ARRAY_COUNT(sFlights); flight++) {
        if (player->skelAnime.animation == sFlights[flight]) {
            return (flight << 10) | (u32)CLAMP(player->skelAnime.curFrame * 4.0f, 0.0f, (f32)FLIGHT_FRAME_MAX) |
                   ((player->actor.velocity.y < -6.0f) ? FLIGHT_CLOSED : 0);
        }
    }
    return 0;
}

static void FillFlight(Player* this, u32* words) {
    u32 flight = (words[ST_FLAGS1] >> 10) & 7;

    if ((this->transformation != PLAYER_FORM_DEKU) || (flight >= ARRAY_COUNT(sFlights))) {
        flight = 0;
    }
    this->skelAnime.animation = sFlights[flight];
    this->skelAnime.curFrame = (words[ST_FLAGS1] & FLIGHT_FRAME_MAX) * 0.25f;
    this->unk_B8A = HIGH(words[ST_FLAGS3]);
}

static void Describe(PlayState* play, Player* player, u32* words) {
    s16* joints = (s16*)player->skelAnime.jointTable;
    s32 i;

    words[ST_SCENE] = play->sceneId;
    words[ST_X] = FloatWord(player->actor.world.pos.x);
    words[ST_Y] = FloatWord(player->actor.world.pos.y);
    words[ST_Z] = FloatWord(player->actor.world.pos.z);
    words[ST_ROT_XY] = PACK(player->actor.shape.rot.x, player->actor.shape.rot.y);
    words[ST_ROT_Z_HEAD_X] = PACK(player->actor.shape.rot.z, player->headLimbRot.x);
    words[ST_HEAD_YZ] = PACK(player->headLimbRot.y, player->headLimbRot.z);
    words[ST_UPPER_XY] = PACK(player->upperLimbRot.x, player->upperLimbRot.y);
    words[ST_UPPER_Z_TWIST] = PACK(player->upperLimbRot.z, player->upperLimbYawSecondary);
    words[ST_ROLL] = PACK(player->unk_B86[0], player->unk_AAA);
    for (i = 0; i < (PLAYER_LIMB_MAX * 3) / 2; i++) {
        words[ST_JOINTS + i] = PACK(joints[i * 2], joints[(i * 2) + 1]);
    }
    words[ST_SCALE_X] = FloatWord(player->actor.scale.x);
    words[ST_SCALE_Y] = FloatWord(player->actor.scale.y);
    words[ST_SCALE_Z] = FloatWord(player->actor.scale.z);
    words[ST_Y_OFFSET] = FloatWord(player->actor.shape.yOffset);
    words[ST_HIP_OFFSET] = FloatWord(player->unk_AB8);
    words[ST_SPEED] = FloatWord(player->actor.speed);
    words[ST_FLOOR] = FloatWord(player->actor.floorHeight);
    words[ST_FACE] = PACK(GET_APPEARANCE_FROM_JOINT_TABLE(player->skelAnime.jointTable),
                          (player->skelAnime.movementFlags << 8) | (player->actor.shape.face & 7));
    words[ST_MODEL] =
        PACK_BYTES(player->transformation, player->currentMask, player->leftHandType, player->rightHandType);
    words[ST_EQUIP] = PACK_BYTES(player->sheathType, player->currentShield, GET_CUR_EQUIP_VALUE(EQUIP_TYPE_SWORD),
                                 (player->actor.draw == NULL) || (player->stateFlags2 & PLAYER_STATE2_20000000));
    words[ST_FLAGS1] = (player->stateFlags1 & SAFE_FLAGS1) | DescribeFlight(player) |
                       ((player->stateFlags1 & PLAYER_STATE1_DEAD) ? IS_DEAD : 0);
    words[ST_FLAGS3] = (player->stateFlags3 & SAFE_FLAGS3) | ((u32)(u16)player->unk_B8A << 16); // How far the flowers turned
    DescribeHeld(play, player, words);
    Horse_Describe(play, player, words);
}

// ---- The other one ----

// Nothing that comes from outside is trusted: these end up as places in tables.
static s32 IsSane(u32 word, f32 most) {
    // Told by its bits, because the compiler may assume that every float is a number.
    if ((word & 0x7F800000) == 0x7F800000) {
        return false;
    }
    return fabsf(WordFloat(word)) < most;
}

static s32 CheckWords(u32* words) {
    s32 i;

    if ((BYTE(words[ST_MODEL], 0) >= PLAYER_FORM_MAX) || (BYTE(words[ST_MODEL], 1) >= PLAYER_MASK_MAX) ||
        (BYTE(words[ST_EQUIP], 1) > PLAYER_SHIELD_MIRROR_SHIELD) ||
        (BYTE(words[ST_EQUIP], 2) > EQUIP_VALUE_SWORD_GILDED)) {
        return false;
    }
    for (i = ST_X; i <= ST_Z; i++) {
        if (!IsSane(words[i], 32000.0f)) {
            return false;
        }
    }
    for (i = ST_SCALE_X; i < ST_FLOATS_END; i++) {
        if (!IsSane(words[i], (i <= ST_SCALE_Z) ? 0.1f : 40000.0f)) {
            return false;
        }
    }
    return true;
}

static u8 LimitType(u8 type, u8 first, u8 last) {
    return ((type >= first) && (type <= last)) ? type : first;
}

// The hands' poses are places in tables too.
static u16 LimitAppearance(u16 appearance) {
    s32 eyes = appearance & 0xF;
    s32 mouth = (appearance >> 4) & 0xF;
    s32 rightHand = (appearance >> 8) & 0xF;

    if (eyes > PLAYER_EYES_MAX) {
        appearance &= ~0xF;
    }
    if (mouth > PLAYER_MOUTH_MAX) {
        appearance &= ~0xF0;
    }
    if (rightHand > 2) {
        appearance &= ~0xF00;
    }
    return appearance;
}

static void Friend_Fill(PlayState* play, Actor* shell) {
    Player* player = GET_PLAYER(play);
    Player* this = &sFriend;
    u32* words = sWords;
    s16* joints = (s16*)ALIGN16((uintptr_t)this->jointTableBuffer);
    s32 form = BYTE(words[ST_MODEL], 0);
    s32 i;

    shell->shape.rot.x = HIGH(words[ST_ROT_XY]);
    shell->shape.rot.y = LOW(words[ST_ROT_XY]);
    shell->shape.rot.z = HIGH(words[ST_ROT_Z_HEAD_X]);
    shell->world.rot.y = shell->shape.rot.y;
    shell->scale.x = WordFloat(words[ST_SCALE_X]);
    shell->scale.y = WordFloat(words[ST_SCALE_Y]);
    shell->scale.z = WordFloat(words[ST_SCALE_Z]);
    shell->shape.yOffset = WordFloat(words[ST_Y_OFFSET]);
    shell->speed = WordFloat(words[ST_SPEED]);
    shell->floorHeight = WordFloat(words[ST_FLOOR]);
    shell->shape.face = LOW(words[ST_FACE]) & 7;
    shell->focus.pos = shell->world.pos;
    shell->focus.pos.y += 44.0f;

    this->transformation = form;
    // The table with every form's measures isn't known by name, but our own Link points into it.
    this->ageProperties = player->ageProperties + (form - player->transformation);
    shell->shape.shadowScale = this->ageProperties->shadowScale;
    this->currentMask = BYTE(words[ST_MODEL], 1);
    this->leftHandType = LimitType(BYTE(words[ST_MODEL], 2), PLAYER_MODELTYPE_LH_OPEN, PLAYER_MODELTYPE_LH_BOTTLE);
    this->rightHandType = LimitType(BYTE(words[ST_MODEL], 3), PLAYER_MODELTYPE_RH_OPEN, PLAYER_MODELTYPE_RH_HOOKSHOT);
    this->sheathType = LimitType(BYTE(words[ST_EQUIP], 0), PLAYER_MODELTYPE_SHEATH_12, PLAYER_MODELTYPE_SHEATH_15);
    this->currentShield = BYTE(words[ST_EQUIP], 1);
    this->leftHandDLists = &sPlayerDListGroups[this->leftHandType][form * 2];
    this->rightHandDLists = &sPlayerDListGroups[this->rightHandType][form * 2];
    this->sheathDLists = &sPlayerDListGroups[this->sheathType][form * 2];
    this->waistDLists = &sPlayerDListGroups[PLAYER_MODELTYPE_WAIST][form * 2];
    this->headLimbRot.x = LOW(words[ST_ROT_Z_HEAD_X]);
    this->headLimbRot.y = HIGH(words[ST_HEAD_YZ]);
    this->headLimbRot.z = LOW(words[ST_HEAD_YZ]);
    this->upperLimbRot.x = HIGH(words[ST_UPPER_XY]);
    this->upperLimbRot.y = LOW(words[ST_UPPER_XY]);
    this->upperLimbRot.z = HIGH(words[ST_UPPER_Z_TWIST]);
    this->upperLimbYawSecondary = LOW(words[ST_UPPER_Z_TWIST]);
    this->unk_B86[0] = HIGH(words[ST_ROLL]);
    this->unk_AAA = LOW(words[ST_ROLL]);
    this->unk_AB8 = WordFloat(words[ST_HIP_OFFSET]);
    this->speedXZ = shell->speed;
    this->stateFlags1 = words[ST_FLAGS1] & SAFE_FLAGS1;
    if (words[ST_FLAGS1] & IS_DEAD) {
        this->stateFlags1 |= PLAYER_STATE1_DEAD;
    }
    this->stateFlags3 = words[ST_FLAGS3] & SAFE_FLAGS3;
    FillFlight(this, words);
    this->csAction = PLAYER_CSACTION_NONE;
    this->heldActor = sHeld; // The game's own drawing puts it in his hands.
    if (sHeld != NULL) {
        this->stateFlags1 |= PLAYER_STATE1_CARRYING_ACTOR;
        this->leftHandWorld.rot.y = LOW(words[ST_HELD_HOME_Z_YAW]) - shell->shape.rot.y;
    }
    this->heldItemAction = PLAYER_IA_NONE;
    this->itemAction = PLAYER_IA_NONE;
    // How flat he is while rolling isn't passed on yet
    this->unk_ABC = (this->stateFlags3 & PLAYER_STATE3_1000) ? 0.0f : shell->shape.yOffset;
    this->skelAnime.jointTable = (Vec3s*)joints;
    this->skelAnime.skeleton =
        (void**)Lib_SegmentedToVirtual(((FlexSkeletonHeader*)Lib_SegmentedToVirtual(gPlayerSkeletons[form]))->sh.segment);
    this->skelAnime.dListCount = ((FlexSkeletonHeader*)Lib_SegmentedToVirtual(gPlayerSkeletons[form]))->dListCount;
    this->skelAnime.limbCount = PLAYER_LIMB_MAX;
    this->skelAnime.movementFlags = (u8)(LOW(words[ST_FACE]) >> 8);
    for (i = 0; i < (PLAYER_LIMB_MAX * 3) / 2; i++) {
        joints[i * 2] = HIGH(words[ST_JOINTS + i]);
        joints[(i * 2) + 1] = LOW(words[ST_JOINTS + i]);
    }
    ((PlayerAnimationFrame*)joints)->appearanceInfo = LimitAppearance(HIGH(words[ST_FACE]));
}

static void Friend_Update(Actor* thisx, PlayState* play) {
}

static void Friend_Draw(Actor* thisx, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Player* this;
    u16 equipment = gSaveContext.save.saveInfo.equips.equipment;
    s16 jinx = gSaveContext.jinxTimer;
    Vec3f name;
    s32 peer = FindPeer(thisx);

    if (peer < 0) {
        return;
    }
    gPeer = peer;
    this = &sFriend;

    if (!sIsShown || (player == NULL) || (player->actor.draw == NULL) || (BYTE(sWords[ST_EQUIP], 3) != 0)) {
        return;
    }
    if (!Looks_WearBody(play, peer, BYTE(sWords[ST_MODEL], 0))) {
        return;
    }
    Friend_Fill(play, thisx);
    this->actor = *thisx;
    this->actor.velocity.y = (sWords[ST_FLAGS1] & FLIGHT_CLOSED) ? -10.0f : 0.0f; // Falling, for the flowers
    this->actor.id = ACTOR_PLAYER; // The shell's own place in the port's lists comes along with the rest.
    this->actor.category = ACTORCAT_PLAYER;
    this->maskObjectSegment = sMaskSegment;
    if (sMaskSegment != NULL) {
        func_801229FC(this);
    } else {
        this->currentMask = PLAYER_MASK_NONE;
    }
    // The game looks up the sword in the save file, and that's ours.
    SET_EQUIP_VALUE(EQUIP_TYPE_SWORD, BYTE(sWords[ST_EQUIP], 2));
    gSaveContext.jinxTimer = 0;
    Share_DrawFriend(&this->actor, play, player->actor.draw);
    gSaveContext.jinxTimer = jinx;
    gSaveContext.save.saveInfo.equips.equipment = equipment;
    name = this->bodyPartsPos[PLAYER_BODYPART_HEAD];
    name.y += 22.0f;
    if (this->actor.draw != NULL) { // The other mod takes it away after he blew himself up.
        Looks_DrawName(play, &name, peer);
    }
    // For the shadows under his feet
    thisx->shape.feetPos[0] = this->actor.shape.feetPos[0];
    thisx->shape.feetPos[1] = this->actor.shape.feetPos[1];
}

static void LetGo(s32 isThrown);

static void Friend_Destroy(Actor* thisx, PlayState* play) {
    s32 peer = FindPeer(thisx);

    if (peer >= 0) {
        gPeer = peer;
        if ((sHeld != NULL) && IsAlive(play, sHeld)) {
            LetGo(false);
        }
        sHeld = NULL;
        sShell = NULL;
    }
}

s32 Friend_FindObject(PlayState* play, s16 objectId) {
    ObjectContext* objectCtx = &play->objectCtx;
    s32 slot = Object_GetSlot(objectCtx, objectId);
    size_t size = gObjectTable[objectId].vromEnd - gObjectTable[objectId].vromStart;
    u8* segment;
    s32 i;

    if (slot > OBJECT_SLOT_NONE) {
        return Object_IsLoaded(objectCtx, slot) ? slot : OBJECT_SLOT_NONE;
    }
    for (i = 0; i < objectCtx->numEntries; i++) {
        if (objectCtx->slots[i].id < 0) {
            return OBJECT_SLOT_NONE; // The area is still loading.
        }
    }
    i = objectCtx->numEntries;
    if (i >= (ARRAY_COUNT(objectCtx->slots) - 1)) {
        return OBJECT_SLOT_NONE;
    }
    segment = objectCtx->slots[i].segment;
    if ((segment == NULL) || (segment < (u8*)objectCtx->spaceStart) ||
        ((segment + size + 0x10) > (u8*)objectCtx->spaceEnd)) {
        return OBJECT_SLOT_NONE;
    }
    DmaMgr_RequestSync(segment, gObjectTable[objectId].vromStart, size);
    objectCtx->slots[i].id = objectId;
    objectCtx->slots[i + 1].segment = (void*)ALIGN16((uintptr_t)segment + size);
    objectCtx->numEntries++;
    return i;
}

static void Friend_Show(PlayState* play) {
    Vec3f pos;

    pos.x = WordFloat(sWords[ST_X]);
    pos.y = WordFloat(sWords[ST_Y]);
    pos.z = WordFloat(sWords[ST_Z]);
    if (sShell == NULL) {
        sShell = Actor_Spawn(&play->actorCtx, play, SHELL_ACTOR, pos.x, pos.y, pos.z, 0, 0, 0, 0);
        if (sShell == NULL) {
            sIsShown = false;
            return;
        }
        sShell->update = Friend_Update;
        sShell->draw = Friend_Draw;
        sShell->destroy = Friend_Destroy;
        sShell->room = -1;
        // Drawn before what he carries, or that would trail behind
        Actor_ChangeCategory(play, &play->actorCtx, sShell, ACTORCAT_BG);
        sShell->flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_DRAW_CULLING_DISABLED;
        ActorShape_Init(&sShell->shape, 0.0f, ActorShadow_DrawFeet, 20.0f);
        sShell->shape.shadowAlpha = 255;
        if (sMaskSegment == NULL) {
            sMaskSegment = ZeldaArena_Malloc(MASK_OBJECT_SIZE);
            if (sMaskSegment != NULL) {
                bzero(sMaskSegment, MASK_OBJECT_SIZE);
            }
            bzero(&sFriend, sizeof(sFriend));
        }
        actor_set_interpolation_skipped(sShell);
    } else if (Math_Vec3f_DistXYZ(&pos, &sShell->world.pos) > 200.0f) {
        actor_set_interpolation_skipped(sShell); // Put somewhere else
    }
    sShell->prevPos = sShell->world.pos;
    sShell->world.pos = pos;
    sShell->objectSlot = GET_PLAYER(play)->actor.objectSlot;
}

// The same thing in our game: it's of the same kind, and stood at the same place at first.
static Actor* FindHeld(PlayState* play) {
    s16 id = HIGH(sWords[ST_HELD]);
    s16 params = LOW(sWords[ST_HELD]);
    Actor* actor;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            if ((actor->id == id) && (actor->params == params) && (actor->update != NULL) && (actor->init == NULL) &&
                (fabsf(actor->home.pos.x - HIGH(sWords[ST_HELD_HOME_XY])) < 2.0f) &&
                (fabsf(actor->home.pos.y - LOW(sWords[ST_HELD_HOME_XY])) < 2.0f) &&
                (fabsf(actor->home.pos.z - HIGH(sWords[ST_HELD_HOME_Z_YAW])) < 2.0f)) {
                return actor;
            }
        }
    }
    return NULL;
}

static void LetGo(s32 isThrown) {
    if (sHeld->parent == sShell) {
        sHeld->parent = NULL;
        sHeld->speed = 0.0f;
        sHeld->velocity.y = 0.0f;
        if (isThrown) {
            sHeld->world.rot.y = LOW(sWords[ST_HELD_HOME_Z_YAW]);
            sHeld->speed = HIGH(sWords[ST_HELD_THROW]) / 256.0f;
            sHeld->velocity.y = LOW(sWords[ST_HELD_THROW]) / 256.0f;
        }
    }
    sHeld = NULL;
}

// Things that can be carried only look at whether they have a parent. With the other Link as that, they do the rest
// themselves, also when they are thrown.
static void Friend_Hold(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Actor* actor = NULL;

    if (sHeld != NULL) {
        if (!IsAlive(play, sHeld) || (sHeld->parent != sShell)) {
            sHeld = NULL;
        }
    }
    if (sIsShown && (sShell != NULL) && (sWords[ST_HELD] != 0) && (sWords[ST_HELD_STATE] == HELD_CARRIED)) {
        actor = FindHeld(play);
    }
    if (actor == sHeld) {
        return;
    }
    if (sHeld != NULL) {
        LetGo(sIsShown && (sWords[ST_HELD] != 0) && (sWords[ST_HELD_STATE] == HELD_LET_GO));
    }
    // Not out of our own hands
    if ((actor != NULL) && (actor->parent == NULL) && (actor != player->heldActor)) {
        actor->parent = sShell;
        sHeld = actor;
        actor_set_interpolation_skipped(actor);
    }
}

// ---- Every tick ----

static PlayState* sPlay;

RECOMP_HOOK("Play_Init") void Friend_BeforePlayInit(GameState* thisx) {
    bzero(sAllHeld, sizeof(sAllHeld));
    World_Reset();
    Share_Reset();
    Horse_Reset();
    bzero(sShells, sizeof(sShells));
    bzero(sMaskSegments, sizeof(sMaskSegments));
    bzero(sAreShown, sizeof(sAreShown));
    sTicksHere = 0;
}

// Something that is about to move to another category says so already, but only gets there with the next update. If the
// area is left right then, the game looks for it in the wrong list, and never stops clearing the one that it is in.
RECOMP_HOOK("Play_Destroy") void Friend_BeforePlayDestroy(GameState* thisx) {
    PlayState* play = (PlayState*)thisx;
    s32 i;

    for (i = 0; i < ACTORCAT_MAX; i++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[i].first; actor != NULL; actor = actor->next) {
            actor->category = i;
        }
    }
}

RECOMP_HOOK("Play_Update") void Friend_BeforePlayUpdate(PlayState* play) {
    sPlay = play;
}

RECOMP_HOOK_RETURN("Play_Update") void Friend_AfterPlayUpdate(void) {
    static u32 sOwn[ST_WORDS];
    static u32 sLink = LINK_OFF;
    static u32 sLog;
    PlayState* play = sPlay;
    Player* player = GET_PLAYER(play);
    s32 has;
    s32 isPlaying;
    s32 i;

    Menu_Update();
    coop_info(gInfo, -1);
    for (i = 0; i < MAX_PLAYERS; i++) {
        coop_info(gPeerInfo[i], i);
    }
    Looks_Update();
    Chat_Update(play, Menu_CanChat(play), gInfo[INFO_LINK] == LINK_CONNECTED);
    isPlaying = (player != NULL) && (gSaveContext.gameMode == GAMEMODE_NORMAL) && (player->ageProperties != NULL);
    if (isPlaying) {
        Share_DescribePose(player);
        Describe(play, player, sOwn);
        World_DescribeClock(sOwn);
        Maps_SetOwn(play->sceneId);
    } else {
        sOwn[ST_SCENE] = (u32)-1;
    }
    coop_send(sOwn);
    // Not in the first moments of an area: not everything it takes to draw him is there yet.
    sTicksHere = MIN(sTicksHere + 1, 1000);
    for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
        has = coop_play(sWords, gPeer);
        if (!has) {
            sWords[ST_SCENE] = (u32)-1;
        }
        Maps_SetPlace(gPeer, (s32)sWords[ST_SCENE], WordFloat(sWords[ST_X]), WordFloat(sWords[ST_Y]), WordFloat(sWords[ST_Z]),
                      LOW(sWords[ST_ROT_XY]));
        sIsShown = has && (sTicksHere > 10) && (sOwn[ST_SCENE] != (u32)-1) && (sWords[ST_SCENE] == sOwn[ST_SCENE]) &&
                   CheckWords(sWords);
        if (sIsShown) {
            Friend_Show(play);
        }
        if ((player != NULL) && (has || (sShell != NULL))) {
            Horse_Show(play, sWords, sIsShown);
        }
        if ((player != NULL) && sIsShown) {
            sFriend.actor.world.pos = sShell != NULL ? sShell->world.pos : sFriend.actor.world.pos;
            sFriend.actor.shape.rot.y = sFriend.actor.world.rot.y = LOW(sWords[ST_ROT_XY]);
            sFriend.actor.category = ACTORCAT_PLAYER;
            sFriend.actor.id = ACTOR_PLAYER;
        }
    }
    if (player != NULL) {
        static Other sOthers[MAX_PLAYERS];

        Share_Update(play, player);
        for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
            Friend_Hold(play);
            sOthers[gPeer].isHere = sIsShown;
            sOthers[gPeer].pos.x = WordFloat(sWords[ST_X]);
            sOthers[gPeer].pos.y = WordFloat(sWords[ST_Y]);
            sOthers[gPeer].pos.z = WordFloat(sWords[ST_Z]);
            sOthers[gPeer].held = sHeld;
        }
        World_Update(play, player, sOthers);
        World_WatchClock();
        for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
            if ((sWords[ST_SCENE] != (u32)-1) && (sOwn[ST_SCENE] != (u32)-1)) {
                World_FollowClock(play, player, sWords);
            }
        }
    }
    gPeer = 0;
    if ((gInfo[INFO_LINK] != sLink) || ((sLog++ % 100) == 0)) {
        sLink = gInfo[INFO_LINK];
        if ((sLink != LINK_OFF) && recomp_get_config_u32("show_info")) {
            recomp_printf("Multiplayer: link %d ping %d behind %d lost %d late %d shown %d at %d %d %d\n", sLink,
                          gInfo[INFO_PING], gInfo[INFO_DELAY], gInfo[INFO_LOST], gInfo[INFO_LATE], sIsShown,
                          (s32)WordFloat(sWords[ST_X]), (s32)WordFloat(sWords[ST_Y]), (s32)WordFloat(sWords[ST_Z]));
        }
    }
}

// ---- Text in the corner ----

static PlayState* sDrawPlay;

RECOMP_HOOK("Interface_Draw") void Friend_BeforeInterfaceDraw(PlayState* play) {
    sDrawPlay = play;
}

RECOMP_HOOK_RETURN("Interface_Draw") void Friend_AfterInterfaceDraw(void) {
    PlayState* play = sDrawPlay;
    static Gfx sText[2][512];
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    GfxPrint printer;
    Gfx* text;

    Chat_Draw(play);
    Menu_Draw(play);
    if ((gInfo[INFO_LINK] == LINK_OFF) ||
        ((gInfo[INFO_LINK] == LINK_CONNECTED) && !recomp_get_config_u32("show_info"))) {
        return;
    }
    text = sText[gfxCtx->gfxPoolIdx & 1];
    GfxPrint_Init(&printer);
    GfxPrint_Open(&printer, text);
    GfxPrint_SetColor(&printer, 255, 255, 255, 255);
    GfxPrint_SetPosPx(&printer, 20, 222);
    switch (gInfo[INFO_LINK]) {
        case LINK_WAITING:
            GfxPrint_Printf(&printer, (gRole == ROLE_JOIN) ? "Looking for the host" : "Waiting for other players");
            break;
        case LINK_CONNECTED:
            GfxPrint_Printf(&printer, "Ping %d  behind %d", gInfo[INFO_PING], gInfo[INFO_DELAY]);
            break;
        case LINK_FULL:
            GfxPrint_Printf(&printer, "The game is full");
            break;
        case LINK_OTHER_VERSION:
            GfxPrint_Printf(&printer, "The host has another version");
            break;
        default:
            GfxPrint_Printf(&printer, "Can't start: check the menu");
            break;
    }
    if (Goods_IsNew() && (gInfo[INFO_LINK] == LINK_CONNECTED)) {
        GfxPrint_SetPosPx(&printer, 20, 210);
        GfxPrint_Printf(&printer, "New item for everyone");
    }
    text = GfxPrint_Close(&printer);
    GfxPrint_Destroy(&printer);
    gSPEndDisplayList(text++);

    OPEN_DISPS(gfxCtx);
    Gfx_SetupDL39_Overlay(gfxCtx);
    gSPDisplayList(OVERLAY_DISP++, sText[gfxCtx->gfxPoolIdx & 1]);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}
