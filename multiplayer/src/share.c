#include "modding.h"
#include "share.h"
#include "looks.h"
#include "chat.h"
#include "net.h"
#include "menu.h"
#include "goods.h"
#include "world.h"
#include "pause.h"
#include "recomputils.h"
#include "recompconfig.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"

// Things that happen once: bombs, arrows, what is dropped and picked up, switches, the Song of Time. Everything of the mod
// that lets you attack everyone goes through here too, if both have it.

RECOMP_IMPORT(".", u32 coop_event_send(u32* words, s32 size, u32 toWhom));
RECOMP_IMPORT(".", s32 coop_event_take(u32* words, s32 peer));
RECOMP_IMPORT(".", void coop_show_send(u32* words, s32 size));
RECOMP_IMPORT(".", s32 coop_show_take(u32* words, s32 peer));

#define NPC_MOD "mm_recomp_attack_all_npcs"
RECOMP_IMPORT(NPC_MOD, s32 AttackNpcs_LinkTake(u32* words));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkGive(PlayState* play, u32* words, s32 size, s32 peer));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkUpdate(PlayState* play));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkPeer(s32 peer, Player* friend, u32 flags, u32 session));
RECOMP_IMPORT(NPC_MOD, s32 AttackNpcs_LinkShow(PlayState* play, u32* words));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkSee(PlayState* play, u32* words, s32 size, s32 peer));
RECOMP_IMPORT(NPC_MOD, s32 AttackNpcs_LinkGetOwner(Actor* actor));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkSeen(Actor* actor));
RECOMP_IMPORT(NPC_MOD, void AttackNpcs_LinkDrawFriend(Actor* friend, PlayState* play, s32 peer));
RECOMP_IMPORT(NPC_MOD, s32 AttackNpcs_LinkGetPose(Player* player));

void EnItem00_Update(Actor* thisx, PlayState* play);
void func_800A6780(EnItem00* this, PlayState* play);
void func_8014546C(SramContext* sramCtx);

// From z_en_arrow.h, which needs files that aren't here
typedef struct {
    Actor actor;
    u8 arrow[0x1A8 - 0x144];
    ColliderQuad collider;
} FlyingArrow;

enum { ARROW_TYPE_NORMAL_LIT = 0, ARROW_TYPE_NORMAL = 2, ARROW_TYPE_FIRE = 3, ARROW_TYPE_LIGHT = 5, ARROW_TYPE_DEKU_NUT = 8 };
#define ARROW_IS_MAGICAL(type) (((type) >= ARROW_TYPE_FIRE) && ((type) <= ARROW_TYPE_LIGHT))

#define MINE 0x80000000 // Set in the first word of what this mod sends itself. The rest are the other mod's.
typedef enum {
    EV_BOMB = 1,   // One was taken out. It goes off when the next one says so.
    EV_EXPLOSION,
    EV_ARROW,
    EV_ITEM,
    EV_ITEM_GONE,
    EV_SWITCH,
    EV_CLEAR,
    EV_NEW_CYCLE,
    EV_GOODS,
    EV_CLOCK, // Went back in time without the song
    EV_LOOK,
    EV_CHAT,
} Event;

#define PACK(a, b) (((u32)(u16)(a) << 16) | (u16)(b))
#define HIGH(word) ((s16)((word) >> 16))
#define LOW(word) ((s16)(word))

#define MAX_GHOSTS 32
#define MAX_ITEMS 48
#define MAX_KNOWN 24
#define GHOST_TICKS 400

typedef struct {
    Actor* actor;
    u32 id;
    s16 age;
} Entry;

static Entry sGhosts[MAX_GHOSTS]; // Bombs and arrows of the other one: only to be looked at
static Entry sItems[MAX_ITEMS];
static Entry sKnown[MAX_KNOWN]; // Our own bombs and arrows that have been passed on
static u32 sCount;
static PlayState* sPlay;
static u8 sIsHere;
static u8 sIsReplaying;
static u8 sHasMod;
static u8 sWantsCycle;
static u32 sPending[EV_MAX + 1];
static s32 sPendingSize;

static u32 FloatWord(f32 value) {
    union { f32 f; u32 w; } both;

    both.f = value;
    return both.w;
}

static f32 WordFloat(u32 word) {
    union { f32 f; u32 w; } both;

    both.w = ((word & 0x7F800000) == 0x7F800000) ? 0 : word;
    return both.f;
}

static s32 IsOn(void) {
    return sIsHere;
}

u32 gSendTo = TO_ALL;

static void Send(Event event, u32* words, s32 size) {
    static u32 sMessage[EV_MAX];
    s32 i;

    sMessage[0] = MINE | ((u32)event << 16) | (u16)((sPlay != NULL) ? sPlay->sceneId : 0xFFFF);
    for (i = 0; i < size; i++) {
        sMessage[1 + i] = words[i];
    }
    coop_event_send(sMessage, size + 1, gSendTo);
}

void Share_SendGoods(u32* words) {
    Send(EV_GOODS, words, GOODS_WORDS);
}

void Share_SendLook(u32* words) {
    Send(EV_LOOK, words, LOOK_WORDS);
}

void Share_SendChat(u32* words, s32 size) {
    Send(EV_CHAT, words, size);
}

void Share_LeadClock(void) {
    Send(EV_CLOCK, NULL, 0);
}

// ---- Lists ----

static s32 IsAlive(PlayState* play, Actor* wanted, s32 category) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
        if (actor == wanted) {
            return actor->update != NULL;
        }
    }
    return false;
}

static Entry* Find(Entry* list, s32 count, Actor* actor) {
    s32 i;

    for (i = 0; i < count; i++) {
        if ((list[i].actor == actor) && (actor != NULL)) {
            return &list[i];
        }
    }
    return NULL;
}

static Entry* FindId(Entry* list, s32 count, u32 id) {
    s32 i;

    for (i = 0; i < count; i++) {
        if ((list[i].actor != NULL) && (list[i].id == id)) {
            return &list[i];
        }
    }
    return NULL;
}

static Entry* Add(Entry* list, s32 count, Actor* actor, u32 id) {
    s32 i;

    for (i = 0; i < count; i++) {
        if (list[i].actor == NULL) {
            list[i].actor = actor;
            list[i].id = id;
            list[i].age = 0;
            return &list[i];
        }
    }
    return NULL;
}

static u32 NewId(void) {
    return (++sCount & 0x0FFFFFFF) | ((gInfo[INFO_ME] + 1) << 28);
}

// ---- Bombs and arrows ----

static void WritePlace(Actor* actor, u32* words) {
    words[0] = FloatWord(actor->world.pos.x);
    words[1] = FloatWord(actor->world.pos.y);
    words[2] = FloatWord(actor->world.pos.z);
    words[3] = PACK(actor->world.rot.x, actor->world.rot.y);
}

static void ReadPlace(u32* words, Vec3f* pos) {
    pos->x = WordFloat(words[0]);
    pos->y = WordFloat(words[1]);
    pos->z = WordFloat(words[2]);
}

static void WatchShots(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_KNOWN; i++) {
        if ((sKnown[i].actor != NULL) && !IsAlive(play, sKnown[i].actor, ACTORCAT_EXPLOSIVES) &&
            !IsAlive(play, sKnown[i].actor, ACTORCAT_ITEMACTION)) {
            sKnown[i].actor = NULL;
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_EXPLOSIVES].first; actor != NULL; actor = actor->next) {
        EnBom* bomb = (EnBom*)actor;
        Entry* known;
        u32 words[8];

        if ((actor->id != ACTOR_EN_BOM) || (actor->update == NULL) || (actor->init != NULL) ||
            (Find(sGhosts, MAX_GHOSTS, actor) != NULL)) {
            continue;
        }
        known = Find(sKnown, MAX_KNOWN, actor);
        if (known == NULL) {
            known = Add(sKnown, MAX_KNOWN, actor, NewId());
            if (known == NULL) {
                continue;
            }
            // One that goes off right away is only told about when it does.
            if ((actor->params == BOMB_TYPE_BODY) && (bomb->timer > 2)) {
                words[0] = known->id;
                WritePlace(actor, &words[1]);
                words[5] = PACK((s16)actor->home.pos.x, (s16)actor->home.pos.y);
                words[6] = PACK((s16)actor->home.pos.z, (CLAMP(bomb->timer, 0, 0x3FFF) << 1) | (bomb->isPowderKeg != 0));
                words[7] = PACK((s16)(actor->speed * 256.0f), (s16)(actor->velocity.y * 256.0f));
                Send(EV_BOMB, words, 8);
            }
        }
        if ((actor->params == BOMB_TYPE_EXPLOSION) && (known->age != 1000)) {
            known->age = 1000;
            words[0] = known->id;
            WritePlace(actor, &words[1]);
            words[5] = bomb->isPowderKeg;
            Send(EV_EXPLOSION, words, 6);
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_ITEMACTION].first; actor != NULL; actor = actor->next) {
        u32 words[6];

        if ((actor->id != ACTOR_EN_ARROW) || (actor->update == NULL) || (actor->init != NULL) || (actor->parent != NULL) ||
            (actor->speed < 5.0f) || (actor->params < ARROW_TYPE_NORMAL_LIT) || (Find(sGhosts, MAX_GHOSTS, actor) != NULL) ||
            (Find(sKnown, MAX_KNOWN, actor) != NULL) || (Add(sKnown, MAX_KNOWN, actor, 0) == NULL)) {
            continue;
        }
        words[0] = actor->params;
        WritePlace(actor, &words[1]);
        words[5] = FloatWord(actor->speed);
        Send(EV_ARROW, words, 6);
    }
}

static void Disarm(EnBom* bomb) {
    bomb->collider1.base.atFlags &= ~AT_ON;
    bomb->collider2Elements[0].base.atDmgInfo.damage = 0;
}

static void ShowBomb(PlayState* play, u32* words) {
    s16 keg = gSaveContext.powderKegTimer;
    s32 isKeg = words[6] & 1;
    Actor* actor;
    Vec3f pos;

    ReadPlace(&words[1], &pos);
    gSaveContext.powderKegTimer = 200;
    actor = Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOM, pos.x, pos.y, pos.z, isKeg, LOW(words[4]), 0, BOMB_TYPE_BODY);
    gSaveContext.powderKegTimer = keg;
    if (actor == NULL) {
        return;
    }
    // Found by this when it's carried
    actor->home.pos.x = HIGH(words[5]);
    actor->home.pos.y = LOW(words[5]);
    actor->home.pos.z = HIGH(words[6]);
    actor->speed = HIGH(words[7]) / 256.0f;
    actor->velocity.y = LOW(words[7]) / 256.0f;
    ((EnBom*)actor)->timer = MAX((s32)(words[6] & 0xFFFF) >> 1, 6);
    Disarm((EnBom*)actor);
    if (Add(sGhosts, MAX_GHOSTS, actor, words[0]) == NULL) {
        Actor_Kill(actor);
    }
}

static void ShowExplosion(PlayState* play, u32* words) {
    Entry* ghost = FindId(sGhosts, MAX_GHOSTS, words[0]);
    Actor* actor = (ghost != NULL) ? ghost->actor : NULL;
    s16 keg = gSaveContext.powderKegTimer;
    Vec3f pos;

    ReadPlace(&words[1], &pos);
    if ((actor == NULL) || !IsAlive(play, actor, ACTORCAT_EXPLOSIVES)) {
        actor = Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOM, pos.x, pos.y, pos.z, words[5] != 0, 0, 0, BOMB_TYPE_BODY);
        gSaveContext.powderKegTimer = keg;
        if (actor == NULL) {
            return;
        }
        if (Add(sGhosts, MAX_GHOSTS, actor, words[0]) == NULL) {
            Actor_Kill(actor);
            return;
        }
        Disarm((EnBom*)actor);
    }
    actor->parent = NULL;
    actor->world.pos = pos;
    if (actor->params == BOMB_TYPE_BODY) {
        ((EnBom*)actor)->timer = 0;
    }
}

static void ShowArrow(PlayState* play, u32* words) {
    Player* player = GET_PLAYER(play);
    s32 params = words[0];
    s8 couldShoot = player->unk_D57;
    s16 magicState = gSaveContext.magicState;
    Actor* actor;
    Vec3f pos;

    if ((params < ARROW_TYPE_NORMAL_LIT) || (params > ARROW_TYPE_DEKU_NUT)) {
        return;
    }
    if (ARROW_IS_MAGICAL(params)) {
        params = ARROW_TYPE_NORMAL; // The others would use up our own magic.
    }
    ReadPlace(&words[1], &pos);
    actor = Actor_Spawn(&play->actorCtx, play, ACTOR_EN_ARROW, pos.x, pos.y, pos.z, HIGH(words[4]), LOW(words[4]), 0, params);
    if (actor == NULL) {
        return;
    }
    if (Add(sGhosts, MAX_GHOSTS, actor, 0) == NULL) {
        Actor_Kill(actor);
        return;
    }
    ((FlyingArrow*)actor)->collider.elem.atDmgInfo.damage = 0;
    if ((actor->init == NULL) && (actor->update != NULL)) {
        // It only flies off if our own Link could have shot it.
        player->unk_D57 = 1;
        actor->update(actor, play);
        player->unk_D57 = couldShoot;
        gSaveContext.magicState = magicState;
    }
}

static void UpdateGhosts(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_GHOSTS; i++) {
        Entry* ghost = &sGhosts[i];
        s32 isBomb;

        if (ghost->actor == NULL) {
            continue;
        }
        isBomb = IsAlive(play, ghost->actor, ACTORCAT_EXPLOSIVES);
        if (!isBomb && !IsAlive(play, ghost->actor, ACTORCAT_ITEMACTION)) {
            ghost->actor = NULL;
            continue;
        }
        ghost->age++;
        if (isBomb && (ghost->actor->params == BOMB_TYPE_BODY)) {
            EnBom* bomb = (EnBom*)ghost->actor;

            if (ghost->age > GHOST_TICKS) {
                Actor_Kill(ghost->actor);
                ghost->actor = NULL;
            } else if ((bomb->timer > 0) && (bomb->timer < 5)) {
                bomb->timer = 6; // Not before the other one says so
            }
        }
    }
}

// What the other one hits is only hit in his game. The rest hears about what comes of it.
RECOMP_HOOK_RETURN("CollisionCheck_AT") void Share_AfterHits(void) {
    PlayState* play = sPlay;
    CollisionCheckContext* colChkCtx;
    s32 i;

    if ((play == NULL) || !sIsHere) {
        return;
    }
    colChkCtx = &play->colChkCtx;
    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* collider = colChkCtx->colAC[i];

        if ((collider == NULL) || !(collider->acFlags & AC_HIT) || (collider->actor == NULL) || (collider->ac == NULL) ||
            (collider->actor->category == ACTORCAT_BG) || (collider->actor->category == ACTORCAT_SWITCH) ||
            (Find(sGhosts, MAX_GHOSTS, collider->ac) == NULL)) {
            continue;
        }
        collider->acFlags &= ~AC_HIT;
    }
}

// ---- What is dropped ----

static s32 IsCommon(s32 params) {
    switch (params) {
        case ITEM00_RUPEE_GREEN:
        case ITEM00_RUPEE_BLUE:
        case ITEM00_RUPEE_RED:
        case ITEM00_RUPEE_PURPLE:
        case ITEM00_RUPEE_HUGE:
        case ITEM00_RECOVERY_HEART:
        case ITEM00_BOMBS_A:
        case ITEM00_BOMBS_B:
        case ITEM00_ARROWS_10:
        case ITEM00_ARROWS_30:
        case ITEM00_ARROWS_40:
        case ITEM00_ARROWS_50:
        case ITEM00_DEKU_NUTS_1:
        case ITEM00_DEKU_NUTS_10:
        case ITEM00_DEKU_STICK:
        case ITEM00_MAGIC_JAR_BIG:
        case ITEM00_MAGIC_JAR_SMALL:
            return true;
        default:
            return false;
    }
}

static s32 IsPickedUp(EnItem00* item) {
    return (item->unk14C > 0) && (item->unk152 > 0) && (item->unk152 <= 15);
}

static void WatchItems(PlayState* play) {
    Actor* actor;
    s32 i;

    for (i = 0; i < MAX_ITEMS; i++) {
        Entry* entry = &sItems[i];

        if (entry->actor == NULL) {
            continue;
        }
        if (!IsAlive(play, entry->actor, ACTORCAT_MISC) || IsPickedUp((EnItem00*)entry->actor)) {
            Send(EV_ITEM_GONE, &entry->id, 1);
            entry->actor = NULL;
        }
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_MISC].first; actor != NULL; actor = actor->next) {
        EnItem00* item = (EnItem00*)actor;
        Entry* entry;
        u32 words[8];

        // Only what has just been dropped. What always lies there belongs to everyone's own game.
        if ((actor->id != ACTOR_EN_ITEM00) || (actor->update == NULL) || (actor->init != NULL) || (item->unk152 < 0xD8) ||
            (item->collectibleFlag != 0) || !IsCommon(actor->params) || (Find(sItems, MAX_ITEMS, actor) != NULL)) {
            continue;
        }
        entry = Add(sItems, MAX_ITEMS, actor, NewId());
        if (entry == NULL) {
            return;
        }
        words[0] = entry->id;
        WritePlace(actor, &words[1]);
        words[5] = actor->params;
        words[6] = PACK((s16)(actor->speed * 256.0f), (s16)(actor->velocity.y * 256.0f));
        Send(EV_ITEM, words, 7);
    }
}

static void ShowItem(PlayState* play, u32* words) {
    EnItem00* item;
    Vec3f pos;

    if (!IsCommon(words[5])) {
        return;
    }
    ReadPlace(&words[1], &pos);
    item = (EnItem00*)Actor_Spawn(&play->actorCtx, play, ACTOR_EN_ITEM00, pos.x, pos.y, pos.z, 0, LOW(words[4]), 0, words[5]);
    if (item == NULL) {
        return;
    }
    item->actor.velocity.y = LOW(words[6]) / 256.0f;
    item->actor.speed = HIGH(words[6]) / 256.0f;
    item->actor.gravity = -0.9f;
    item->actor.world.rot.y = LOW(words[4]);
    Actor_SetScale(&item->actor, 0.0f);
    item->actionFunc = func_800A6780;
    item->unk152 = 0xD0;
    item->actor.room = -1;
    item->actor.flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED;
    Add(sItems, MAX_ITEMS, &item->actor, words[0]);
}

static void TakeItem(PlayState* play, u32* words) {
    Entry* entry = FindId(sItems, MAX_ITEMS, words[0]);

    if (entry != NULL) {
        if (IsAlive(play, entry->actor, ACTORCAT_MISC) && !IsPickedUp((EnItem00*)entry->actor)) {
            Actor_Kill(entry->actor);
        }
        entry->actor = NULL;
    }
}

// ---- Switches ----

RECOMP_HOOK("Flags_SetSwitch") void Share_OnSetSwitch(PlayState* play, s32 flag) {
    u32 words[2];

    if (sIsReplaying || !IsOn() || (play != sPlay) || (flag < 0) || (flag >= 0x80) || Flags_GetSwitch(play, flag)) {
        return;
    }
    words[0] = flag;
    words[1] = true;
    Send(EV_SWITCH, words, 2);
}

RECOMP_HOOK("Flags_UnsetSwitch") void Share_OnUnsetSwitch(PlayState* play, s32 flag) {
    u32 words[2];

    if (sIsReplaying || !IsOn() || (play != sPlay) || (flag < 0) || (flag >= 0x80) || !Flags_GetSwitch(play, flag)) {
        return;
    }
    words[0] = flag;
    words[1] = false;
    Send(EV_SWITCH, words, 2);
}

RECOMP_HOOK("Flags_SetClear") void Share_OnSetClear(PlayState* play, s32 room) {
    u32 word = room;

    if (sIsReplaying || !IsOn() || (play != sPlay) || (room < 0) || (room >= 32) || Flags_GetClear(play, room)) {
        return;
    }
    Send(EV_CLEAR, &word, 1);
}

// ---- The Song of Time ----

RECOMP_HOOK("Sram_SaveEndOfCycle") void Share_OnNewCycle(PlayState* play) {
    Goods_OnNewCycle();
    if (!sIsReplaying) {
        sWantsCycle = false;
        World_FollowPeer(-1);
        Send(EV_NEW_CYCLE, NULL, 0);
    }
}

// The other one went back to the first day, so we go too. This is what the game does after the song.
static void FollowCycle(PlayState* play, Player* player) {
    u16 time;
    s32 day;
    s32 cutscene;

    if (!sWantsCycle || (player == NULL) || Pause_IsStopped(play) || (play->transitionTrigger != TRANS_TRIGGER_OFF) ||
        (play->transitionMode != TRANS_MODE_OFF) || (play->csCtx.state != CS_STATE_IDLE) || Play_InCsMode(play) ||
        (gSaveContext.gameMode != GAMEMODE_NORMAL) || (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        return;
    }
    sWantsCycle = false;
    time = gSaveContext.save.time;
    day = gSaveContext.save.day;
    cutscene = gSaveContext.save.cutsceneIndex;
    sIsReplaying = true;
    Sram_SaveEndOfCycle(play);
    sIsReplaying = false;
    gSaveContext.timerStates[TIMER_ID_MOON_CRASH] = TIMER_STATE_OFF;
    func_8014546C(&play->sramCtx);
    gSaveContext.save.day = day;
    gSaveContext.save.time = time;
    gSaveContext.save.cutsceneIndex = cutscene;
    play->nextEntrance = (gSaveContext.save.saveInfo.playerData.threeDayResetCount == 1) ? ENTRANCE(CUTSCENE, 1)
                                                                                         : ENTRANCE(CUTSCENE, 0);
    gSaveContext.nextCutsceneIndex = 0xFFF7;
    play->transitionTrigger = TRANS_TRIGGER_START;
}

// ---- Every tick ----

static void OnEvent(PlayState* play, u32* words, s32 size) {
    Event event = (words[0] >> 16) & 0xFF;

    if (event == EV_NEW_CYCLE) {
        sWantsCycle = true;
        World_FollowPeer(gPeer);
        return;
    }
    if (event == EV_CLOCK) {
        World_FollowPeer(gPeer);
        return;
    }
    if (event == EV_GOODS) {
        if (size == 1 + GOODS_WORDS) {
            Goods_OnEvent(play, &words[1]);
        }
        return;
    }
    if (event == EV_LOOK) {
        if (size == 1 + LOOK_WORDS) {
            Looks_OnEvent(&words[1], gPeer);
        }
        return;
    }
    if (event == EV_CHAT) {
        Chat_OnEvent(&words[1], size - 1, gPeer);
        return;
    }
    if (!IsOn() || ((s16)(words[0] & 0xFFFF) != play->sceneId)) {
        return;
    }
    words++;
    size--;
    sIsReplaying = true;
    if ((event == EV_BOMB) && (size == 8)) {
        ShowBomb(play, words);
    } else if ((event == EV_EXPLOSION) && (size == 6)) {
        ShowExplosion(play, words);
    } else if ((event == EV_ARROW) && (size == 6)) {
        ShowArrow(play, words);
    } else if ((event == EV_ITEM) && (size == 7)) {
        ShowItem(play, words);
    } else if ((event == EV_ITEM_GONE) && (size == 1)) {
        TakeItem(play, words);
    } else if ((event == EV_SWITCH) && (size == 2) && (words[0] < 0x80)) {
        if (words[1]) {
            Flags_SetSwitch(play, words[0]);
        } else {
            Flags_UnsetSwitch(play, words[0]);
        }
    } else if ((event == EV_CLEAR) && (size == 1) && (words[0] < 32)) {
        Flags_SetClear(play, words[0]);
    }
    sIsReplaying = false;
}

void Share_Reset(void) {
    Goods_OnNewArea();
    bzero(sGhosts, sizeof(sGhosts));
    bzero(sItems, sizeof(sItems));
    bzero(sKnown, sizeof(sKnown));
    sPlay = NULL;
    sIsHere = false;
}

static void SendPending(void) {
    static u32 sLeft; // Those who haven't had it yet
    s32 i;

    for (i = 0; i < 64; i++) {
        if (sPendingSize == 0) {
            sPendingSize = AttackNpcs_LinkTake(sPending);
            // It says whom it's for, or 0 for everyone.
            sLeft = ((sPending[0] >> 8) & 0xFF) ? (1u << (((sPending[0] >> 8) & 0xFF) - 1)) : TO_ALL;
        }
        if (sPendingSize == 0) {
            break;
        }
        sLeft = coop_event_send(sPending, sPendingSize, sLeft);
        if (sLeft != 0) {
            break; // Again in the next tick
        }
        sPendingSize = 0;
    }
}

void Share_Update(PlayState* play, Player* player) {
    static u8 sHasChecked;
    static u32 sSessions[MAX_PLAYERS];
    static u32 sWords[EV_MAX + 4];
    static u32 sShow[SHOW_WORDS];
    s32 isConnected = gInfo[INFO_LINK] == LINK_CONNECTED;
    s32 isShared = false;
    s32 size;

    if (!sHasChecked) {
        sHasChecked = true;
        sHasMod = recomp_is_dependency_met(NPC_MOD) == DEPENDENCY_STATUS_FOUND;
    }
    for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
        isShared |= Friend_IsHere(gPeer);
        if (gPeerInfo[gPeer][INFO_SESSION] != sSessions[gPeer]) {
            sSessions[gPeer] = gPeerInfo[gPeer][INFO_SESSION];
            // To begin with, whoever joined goes by the host, and by nobody else.
            World_LeadClock(gPeer, (gRole != ROLE_JOIN) || (gPeer != 0));
        }
    }
    if (!isConnected) {
        sPendingSize = 0;
        sWantsCycle = false;
    }
    if (isShared && !sIsHere) {
        // Whatever flies around already isn't new.
        bzero(sKnown, sizeof(sKnown));
    }
    sPlay = play;
    sIsHere = isShared;
    Goods_Update(play);
    for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
        while (IS_THERE(gPeer) && ((size = coop_event_take(sWords, gPeer)) > 0)) {
            if (sWords[0] & MINE) {
                OnEvent(play, sWords, size);
            } else if (sHasMod) {
                AttackNpcs_LinkGive(play, sWords, size, gPeer);
            }
        }
    }
    UpdateGhosts(play);
    if (IsOn()) {
        WatchShots(play);
        WatchItems(play);
    }
    if (isConnected) {
        FollowCycle(play, player);
    }
    if (!sHasMod) {
        return;
    }
    for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
        AttackNpcs_LinkPeer(gPeer, Friend_Get(gPeer),
                            (IS_THERE(gPeer) ? 1 : 0) | (Friend_IsHere(gPeer) ? 2 : 0) |
                                ((gRole == ROLE_JOIN) ? 4 : 0) | ((gPeer == (s32)gInfo[INFO_ME]) ? 8 : 0) | 16 |
                                (recomp_get_config_u32("pvp") ? 32 : 0),
                            gPeerInfo[gPeer][INFO_SESSION]);
    }
    AttackNpcs_LinkUpdate(play);
    SendPending();
    if (isConnected) {
        coop_show_send(sShow, AttackNpcs_LinkShow(play, sShow));
        for (gPeer = 0; gPeer < MAX_PLAYERS; gPeer++) {
            size = IS_THERE(gPeer) ? coop_show_take(sShow, gPeer) : -1;
            if (size >= 0) {
                AttackNpcs_LinkSee(play, sShow, size, gPeer);
            }
        }
    }
}

// ---- For the rest of this mod ----

s32 Share_GetOwner(Actor* actor) {
    return (sHasMod && sIsHere) ? AttackNpcs_LinkGetOwner(actor) : 0;
}

void Share_OnSeen(Actor* actor) {
    if (sHasMod) {
        AttackNpcs_LinkSeen(actor);
    }
}

void Share_DescribePose(Player* player) {
    if (sHasMod) {
        AttackNpcs_LinkGetPose(player);
    }
}

void Share_DrawFriend(Actor* friend, PlayState* play, ActorFunc draw) {
    if (sHasMod) {
        AttackNpcs_LinkDrawFriend(friend, play, gPeer);
    } else {
        draw(friend, play);
    }
}
