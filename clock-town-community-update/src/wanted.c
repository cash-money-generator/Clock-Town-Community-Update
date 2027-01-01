#include "base.h"
#include "link.h"
#include "recomputils.h"
#include "recompconfig.h"

// An experimental wanted level of up to six stars. The more trouble the player makes, the more guards come running.
//
// Guards that aren't already in the area appear out of sight. Their model is loaded like that of any other character, in
// the space the area leaves free, so the game cleans it up by itself.

#define MAX_STARS 6
#define CALM_FRAMES 2000 // Lose the first star after 60 seconds out of sight, or twice that with guards around
#define CALM_FRAMES_PER_STAR 400 // 10 seconds longer for every star, twice that with guards around
#define MAX_SENT_BODIES 50 // When bodies are kept
#define RISE_FRAMES 120 // At most one more star every 6 seconds
#define WAVE_FRAMES 1200 // No more guards after a minute, even if some are left
#define MAX_SENT 12
#define STAR_TEX_SIZE 32
#define STAR_SIZE 13
#define STAR_GAP 14

static const s16 sThresholds[MAX_STARS + 1] = { 0, 10, 35, 80, 150, 250, 380 };

// These stay when the player goes to another area.
static s16 sPoints;
static s16 sCalm;
static u8 sStars;
static s16 sBlink;
static s16 sRiseWait;
static u8 sIsPaused; // Someone else is doing the killing
static s16 sSpawnTimer;
static s16 sSpawnTries;

// Guards come in waves, with some time to breathe in between.
static s16 sWaveLeft; // Guards still to be sent
static s16 sWaveTime; // 0 between waves
static s16 sBreak;

// For testing
static s8 sFixedStars = -1; // The level chosen in the settings, which doesn't change by itself
static s8 sLastSetting = -1;
static s16 sMapWasOff;

static u8 sStarTex[STAR_TEX_SIZE * STAR_TEX_SIZE] __attribute__((aligned(8)));
static u8 sHasStarTex;

// Switched on or off in the debug menu, by anyone. It lasts until the setting itself changes, or that of the host.
static s8 sSwitch = -1;
static u32 sSwitchedSetting;

s32 Wanted_IsEnabled(void) {
    u32 setting = GET_SETTING(u32, "wanted_level");

    if (setting != sSwitchedSetting) {
        sSwitchedSetting = setting;
        sSwitch = -1;
    }
    return (sSwitch >= 0) ? sSwitch : (setting == 0);
}

// -1 if nobody has touched it
s32 Wanted_GetSwitch(void) {
    Wanted_IsEnabled();
    return sSwitch;
}

void Wanted_Switch(s32 isOn) {
    Wanted_IsEnabled();
    sSwitch = isOn != 0;
    if (!sSwitch) {
        Wanted_Clear();
    }
}

s32 Wanted_GetStars(void) {
    return Wanted_IsEnabled() ? sStars : 0;
}

void Wanted_Clear(void) {
    sPoints = sCalm = sBlink = sRiseWait = sSpawnTimer = sSpawnTries = 0;
    sWaveLeft = sWaveTime = sBreak = 0;
    sStars = 0;
}

void Wanted_AddCrime(Actor* victim, s32 isDead) {
    // Defending yourself against the guards doesn't count for much more than attacking anyone else.
    s32 points = isDead ? 9 : 1;

    if (!Wanted_IsEnabled() || sIsPaused) {
        return;
    }
    if (Guard_IsGuard(victim)) {
        points += isDead ? 3 : 1;
    }
    sPoints = MIN(sPoints + points, sThresholds[MAX_STARS] + 60);
    sCalm = 0;
}

void Wanted_Provoke(void) {
    sCalm = 0;
}

void Wanted_SetPaused(s32 isPaused) {
    sIsPaused = isPaused;
}

static void SetStars(s32 stars) {
    Wanted_Clear();
    sStars = stars;
    sPoints = sThresholds[stars];
    sRiseWait = RISE_FRAMES;
    sBlink = 40;
    Audio_PlaySfx((stars > 0) ? NA_SE_SY_FOUND : NA_SE_SY_CANCEL);
}

void Wanted_SetStars(s32 stars) {
    sFixedStars = -1;
    SetStars(stars);
}

// Hold L and press the D-Pad: right for one star more, left for one less, up for all six, and down for none.
static void CheckHotkeys(PlayState* play) {
    Input* input = CONTROLLER1(&play->state);
    u16 dpad = BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT;
    u16 pressed = input->press.button & dpad;
    s32 stars = sStars;

    if ((GET_SETTING(u32, "wanted_hotkeys") != 0) || !CHECK_BTN_ALL(input->cur.button, BTN_L)) {
        return;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_L)) {
        sMapWasOff = R_MINIMAP_DISABLED;
    }
    // The D-Pad does nothing else meanwhile.
    input->press.button &= ~dpad;
    input->cur.button &= ~dpad;
    if (pressed == 0) {
        return;
    }
    if (pressed & BTN_DUP) {
        stars = MAX_STARS;
    } else if (pressed & BTN_DDOWN) {
        stars = 0;
    } else if (pressed & BTN_DRIGHT) {
        stars = MIN(stars + 1, MAX_STARS);
    } else {
        stars = MAX(stars - 1, 0);
    }
    sFixedStars = -1;
    SetStars(stars);
    R_MINIMAP_DISABLED = sMapWasOff; // L alone turns the map on or off.
}

void Wanted_PreUpdate(PlayState* play) {
    s32 setting;

    if (!Wanted_IsEnabled() || (gSaveContext.gameMode != GAMEMODE_NORMAL) ||
        (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        return;
    }
    // The first choice is the normal behavior, followed by zero to six stars.
    setting = GET_SETTING(u32, "wanted_set");
    if (setting != sLastSetting) {
        sLastSetting = setting;
        sFixedStars = CLAMP(setting - 1, -1, MAX_STARS);
    }
    CheckHotkeys(play);
    if (sFixedStars >= 0) {
        if (sStars != sFixedStars) {
            SetStars(sFixedStars);
        }
        sPoints = sThresholds[sStars];
        sCalm = 0;
    }
}

static void UpdateStars(void) {
    DECR(sRiseWait);
    if ((sStars < MAX_STARS) && (sPoints >= sThresholds[sStars + 1]) && (sRiseWait == 0)) {
        sStars++;
        sRiseWait = RISE_FRAMES;
        sCalm = 0;
        sBlink = 40;
        Audio_PlaySfx(NA_SE_SY_FOUND);
    }
}

static s32 GetGuardCount(s32 stars) {
    static const u8 sCounts[MAX_STARS + 1] = { 0, 1, 2, 3, 4, 5, 6 };

    return sCounts[stars];
}

static s32 IsInView(PlayState* play, Vec3f* pos) {
    s16 viewYaw = Math_Vec3f_Yaw(&play->view.eye, &play->view.at);
    s16 yaw = Math_Vec3f_Yaw(&play->view.eye, pos) - viewYaw;

    return ABS_ALT(yaw) < 0x2800;
}

static s32 CanSee(PlayState* play, Vec3f* a, Vec3f* b) {
    CollisionPoly* poly;
    Vec3f from = *a;
    Vec3f to = *b;
    Vec3f hit;
    s32 bgId;

    from.y += 32.0f;
    to.y += 32.0f;
    return !BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId);
}

// Adds a model to those of the area, if there is room for it.
s32 LoadObject(PlayState* play, s16 objectId) {
    ObjectContext* objectCtx = &play->objectCtx;
    s32 slot = Object_GetSlot(objectCtx, objectId);
    size_t size = gObjectTable[objectId].vromEnd - gObjectTable[objectId].vromStart;
    u8* segment;
    s32 i;

    if (slot > OBJECT_SLOT_NONE) {
        return Object_IsLoaded(objectCtx, slot);
    }
    // Wait until the area itself has finished loading.
    for (i = 0; i < objectCtx->numEntries; i++) {
        if (objectCtx->slots[i].id < 0) {
            return false;
        }
    }
    i = objectCtx->numEntries;
    if (i >= (ARRAY_COUNT(objectCtx->slots) - 1)) {
        return false;
    }
    segment = objectCtx->slots[i].segment;
    if ((segment == NULL) || (segment < (u8*)objectCtx->spaceStart) ||
        ((segment + size + 0x10) > (u8*)objectCtx->spaceEnd)) {
        return false;
    }
    DmaMgr_RequestSync(segment, gObjectTable[objectId].vromStart, size);
    objectCtx->slots[i].id = objectId;
    objectCtx->slots[i + 1].segment = (void*)ALIGN16((uintptr_t)segment + size);
    objectCtx->numEntries++;
    return true;
}

s32 Wanted_LoadGuardModel(PlayState* play) {
    return LoadObject(play, OBJECT_SDN);
}

static s32 FindSpawnPos(PlayState* play, Player* player, Vec3f* pos) {
    s32 isDriving = Vehicle_IsDriving();
    // Closer and closer if there is no good place, for small areas
    f32 dist = isDriving ? 1000.0f : MAX(900.0f - (sSpawnTries * 3.0f), 350.0f);
    s16 yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    CollisionPoly* poly;
    WaterBox* waterBox;
    f32 waterY;
    f32 floorY;

    dist += Rand_ZeroOne() * 100.0f;
    *pos = player->actor.world.pos;
    pos->x += Math_SinS(yaw) * dist;
    pos->z += Math_CosS(yaw) * dist;
    pos->y += 60.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, pos);
    if ((floorY <= BGCHECK_Y_MIN) || (fabsf(floorY - player->actor.world.pos.y) > 130.0f)) {
        return false;
    }
    pos->y = floorY;
    if (WaterBox_GetSurface1(play, &play->colCtx, pos->x, pos->z, &waterY, &waterBox) && (waterY > (floorY + 15.0f))) {
        return false;
    }
    // They run in a straight line, so there has to be one. Only appear in plain sight if there is no other way.
    return CanSee(play, pos, &player->actor.world.pos) && (!IsInView(play, pos) || (sSpawnTries > 60));
}

// For the other players. Where he came from is also how they know which one he is.
void Wanted_TellGuard(Actor* actor) {
    u32 words[4];

    words[0] = Link_Word(actor->home.pos.x);
    words[1] = Link_Word(actor->home.pos.y);
    words[2] = Link_Word(actor->home.pos.z);
    words[3] = (u16)actor->home.rot.y;
    Link_Send(LINK_GUARD, words, 4);
}

s32 Wanted_HasGuard(PlayState* play, const Vec3f* home) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        if ((actor->id == ACTOR_EN_HEISHI) && (actor->update != NULL) && (Math_Vec3f_DistXYZ(&actor->home.pos, home) < 1.0f)) {
            return true;
        }
    }
    return false;
}

// A guard who is already under the mod's control, or NULL if the area has no room for one
Actor* Wanted_SpawnGuard(PlayState* play, Vec3f* pos, s16 yaw) {
    Player* player = GET_PLAYER(play);
    s32 usesLatePost = CHECK_WEEKEVENTREG(WEEKEVENTREG_RESOLVED_MAYOR_MEETING) ||
                       ((gSaveContext.save.day == 3) && gSaveContext.save.isNight);
    Actor* actor;

    if (!Wanted_LoadGuardModel(play)) {
        return NULL;
    }
    // This kind of guard removes itself at the wrong time of the story, depending on its number.
    actor = Actor_Spawn(&play->actorCtx, play, ACTOR_EN_HEISHI, pos->x, pos->y, pos->z, 0, yaw, 0,
                        usesLatePost ? 0 : 1);
    if ((actor == NULL) || (actor->update == NULL)) {
        return NULL;
    }
    Actor_SetScale(actor, 0.01f);
    actor->xzDistToPlayer = Math_Vec3f_DistXZ(pos, &player->actor.world.pos);
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(pos, &player->actor.world.pos);
    actor->playerHeightRel = player->actor.world.pos.y - pos->y;
    if (!Reactions_TakeOver(play, actor, NULL)) {
        Actor_Kill(actor);
        return NULL;
    }
    GetNpcData(actor)->isSent = true;
    return actor;
}

static s32 SendGuard(PlayState* play, Player* player) {
    Vec3f pos;
    Actor* actor;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (FindSpawnPos(play, player, &pos)) {
            break;
        }
    }
    if (i == 3) {
        sSpawnTries = MIN(sSpawnTries + 1, 1000);
        return false;
    }
    sSpawnTries = 0;
    sSpawnTimer = 60 - (sStars * 6);
    actor = Wanted_SpawnGuard(play, &pos, Math_Vec3f_Yaw(&pos, &player->actor.world.pos));
    if (actor == NULL) {
        return false;
    }
    if (!Guard_Fight(play, actor, false)) {
        Actor_Kill(actor);
        return false;
    }
    if (Link_CanSend()) {
        Wanted_TellGuard(actor);
    }
    return true;
}

static void UpdateWaves(PlayState* play, Player* player, s32 stars, s32 fighting, s32 sent) {
    if (sBreak > 0) {
        sBreak--;
        return;
    }
    if (sWaveTime == 0) {
        sWaveLeft = 1 + stars; // Two guards at one star, seven at six
        sSpawnTimer = 0;
    }
    sWaveTime++;
    if ((DECR(sSpawnTimer) == 0) && (sWaveLeft > 0) && Guard_IsEnabled() && (fighting < GetGuardCount(stars)) &&
        (sent < MAX_SENT) && SendGuard(play, player)) {
        sWaveLeft--;
        return;
    }
    if (((sWaveLeft == 0) && (fighting == 0)) || (sWaveTime >= WAVE_FRAMES)) {
        // 30 seconds of peace at one star, 20 at six
        sBreak = 640 - (stars * 40);
        sWaveTime = 0;
    }
}

void Wanted_Update(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Actor* actor;
    Actor* oldest = NULL;
    f32 oldestDist = 300.0f;
    s32 stars = Wanted_GetStars();
    s32 fighting = 0;
    s32 sent = 0;
    s32 bodies = 0;
    s32 maxBodies;
    s32 isSeen = Army_IsNear();

    if ((player == NULL) || (player->actor.init != NULL)) {
        return;
    }
    if ((gSaveContext.gameMode != GAMEMODE_NORMAL) || (gSaveContext.save.saveInfo.playerData.health <= 0)) {
        Wanted_Clear(); // Busted
        return;
    }

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        NpcData* data;

        if (!Guard_IsGuard(actor) || (actor->update == NULL) || (actor->init != NULL)) {
            continue;
        }
        data = GetNpcData(actor);
        if (data->state == NPC_STATE_FIGHT) {
            fighting++;
            if (actor->xzDistToPlayer < 900.0f) {
                isSeen = true;
            }
        }
        if (!data->isSent) {
            continue;
        }
        if (!data->defeated || !Respawn_KeepsBodies()) {
            sent++;
        }
        if (data->defeated) {
            bodies++;
            if ((data->timer > 100) && (actor->xzDistToPlayer > oldestDist) && !IsInView(play, &actor->world.pos)) {
                oldest = actor;
                oldestDist = actor->xzDistToPlayer;
            }
        } else if (((actor->xzDistToPlayer > 1900.0f) || (((data->state == NPC_STATE_RETURNING) || (data->state == NPC_STATE_NORMAL)) &&
                     (actor->xzDistToPlayer > 250.0f))) &&
                   !IsInView(play, &actor->world.pos)) {
            Actor_Kill(actor);
        }
    }
    // Make room by clearing away bodies the player has left behind.
    maxBodies = Respawn_KeepsBodies() ? MAX_SENT_BODIES : 0;
    if (((maxBodies > 0) ? (bodies > maxBodies) : (sent > (MAX_SENT / 2))) && (oldest != NULL) && !Execution_IsActive() && !Feral_IsActive()) {
        Respawn_RemoveBody(oldest);
        Actor_Kill(oldest);
    }

    DECR(sBlink);
    if (Wanted_IsEnabled()) {
        UpdateStars();
        stars = Wanted_GetStars();
    }
    if ((stars == 0) || !IsSafeToAttack(play, player)) {
        return;
    }

    sCalm += isSeen ? 1 : 2;
    if (sCalm >= (CALM_FRAMES + (stars * CALM_FRAMES_PER_STAR))) {
        sCalm = 0;
        sStars--;
        sPoints = sThresholds[sStars];
        sBlink = 40;
        if (sStars == 0) {
            Wanted_Clear();
            sBlink = 40;
        }
        return;
    }

    if ((play->gameplayFrames % 15) == 0) {
        // Guards who are already here join in when they see the player.
        for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
            if (Guard_IsGuard(actor) && IsAttackable(actor, player) && (GetNpcData(actor)->state == NPC_STATE_NORMAL) &&
                (actor->xzDistToPlayer < 600.0f) && (fabsf(actor->playerHeightRel) < 120.0f) && Guard_IsEnabled() &&
                CanSee(play, &actor->world.pos, &player->actor.world.pos) && Reactions_TakeOver(play, actor, NULL)) {
                if (!Guard_Fight(play, actor, false)) {
                    Reactions_Return(actor);
                }
            }
        }
    }

    UpdateWaves(play, player, stars, fighting, sent);
}

// White with 16 levels of transparency
static void MakeStar(void) {
    s32 x;
    s32 y;
    s32 i;

    for (y = 0; y < STAR_TEX_SIZE; y++) {
        for (x = 0; x < STAR_TEX_SIZE; x++) {
            s32 covered = 0;

            for (i = 0; i < 16; i++) {
                f32 px = (x + ((i & 3) * 0.25f) + 0.125f) - (STAR_TEX_SIZE / 2.0f);
                f32 py = (STAR_TEX_SIZE * 0.53f) - (y + ((i >> 2) * 0.25f) + 0.125f);
                s32 sides = 0;
                s32 k;

                // Inside a five-pointed star means inside at least four of the five lines it's drawn with.
                for (k = 0; k < 5; k++) {
                    s16 angle = (s16)((k * 0x10000) / 5);

                    if (((px * Math_SinS(angle)) + (py * Math_CosS(angle))) < (STAR_TEX_SIZE * 0.485f * 0.309f)) {
                        sides++;
                    }
                }
                if (sides >= 4) {
                    covered++;
                }
            }
            sStarTex[(y * STAR_TEX_SIZE) + x] = 0xF0 | MIN(covered, 15);
        }
    }
    sHasStarTex = true;
}

void Wanted_Draw(PlayState* play) {
    s32 stars = Wanted_GetStars();
    s32 alpha = play->interfaceCtx.healthAlpha;
    s32 step = (STAR_TEX_SIZE * 1024) / STAR_SIZE;
    s32 i;

    if (((stars == 0) && (sBlink == 0)) || (alpha <= 0) || !Wanted_IsEnabled()) {
        return;
    }
    if (!sHasStarTex) {
        MakeStar();
    }

    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL39_Overlay(play->state.gfxCtx);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    for (i = 0; i < MAX_STARS; i++) {
        // The first star is on the left.
        s32 x = 300 - STAR_SIZE - ((MAX_STARS - 1 - i) * STAR_GAP);
        s32 y = 76;
        s32 isLit = (i < stars) && !((sBlink > 0) && ((sBlink / 5) & 1));

        gDPPipeSync(OVERLAY_DISP++);
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 0, 0, 0, (alpha * (isLit ? 220 : 110)) / 255);
        OVERLAY_DISP = Gfx_DrawTexRectIA8(OVERLAY_DISP, sStarTex, STAR_TEX_SIZE, STAR_TEX_SIZE, x + 1, y + 1, STAR_SIZE,
                                          STAR_SIZE, step, step);
        if (isLit) {
            gDPPipeSync(OVERLAY_DISP++);
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 200, 50, alpha);
            OVERLAY_DISP = Gfx_DrawTexRectIA8(OVERLAY_DISP, sStarTex, STAR_TEX_SIZE, STAR_TEX_SIZE, x, y, STAR_SIZE,
                                              STAR_SIZE, step, step);
        }
    }
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}
