#include "link.h"
#include "recomputils.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"
#include "z64shrink_window.h"

// The explosive vest: Link screams, blows up along with everyone nearby, and that's the end of him.

extern PlayerAnimationHeader gPlayerAnim_cl_setmask;
extern PlayerAnimationHeader gPlayerAnim_cl_setmaskend;

// These belong to the player's own code.
void func_8082DC38(Player* player);
void func_8085B384(Player* player, PlayState* play);
void Player_InitItemAction(PlayState* play, Player* player, PlayerItemAction itemAction);

#define FUSE_FRAMES 38
#define SCREAM_FRAME 27.0f // Of the animation that he also transforms with
#define DEATH_DELAY 28     // Leaves time to watch the pieces fly, and for the blast to reach others
#define FADE_DELAY 85

typedef enum {
    VEST_IDLE,
    VEST_FUSE,
    VEST_BLOWN_UP,
} VestPhase;

static struct {
    u8 phase;
    u8 isLit;
    u8 isBlocked;
    s16 timer;
    s16 nextBeep;
    ActorFunc playerUpdate;
    ActorFunc playerDraw;
} sVest;

static void Vest_Draw(Actor* thisx, PlayState* play);
static void Body_Draw(Actor* thisx, PlayState* play);

s32 Vest_IsActive(void) {
    return sVest.phase != VEST_IDLE;
}

s32 Vest_IsBlownUp(void) {
    return (sVest.phase == VEST_BLOWN_UP) && (sVest.timer > 0);
}

s32 Vest_IsLit(PlayState* play) {
    return (sVest.phase == VEST_IDLE) ? ((play->gameplayFrames % 40) < 3) : sVest.isLit;
}

void Vest_Reset(void) {
    bzero(&sVest, sizeof(sVest));
}

// How he is drawn when he isn't blown up: a friend may still be in one piece.
ActorFunc Vest_GetPlayerDraw(Player* player, ActorFunc draw) {
    return ((draw == Vest_Draw) || (draw == Body_Draw)) ? GetNpcData(&player->actor)->originalDraw : draw;
}

static void Vest_Draw(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    NpcData* data = GetNpcData(thisx);
    Vec3f focus = thisx->focus.pos;
    u32 flags = player->stateFlags3;

    player->stateFlags3 |= PLAYER_STATE3_1; // Don't put the feet on the ground
    Dismember_Draw(thisx, play, data);
    player->stateFlags3 = flags;
    // Only the pieces from now on. If there are none, nothing is left of him.
    data->isEaten = true;
    // The camera would follow his head around.
    thisx->focus.pos = focus;
}

static void Explode(PlayState* play, Player* player) {
    Actor* thisx = &player->actor;
    NpcData* data = GetNpcData(thisx);
    EnBom* bomb;
    Vec3f pos = thisx->world.pos;

    pos.y += 22.0f;
    AudioSfx_StopById(NA_SE_PL_TRANSFORM_VOICE);
    bomb = (EnBom*)Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOM, pos.x, pos.y, pos.z, BOMB_EXPLOSIVE_TYPE_POWDER_KEG, 0,
                               0, BOMB_TYPE_BODY);
    if (bomb != NULL) {
        bomb->timer = 0;
    }

    bzero(data, sizeof(*data));
    data->defeated = true;
    data->state = NPC_STATE_DYING;
    data->skelAnime = &player->skelAnime;
    data->originalDraw = thisx->draw;
    data->canBleed = true;
    data->dimRadius = 18;
    data->dimHeight = 44;
    data->severRequest = SEVER_ALL;
    thisx->draw = Vest_Draw;
    thisx->shape.shadowDraw = NULL;

    Blood_SpawnHit(play, &pos);
    Splatter_Spray(&pos, 45, 20.0f, 16.0f, 11.0f);
    Splatter_Spray(&pos, 25, 8.0f, 8.0f, 14.0f);
    Splatter_ChunksOf(&player->actor, &pos, 22, 13.0f);
    Splatter_Pool(play, &thisx->world.pos, 50.0f);
    Actor_PlaySfx(thisx, NA_SE_EN_CUTBODY);

    gSaveContext.healthAccumulator = 0;
    gSaveContext.save.saveInfo.playerData.health = 0;
    sVest.phase = VEST_BLOWN_UP;
    sVest.timer = 0;
    if (Link_CanSend()) {
        Link_Send(LINK_VEST, NULL, 0);
    }
}

// The same as when the player dies in any other way, except that a fairy can't put him back together.
static void Die(PlayState* play, Player* player) {
    player->stateFlags1 |= PLAYER_STATE1_DEAD;
    Audio_SetBgmVolumeOff();
    gSaveContext.powderKegTimer = 0;
    gSaveContext.unk_1014 = 0;
    gSaveContext.jinxTimer = 0;
    gSaveContext.healthAccumulator = 0;
    gSaveContext.save.saveInfo.playerData.health = 0;
    play->gameOverCtx.state = GAMEOVER_DEATH_START;
    Audio_StopFanfare(0);
    Audio_PlayFanfare(NA_BGM_GAME_OVER);
    gSaveContext.seqId = (u8)NA_BGM_DISABLED;
    gSaveContext.ambienceId = AMBIENCE_ID_DISABLED;
    ShrinkWindow_Letterbox_SetSizeTarget(32);
}

static void UpdateFuse(PlayState* play, Player* player) {
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f pos;

    if (PlayerAnimation_Update(play, &player->skelAnime)) {
        PlayerAnimation_PlayLoopSetSpeed(play, &player->skelAnime, &gPlayerAnim_cl_setmaskend, 2.0f / 3.0f);
    }
    if (sVest.timer == 2) {
        Actor_PlaySfx(&player->actor, NA_SE_PL_TRANSFORM_VOICE);
    }
    Actor_PlaySfx(&player->actor, NA_SE_IT_BOMB_IGNIT - SFX_FLAG);
    if (((sVest.timer % 2) == 0) && Props_GetVestPos(&pos)) {
        EffectSsGSpk_SpawnFuse(play, &player->actor, &pos, &zero, &zero);
    }

    // Faster and faster
    sVest.isLit = false;
    if (sVest.timer >= sVest.nextBeep) {
        s32 left = FUSE_FRAMES - sVest.timer;

        sVest.nextBeep = sVest.timer + CLAMP(left / 5, 2, 8);
        sVest.isLit = true;
        Audio_PlaySfx(NA_SE_SY_WARNING_COUNT_N);
    }

    if (sVest.timer >= FUSE_FRAMES) {
        Explode(play, player);
    }
}

// ---- Of someone else ----

static NpcData* sTheirPieces[LINK_PEERS];
static u8 sIsTheirsDead[LINK_PEERS]; // In any other way. The body can be shot to pieces after that.
static u8 sIsTheirsGone[LINK_PEERS];
static s16 sTheirFrames[LINK_PEERS];

// Nothing of him is left but the pieces, until he is back.
s32 Vest_IsFriendBlownUp(s32 peer) {
    return sIsTheirsGone[peer];
}

s32 Vest_IsFriendDead(s32 peer) {
    return sIsTheirsDead[peer];
}

s32 Vest_IsFriendInPieces(s32 peer) {
    return sIsTheirsDead[peer] && sTheirPieces[peer]->isEaten;
}

void Vest_ForgetFriend(s32 peer) {
    sIsTheirsGone[peer] = false;
    sIsTheirsDead[peer] = false;
}

static void ForgetBody(s32 peer);

static s32 ClearPieces(s32 peer) {
    if (sTheirPieces[peer] == NULL) {
        sTheirPieces[peer] = recomp_alloc(sizeof(NpcData));
        if (sTheirPieces[peer] == NULL) {
            return false;
        }
    }
    bzero(sTheirPieces[peer], sizeof(NpcData));
    return true;
}

static void InitBody(NpcData* data, Player* player, ActorFunc draw) {
    data->defeated = true;
    data->state = NPC_STATE_DYING;
    data->skelAnime = &player->skelAnime;
    data->originalDraw = draw;
    data->canBleed = true;
    data->dimRadius = 18;
    data->dimHeight = 44;
}

// The torso goes once the limbs are off, like with everyone else.
static void UpdateBody(PlayState* play, NpcData* data) {
    s32 i;

    if (data->linkAge == (s16)play->gameplayFrames) {
        return;
    }
    data->linkAge = (s16)play->gameplayFrames;
    data->timer = MIN(data->timer + 1, 1000);
    if (data->gibTimer > 0) {
        data->gibTimer--;
        if ((data->severRequest == SEVER_NONE) || (data->gibTimer == 0)) {
            data->gibTimer = 0;
            data->severRequest = SEVER_NONE;
            data->isEaten = true;
            for (i = 0; i < data->pieceCount; i++) {
                data->pieces[i].bleedTimer = 0;
            }
        }
    }
}

// Our own, after someone shot it
static void Body_Draw(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    NpcData* data = GetNpcData(thisx);
    Vec3f focus = thisx->focus.pos;

    if (!(player->stateFlags1 & PLAYER_STATE1_DEAD)) {
        thisx->draw = data->originalDraw; // A fairy
        bzero(data, sizeof(*data));
        thisx->draw(thisx, play);
        return;
    }
    UpdateBody(play, data);
    Dismember_Draw(thisx, play, data);
    if (data->isEaten) {
        thisx->focus.pos = focus;
    }
}

NpcData* Vest_GetBody(Actor* actor) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_GetFriend(i);

        if ((friend != NULL) && (actor == &friend->actor)) {
            return (sIsTheirsGone[i] || sIsTheirsDead[i]) ? sTheirPieces[i] : NULL;
        }
    }
    return ((actor->draw == Body_Draw) || (actor->draw == Vest_Draw)) ? GetNpcData(actor) : NULL;
}

// The one with this number in every game, if he's dead
Actor* Vest_GetBodyOf(PlayState* play, s32 peer) {
    Player* player = GET_PLAYER(play);
    Player* friend;

    if (peer == Link_GetUs()) {
        if ((player == NULL) || !(player->stateFlags1 & PLAYER_STATE1_DEAD) || (player->actor.draw == NULL)) {
            return NULL;
        }
        if ((player->actor.draw != Body_Draw) && (player->actor.draw != Vest_Draw)) {
            NpcData* data = GetNpcData(&player->actor);

            if (Vehicle_IsDriving()) {
                return NULL; // Or his own way to be drawn is in use
            }
            bzero(data, sizeof(*data));
            InitBody(data, player, player->actor.draw);
            data->timer = 10;
            player->actor.draw = Body_Draw;
        }
        return &player->actor;
    }
    friend = Link_GetFriend(peer);
    return ((friend != NULL) && (Vest_GetBody(&friend->actor) != NULL)) ? &friend->actor : NULL;
}

void Vest_OnLink(s32 peer) {
    if (!ClearPieces(peer)) {
        return;
    }
    sIsTheirsDead[peer] = false;
    sIsTheirsGone[peer] = true;
    sTheirFrames[peer] = 0;
    ForgetBody(peer);
}

// Someone in pieces doesn't move at all. As soon as he does, he came back, also if we never noticed that he was away: on a
// slow connection the area can be loaded again before that is known.
#define STILL_TICKS 12
#define GONE_TICKS 300 // Never longer than this

static struct {
    Vec3f pos;
    Vec3s joints[PLAYER_LIMB_MAX];
    u32 frame;
    s16 still;
    s16 ticks;
} sTheirBody[LINK_PEERS];

static void ForgetBody(s32 peer) {
    bzero(&sTheirBody[peer], sizeof(sTheirBody[peer]));
}

static s32 HasMoved(Player* player, Vec3f* pos, Vec3s* joints) {
    s32 i;

    if (Math_Vec3f_DistXYZ(&player->actor.world.pos, pos) > 8.0f) {
        return true;
    }
    // The first one is a place.
    for (i = 1; i < PLAYER_LIMB_MAX; i++) {
        Vec3s* joint = &player->skelAnime.jointTable[i];

        if ((ABS_ALT((s16)(joint->x - joints[i].x)) > 0x80) || (ABS_ALT((s16)(joint->y - joints[i].y)) > 0x80) ||
            (ABS_ALT((s16)(joint->z - joints[i].z)) > 0x80)) {
            return true;
        }
    }
    return false;
}

static s32 IsBack(PlayState* play, Player* player) {
    s32 peer = gLinkPeer;
    s32 i;

    if ((player->skelAnime.jointTable == NULL) || (sTheirBody[peer].frame == play->gameplayFrames)) {
        return false;
    }
    sTheirBody[peer].frame = play->gameplayFrames;
    if (++sTheirBody[peer].ticks > GONE_TICKS) {
        return true;
    }
    if (!HasMoved(player, &sTheirBody[peer].pos, sTheirBody[peer].joints)) {
        sTheirBody[peer].still++;
        return false;
    }
    if (sTheirBody[peer].still >= STILL_TICKS) {
        return true;
    }
    // The explosion is known a little earlier than how he stood there.
    sTheirBody[peer].still = 0;
    sTheirBody[peer].pos = player->actor.world.pos;
    for (i = 0; i < PLAYER_LIMB_MAX; i++) {
        sTheirBody[peer].joints[i] = player->skelAnime.jointTable[i];
    }
    return false;
}

// Returns whether he was drawn.
s32 Vest_DrawFriend(Actor* friend, PlayState* play, ActorFunc draw) {
    Player* player = (Player*)friend;
    NpcData* data = sTheirPieces[gLinkPeer];
    static Vec3f sParts[PLAYER_BODYPART_MAX];
    s32 i;

    if (!sIsTheirsGone[gLinkPeer]) {
        if (!(player->stateFlags1 & PLAYER_STATE1_DEAD)) {
            sIsTheirsDead[gLinkPeer] = false;
            return false;
        }
        if (!sIsTheirsDead[gLinkPeer]) {
            if (!ClearPieces(gLinkPeer)) {
                return false;
            }
            InitBody(sTheirPieces[gLinkPeer], player, draw);
            sIsTheirsDead[gLinkPeer] = true;
            data = sTheirPieces[gLinkPeer];
        }
        data->originalDraw = draw;
        UpdateBody(play, data);
        Dismember_Draw(friend, play, data);
        return true;
    }
    if (IsBack(play, player)) {
        Vest_ForgetFriend(gLinkPeer);
        return false;
    }
    if (sTheirFrames[gLinkPeer] == 0) {
        sTheirFrames[gLinkPeer] = 1;
        InitBody(data, player, draw);
        data->severRequest = SEVER_ALL;
    }
    data->skelAnime = &player->skelAnime;
    data->originalDraw = draw;
    for (i = 0; i < PLAYER_BODYPART_MAX; i++) {
        sParts[i] = player->bodyPartsPos[i];
    }
    player->stateFlags3 |= PLAYER_STATE3_1; // Don't put the feet on the ground
    Dismember_Draw(friend, play, data);
    data->isEaten = true;
    // His name stays where he was, and there are no feet to have a shadow.
    for (i = 0; i < PLAYER_BODYPART_MAX; i++) {
        player->bodyPartsPos[i] = sParts[i];
    }
    friend->shape.feetPos[0].y = friend->shape.feetPos[1].y = BGCHECK_Y_MIN;
    return true;
}

static s32 IsInterrupted(PlayState* play) {
    return (play->csCtx.state != CS_STATE_IDLE) || (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) ||
           (play->transitionTrigger != TRANS_TRIGGER_OFF);
}

static void Vest_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;

    sVest.timer++;
    if (sVest.phase == VEST_BLOWN_UP) {
        if (sVest.timer == DEATH_DELAY) {
            Die(play, player);
        } else if ((sVest.timer >= FADE_DELAY) && (play->gameOverCtx.state == GAMEOVER_DEATH_WAIT_GROUND)) {
            play->gameOverCtx.state = GAMEOVER_DEATH_FADE_OUT;
        }
        return;
    }

    if ((sVest.phase == VEST_IDLE) || IsInterrupted(play)) {
        // The day ended, for example.
        AudioSfx_StopById(NA_SE_PL_TRANSFORM_VOICE);
        sVest.phase = VEST_IDLE;
        thisx->update = sVest.playerUpdate;
        func_8085B384(player, play); // Stand idle
        return;
    }
    Actor_SetFocus(thisx, 25.0f);
    UpdateFuse(play, player);
}

static void Start(PlayState* play, Player* player) {
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player); // Ends the sword swing
    player->stateFlags1 &= ~PLAYER_STATE1_CHARGING_SPIN_ATTACK;
    Player_InitItemAction(play, player, PLAYER_IA_NONE);
    player->heldItemId = ITEM_FE;
    Player_SetModelGroup(player, PLAYER_MODELGROUP_DEFAULT);
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    bzero(&player->headLimbRot, sizeof(player->headLimbRot));
    bzero(&player->upperLimbRot, sizeof(player->upperLimbRot));
    player->upperLimbYawSecondary = 0;
    PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_cl_setmask, 2.0f / 3.0f, SCREAM_FRAME,
                           Animation_GetLastFrame(&gPlayerAnim_cl_setmask), ANIMMODE_ONCE, -4.0f);

    sVest.phase = VEST_FUSE;
    sVest.timer = 0;
    sVest.nextBeep = 0;
    sVest.playerUpdate = player->actor.update;
    player->actor.update = Vest_PlayerUpdate;
}

void Vest_PreUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if ((player == NULL) || (sVest.phase != VEST_IDLE) || (player->transformation != PLAYER_FORM_HUMAN) ||
        (player->currentMask != PLAYER_MASK_BLAST)) {
        return;
    }
    player->blastMaskTimer = 0;
    if (!CHECK_BTN_ALL(CONTROLLER1(&play->state)->press.button, BTN_B)) {
        return;
    }
    if (IsPlayerReady(play, player)) {
        Start(play, player);
    } else {
        // Keep the game's own, harmless explosion from happening while he jumps, for example.
        player->blastMaskTimer = 5;
        sVest.isBlocked = true;
    }
}

void Vest_PostUpdate(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (sVest.isBlocked && (player != NULL)) {
        player->blastMaskTimer = 0;
    }
    sVest.isBlocked = false;
}
