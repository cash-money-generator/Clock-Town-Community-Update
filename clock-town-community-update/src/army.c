#include "base.h"
#include "link.h"
#include "tracks.h"
#include "gun_sound.h"
#include "guns.h"
#include "army_models.h"
#include "vehicle_pose.h"
#include "vehicle_sound.h"
#include "overlays/actors/ovl_En_Bom/z_en_bom.h"

extern Gfx gCircleShadowDL[];
void Player_DestroyHookshot(Player* player);
bool Attention_ActorOnScreen(PlayState* play, Actor* actor);

// With five stars the police sends a helicopter that circles around with a gunner in each door. With six stars the army
// takes over: tanks that run over everything and fire shells, and helicopters that also have rockets. They behave like the
// ones in GTA San Andreas.
//
// They aren't real actors, so the areas don't need any memory for them. Each only has an actor's data for its colliders.

#define MAX_TANKS 2
#define MAX_HELIS 2
#define HELI_SLOTS 3 // One more, for one that the player loses control of
#define MAX_UNITS (MAX_TANKS + HELI_SLOTS)
#define ALL_UNITS (MAX_UNITS * (1 + LINK_PEERS)) // After ours come those of the other players. Their games move them.
#define ALL_SHELLS (MAX_SHELLS * (1 + LINK_PEERS))
// Where those of the player in gLinkPeer start
#define FIRST_UNIT (MAX_UNITS * (1 + gLinkPeer))
#define FIRST_SHELL (MAX_SHELLS * (1 + gLinkPeer))
#define MAX_COLLIDERS 4 // Two for the body, and one for each gunner
#define EMPTY_FRAMES 240 // How long a helicopter without gunners stays around
#define GUNNER_BIT(side) (((side) > 0) ? 2 : 1)
#define GUNNER_INDEX(side) (((side) > 0) ? 1 : 0)
#define MAX_SHELLS 14 // And rockets
#define MAX_TRACERS 16
#define MAX_BLASTS 12
#define HELI_STARS 5
#define ARMY_STARS 6
#define ROCKET_SPEED 18.0f // At first
#define ROCKET_MAX_SPEED 46.0f
#define SALVO 4
#define TANK_HEALTH 18
#define HELI_HEALTH 7
#define HELI_SCALE 1.35f // So that a guard fits in the door
#define TURRET_HEIGHT 38.5f
#define SHELL_SPEED 42.0f
#define WRECK_FRAMES 260
#define GUARD_JOINTS 17
#define GUARD_LIMB_RIGHT_HAND 15
#define GUARD_SKELETON 0x0600D640 // gSoldierSkel
#define GUARD_HAND_DL 0x0600A9A8 // gSoldierRightHandWithSpearDL
#define HAND_MODEL_SIZE 140

typedef enum {
    UNIT_NONE,
    UNIT_ACTIVE,
    UNIT_CRASHING, // Only helicopters
    UNIT_WRECK,
} UnitState;

typedef struct {
    u8 state;
    u8 isHeli;
    u8 isArmy; // A helicopter with rockets
    u8 hasDetour;
    s8 side; // Which way around obstacles, or which gunner faces the player
    u8 gunners; // Those who are still there
    u8 isHooked; // The player is on his way
    s16 hookTime;
    s16 emptyTime;
    s16 health;
    s16 timer;
    s16 hitWait;
    f32 bulletDamage; // Until it adds up to a whole point
    s16 stuck;
    s16 reverse;
    s16 detour;
    s16 charge; // Above 0 it drives straight at the player, below 0 it holds its ground
    s16 fireWait;
    s16 burst;
    s16 run; // Above 0 it holds still and turns its nose towards the player, to fire its rockets
    s16 runWait;
    s16 aimTime;
    s16 salvo;
    s16 yaw;
    s16 turretYaw; // In the world
    s16 gunPitch;
    s16 pitch;
    s16 roll;
    s16 orbit;
    s16 rotor;
    f32 speed;
    f32 recoil;
    Vec3f pos;
    Vec3f velocity;
    Vec3f up; // Of the ground below a tank
    Vec3f aim; // Always a bit behind a moving player
    Vec3f way; // A place on the way to where a helicopter wants to be
    Vec3f bestWay;
    f32 bestCost;
    s16 wayTime; // 0 if it can go straight there
    s16 search;
    s16 blocked;
    Actor actor;
    Actor gunnerActors[2]; // Only something to aim at
    ColliderCylinder colliders[MAX_COLLIDERS];
} Unit;

typedef struct {
    s16 life;
    u8 isRocket;
    u8 isPlayers;
    Vec3f pos;
    Vec3f velocity;
} Shell;

typedef struct {
    s16 life;
    s16 slash; // How wide it is, in tenths, if it's what a blade leaves behind instead of a bullet
    Vec3f from;
    Vec3f to;
} Tracer;

static Unit sUnits[ALL_UNITS]; // Tanks first
static u8 sIsSeen[ALL_UNITS];
static u8 sWasShell[ALL_SHELLS];
static Shell sShells[ALL_SHELLS];
static Tracer sTracers[MAX_TRACERS];
static Actor* sBlasts[MAX_BLASTS];
static u32 sBlastFrames[MAX_BLASTS];
static s32 sNextTracer;
static s32 sNextBlast;
static s16 sTankWait;
static s16 sHeliWait;
static f32 sTread;
static f32 sRotorPitch;
static f32 sRotorVolume = 1.0f;
static f32 sShotPitch;
static f32 sCannonPitch = 0.75f;
// Nothing above 1: the game would ignore it, and use the volume of whatever played before it.
static f32 sLoud = 1.0f;

static ColliderCylinderInit sColliderInit = {
    {
        COL_MATERIAL_METAL,
        AT_NONE,
        AC_ON | AC_TYPE_PLAYER,
        OC1_ON | OC1_TYPE_PLAYER,
        OC2_TYPE_1,
        COLSHAPE_CYLINDER,
    },
    {
        ELEM_MATERIAL_UNK2,
        { 0x00000000, 0x00, 0x00 },
        { 0xF7CFFFFF, 0x00, 0x00 },
        ATELEM_NONE,
        ACELEM_ON | ACELEM_HOOKABLE,
        OCELEM_ON,
    },
    { 48, 66, 0, { 0, 0, 0 } },
};

// Colliders only work for actors with an update function.
static void Unit_Update(UNUSED Actor* thisx, UNUSED PlayState* play) {
}

static void ForgetNoise(void);
static void HurtPlayer(PlayState* play, Player* player, s32 damage, s16 yaw);

static s32 IsTheirs(Unit* unit) {
    return unit >= &sUnits[MAX_UNITS];
}

enum { HIT_DAMAGE, HIT_THROW, HIT_THROW_BURNING };

// The other game decides what that does to one of theirs.
static void SendHit(Unit* unit, s32 kind, s32 value, Vec3f* velocity) {
    u32 words[6];

    s32 place = unit - &sUnits[MAX_UNITS];

    words[0] = place % MAX_UNITS;
    words[1] = kind;
    words[2] = value;
    words[3] = (velocity != NULL) ? Link_Word(velocity->x) : 0;
    words[4] = (velocity != NULL) ? Link_Word(velocity->y) : 0;
    words[5] = (velocity != NULL) ? Link_Word(velocity->z) : 0;
    Link_SendTo(place / MAX_UNITS, LINK_UNIT_HIT, words, 6);
}

void Army_Reset(void) {
    bzero(sUnits, sizeof(sUnits));
    bzero(sShells, sizeof(sShells));
    bzero(sTracers, sizeof(sTracers));
    bzero(sBlasts, sizeof(sBlasts));
    ForgetNoise();
    sHeliWait = 40;
    sTankWait = 90;
}

// Whether something was hit by a shell of the army, and not by the player.
s32 Army_IsBlast(PlayState* play, Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_BLASTS; i++) {
        if ((actor != NULL) && (sBlasts[i] == actor) && ((play->gameplayFrames - sBlastFrames[i]) < 40)) {
            return true;
        }
    }
    return false;
}

// Whether one of them is close enough to keep the search going
s32 Army_IsNear(void) {
    s32 i;

    for (i = 0; i < MAX_UNITS; i++) {
        if ((sUnits[i].state == UNIT_ACTIVE) && (sUnits[i].actor.xzDistToPlayer < 700.0f)) {
            return true;
        }
    }
    return false;
}

static f32 GetFloor(PlayState* play, f32 x, f32 y, f32 z) {
    CollisionPoly* poly;
    Vec3f pos;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
}

static s32 IsBlocked(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit, s32 floorsToo) {
    CollisionPoly* poly;
    s32 bgId;

    return BgCheck_EntityLineTest1(&play->colCtx, from, to, hit, &poly, true, floorsToo, floorsToo, true, &bgId);
}

static s32 IsOnScreen(PlayState* play, Vec3f* pos) {
    s16 yaw = Math_Vec3f_Yaw(&play->view.eye, pos) - Math_Vec3f_Yaw(&play->view.eye, &play->view.at);

    return ABS_ALT(yaw) < 0x2600;
}

static void GetPlayerCenter(Player* player, Vec3f* pos) {
    *pos = player->actor.world.pos;
    pos->y += (player->transformation == PLAYER_FORM_DEKU) ? 14.0f : 26.0f;
}

static void Smoke(PlayState* play, Vec3f* pos, f32 spread, s16 scale, s32 isDark) {
    static Color_RGBA8 sDarkPrim = { 45, 42, 40, 200 };
    static Color_RGBA8 sDarkEnv = { 10, 10, 10, 200 };
    static Color_RGBA8 sLightPrim = { 200, 195, 185, 160 };
    static Color_RGBA8 sLightEnv = { 130, 125, 115, 160 };
    Vec3f at = *pos;
    Vec3f velocity = { 0.0f, 1.8f, 0.0f };
    Vec3f accel = { 0.0f, 0.1f, 0.0f };

    at.x += Rand_CenteredFloat(spread);
    at.y += Rand_CenteredFloat(spread * 0.4f);
    at.z += Rand_CenteredFloat(spread);
    velocity.x = Rand_CenteredFloat(1.5f);
    velocity.z = Rand_CenteredFloat(1.5f);
    func_800B0DE0(play, &at, &velocity, &accel, isDark ? &sDarkPrim : &sLightPrim, isDark ? &sDarkEnv : &sLightEnv,
                  scale, 14);
}

// Everyone near a shot of the army runs away, just like when the player shoots. Where it was fired and where it hit count.
static Vec3f sNoises[2];
static u8 sHasNoise[2];

static void AddNoise(const Vec3f* pos, s32 isHit) {
    sNoises[isHit] = *pos;
    sHasNoise[isHit] = true;
}

static void ForgetNoise(void) {
    sHasNoise[0] = sHasNoise[1] = false;
}

// Once everyone's place is known, and not for every single bullet
void Army_ScarePeople(PlayState* play, Player* player) {
    s32 which = (play->gameplayFrames >> 2) & 1;
    CollisionPoly* poly;
    f32 floorY;

    if (((play->gameplayFrames & 3) != 2) || !sHasNoise[which]) {
        return;
    }
    sHasNoise[which] = false;
    // Helicopters are high up, but not too high to be heard.
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &sNoises[which]);
    if (floorY > BGCHECK_Y_MIN) {
        sNoises[which].y = floorY;
    }
    Reactions_HearShot(play, player, &sNoises[which]);
}

enum { BLAST_BIG = 1, BLAST_ROCKET = 2, BLAST_PLAYERS = 4, BLAST_ARMY = 8 };

static void ShowBlast(PlayState* play, Vec3f* pos, s32 isBig, s32 isRocket, s32 isPlayers);

static void Explode(PlayState* play, Vec3f* pos, s32 isBig, Shell* shell) {
    s32 isRocket = (shell != NULL) && shell->isRocket;
    s32 isPlayers = (shell != NULL) && shell->isPlayers;
    // The third angle adds to the damage. Rockets come four at a time, so each does less.
    EnBom* bomb = (EnBom*)Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOM, pos->x, pos->y, pos->z,
                                      BOMB_EXPLOSIVE_TYPE_BOMB, 0, isRocket ? 0x0200 : 0x0800, BOMB_TYPE_BODY);

    if (bomb != NULL) {
        bomb->timer = 0;
    }
    if ((bomb != NULL) && !isPlayers) {
        sBlasts[sNextBlast] = &bomb->actor;
        sBlastFrames[sNextBlast] = play->gameplayFrames;
        sNextBlast = (sNextBlast + 1) % MAX_BLASTS;
    }
    if (Link_CanSend()) {
        u32 words[4];
        s32 i;

        words[0] = Link_Word(pos->x);
        words[1] = Link_Word(pos->y);
        words[2] = Link_Word(pos->z);
        words[3] = BLAST_ARMY | (isBig ? BLAST_BIG : 0) | (isRocket ? BLAST_ROCKET : 0) | (isPlayers ? BLAST_PLAYERS : 0);
        Link_Send(LINK_BLAST, words, 4);
        // The bomb itself can't reach the other players from here.
        for (i = 0; i < LINK_PEERS; i++) {
            Player* friend = Link_GetFriend(i);

            if (!isPlayers && (friend != NULL) && (Math_Vec3f_DistXYZ(pos, &friend->actor.world.pos) < 75.0f)) {
                Link_HurtFriend(&friend->actor, isRocket ? 4 : 12, 7, Math_Vec3f_Yaw(pos, &friend->actor.world.pos));
            }
        }
    }
    ShowBlast(play, pos, isBig, isRocket, isPlayers);
}

static void ShowBlast(PlayState* play, Vec3f* pos, s32 isBig, s32 isRocket, s32 isPlayers) {
    static Vec3f sZero;
    f32 near = CLAMP(1.1f - (Math_Vec3f_DistXYZ(pos, &GET_PLAYER(play)->actor.world.pos) / 1400.0f), 0.0f, 1.0f);
    s32 i;

    AddNoise(pos, true);
    if (near > 0.1f) {
        GunSound_PlayExplosion(near * (isRocket ? 0.8f : 1.0f));
        Actor_RequestQuake(play, (s16)((isRocket ? 9.0f : 14.0f) * near), isRocket ? 12 : 20);
    }
    for (i = 0; i < (isBig ? 4 : 1); i++) {
        Vec3f at = *pos;

        at.x += Rand_CenteredFloat(isBig ? 80.0f : 10.0f);
        at.y += Rand_ZeroOne() * (isBig ? 50.0f : 10.0f);
        at.z += Rand_CenteredFloat(isBig ? 80.0f : 10.0f);
        EffectSsBomb2_SpawnLayered(play, &at, &sZero, &sZero, isBig ? 130 : 90, isBig ? 26 : 18);
        Smoke(play, &at, 30.0f, 260, true);
    }
    Vehicle_Blast(play, pos, isBig ? 130.0f : 85.0f, isPlayers);
}

// The last hit has to go through the player's own code, which knows how to die.
static void HurtPlayer(PlayState* play, Player* player, s32 damage, s16 yaw) {
    s16 health = gSaveContext.save.saveInfo.playerData.health;

    if ((health <= 0) || Vest_IsActive()) {
        return;
    }
    if (Vehicle_IsDriving()) {
        if (health > damage) {
            Health_ChangeBy(play, -damage);
        } else {
            Vehicle_Eject();
        }
    } else if (health > damage) {
        Health_ChangeBy(play, -damage);
    } else {
        func_800B8D50(play, NULL, 5.0f, yaw, 6.0f, damage);
        return;
    }
    Flinch_Hit(play, player, -1, yaw);
}

static void AddTracer(Vec3f* from, Vec3f* to) {
    Tracer* tracer = &sTracers[sNextTracer];

    sNextTracer = (sNextTracer + 1) % MAX_TRACERS;
    tracer->from = *from;
    tracer->to = *to;
    tracer->life = 2;
    tracer->slash = 0;
}

#define SLASH_BIT 0x1000 // Instead of the number of a unit

static void AddSlash(Vec3f* from, Vec3f* to, s32 width) {
    s32 place = sNextTracer;

    AddTracer(from, to);
    sTracers[place].life = 6;
    sTracers[place].slash = CLAMP(width, 1, 100);
}

void Army_AddSlash(Vec3f* from, Vec3f* to, f32 width) {
    u32 words[7];

    AddSlash(from, to, (s32)(width * 10.0f));
    if (Link_CanSend()) {
        words[0] = SLASH_BIT | (u32)(width * 10.0f);
        words[1] = Link_Word(from->x);
        words[2] = Link_Word(from->y);
        words[3] = Link_Word(from->z);
        words[4] = Link_Word(to->x);
        words[5] = Link_Word(to->y);
        words[6] = Link_Word(to->z);
        Link_Send(LINK_TRACER, words, 7);
    }
}

// How far a point is from the line between two others
static f32 GetDistToLine(Vec3f* point, Vec3f* from, Vec3f* to) {
    Vec3f line;
    Vec3f offset;
    f32 lengthSq;
    f32 along;

    line.x = to->x - from->x;
    line.y = to->y - from->y;
    line.z = to->z - from->z;
    offset.x = point->x - from->x;
    offset.y = point->y - from->y;
    offset.z = point->z - from->z;
    lengthSq = SQ(line.x) + SQ(line.y) + SQ(line.z);
    along = (lengthSq > 0.01f) ? (((offset.x * line.x) + (offset.y * line.y) + (offset.z * line.z)) / lengthSq) : 0.0f;
    along = CLAMP(along, 0.0f, 1.0f);
    offset.x -= line.x * along;
    offset.y -= line.y * along;
    offset.z -= line.z * along;
    return sqrtf(SQ(offset.x) + SQ(offset.y) + SQ(offset.z));
}

// The same AK as the player's, but a third faster: ten shots a second
static void PlayShot(PlayState* play, Unit* unit, Vec3f* muzzle) {
    f32 dist = Math_Vec3f_DistXYZ(&play->view.eye, muzzle);
    s16 side = Math_Vec3f_Yaw(&play->view.eye, muzzle) - Math_Vec3f_Yaw(&play->view.eye, &play->view.at);
    f32 loudness = 0.75f * (1.0f - (CLAMP(dist - 350.0f, 0.0f, 1500.0f) / 1800.0f));

    if (!GunSound_PlayGunner(loudness, -Math_SinS(side))) {
        sShotPitch = 1.35f + (Rand_ZeroOne() * 0.15f);
        AudioSfx_PlaySfx(NA_SE_PL_DEKUNUTS_FIRE, &unit->actor.projectedPos, 4, &sShotPitch, &sLoud,
                         &gSfxDefaultReverb);
    }
}

static void FireBullet(PlayState* play, Player* player, Unit* unit, Vec3f* muzzle) {
    Vec3f center;
    Vec3f end;
    Vec3f hit;
    s16 yaw;

    end.x = muzzle->x + ((unit->aim.x + Rand_CenteredFloat(44.0f) - muzzle->x) * 1.25f);
    end.y = muzzle->y + ((unit->aim.y + Rand_CenteredFloat(36.0f) - muzzle->y) * 1.25f);
    end.z = muzzle->z + ((unit->aim.z + Rand_CenteredFloat(44.0f) - muzzle->z) * 1.25f);
    if (IsBlocked(play, muzzle, &end, &hit, true)) {
        end = hit;
    }
    PlayShot(play, unit, muzzle);

    GetPlayerCenter(player, &center);
    if (GetDistToLine(&center, muzzle, &end) < 13.0f) {
        yaw = Math_Vec3f_Yaw(muzzle, &center);
        end = center;
        if ((player->stateFlags1 & PLAYER_STATE1_400000) &&
            (ABS_ALT((s16)(yaw + 0x8000 - player->actor.shape.rot.y)) < 0x3000)) {
            // Stopped by his shield
            CollisionCheck_SpawnShieldParticlesMetalSound(play, &end, &player->actor.projectedPos);
        } else if (Vehicle_IsDriving() && (Rand_ZeroOne() < 0.6f)) {
            CollisionCheck_SpawnShieldParticlesMetalSound(play, &end, &player->actor.projectedPos);
        } else {
            HurtPlayer(play, player, 2, yaw);
            Blood_SpawnDroplets(play, &center, 3, 2.0f, 3.0f);
        }
    } else {
        Smoke(play, &end, 4.0f, 50, false);
    }
    if (Water_Shoot(play, muzzle, &end, 1.0f)) {
        // The streak ends there.
        f32 waterY;

        if (Water_GetSurface(play, end.x, end.z, &waterY) && (end.y < waterY)) {
            f32 part = (muzzle->y - waterY) / MAX(muzzle->y - end.y, 1.0f);

            end.x = muzzle->x + ((end.x - muzzle->x) * part);
            end.y = waterY;
            end.z = muzzle->z + ((end.z - muzzle->z) * part);
        }
    }
    AddTracer(muzzle, &end);
    if (Link_CanSend()) {
        u32 words[7];

        words[0] = unit - sUnits;
        words[1] = Link_Word(muzzle->x);
        words[2] = Link_Word(muzzle->y);
        words[3] = Link_Word(muzzle->z);
        words[4] = Link_Word(end.x);
        words[5] = Link_Word(end.y);
        words[6] = Link_Word(end.z);
        Link_Send(LINK_TRACER, words, 7);
    }
    AddNoise(muzzle, false);
    AddNoise(&end, true);
}

static void FireShell(PlayState* play, Vec3f* muzzle, Vec3f* dir) {
    s32 i;

    AddNoise(muzzle, false);
    for (i = 0; i < MAX_SHELLS; i++) {
        Shell* shell = &sShells[i];

        if (shell->life == 0) {
            shell->isRocket = shell->isPlayers = false;
            shell->life = 45;
            shell->pos = *muzzle;
            shell->velocity.x = (dir->x * SHELL_SPEED) + Rand_CenteredFloat(1.6f);
            shell->velocity.y = (dir->y * SHELL_SPEED) + Rand_CenteredFloat(1.0f);
            shell->velocity.z = (dir->z * SHELL_SPEED) + Rand_CenteredFloat(1.6f);
            break;
        }
    }
    for (i = 0; i < 5; i++) {
        Smoke(play, muzzle, 14.0f, 110, false);
    }
}

static void FireRocket(PlayState* play, Vec3f* muzzle, Vec3f* dir, f32 speed, s32 isPlayers) {
    f32 near = CLAMP(1.1f - (Math_Vec3f_DistXYZ(&play->view.eye, muzzle) / 1500.0f), 0.25f, 0.9f);
    s32 i;

    AddNoise(muzzle, false);
    for (i = 0; i < MAX_SHELLS; i++) {
        Shell* shell = &sShells[i];

        if (shell->life == 0) {
            shell->life = 60;
            shell->isRocket = true;
            shell->isPlayers = isPlayers;
            shell->pos = *muzzle;
            shell->velocity.x = dir->x * speed;
            shell->velocity.y = dir->y * speed;
            shell->velocity.z = dir->z * speed;
            break;
        }
    }
    Smoke(play, muzzle, 6.0f, 90, false);
    Smoke(play, muzzle, 6.0f, 90, false);
    GunSound_Play(&gSfxDefaultPos, GUN_SOUND_CANNON, 0.85f + (Rand_ZeroOne() * 0.1f), near);
}

// The player's rockets explode on whoever they fly past, and not only on walls.
static s32 HitsSomeone(PlayState* play, Vec3f* from, Vec3f* to) {
    static const u8 sCategories[] = { ACTORCAT_ENEMY, ACTORCAT_NPC, ACTORCAT_BOSS };
    Vec3f center;
    s32 i;

    for (i = 0; i < ALL_UNITS; i++) {
        center = sUnits[i].pos;
        center.y += 38.0f;
        if ((sUnits[i].state == UNIT_ACTIVE) && (GetDistToLine(&center, from, to) < (sUnits[i].isHeli ? 52.0f : 62.0f))) {
            return true;
        }
    }
    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_IsPvp() ? Link_GetFriend(i) : NULL;

        if (friend != NULL) {
            center = friend->actor.world.pos;
            center.y += 26.0f;
            if (!Vehicle_IsTogether(i) && (GetDistToLine(&center, from, to) < 32.0f)) {
                return true;
            }
        }
    }
    for (i = 0; i < ARRAY_COUNT(sCategories); i++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[sCategories[i]].first; actor != NULL; actor = actor->next) {
            center = actor->world.pos;
            center.y += 26.0f;
            if ((actor->update != NULL) && (actor->draw != NULL) && (GetDistToLine(&center, from, to) < 32.0f)) {
                return true;
            }
        }
    }
    return false;
}

// They get faster until their fuel burns out, and whistle like fireworks.
static void PushRocket(PlayState* play, Shell* shell, s32 isLoud) {
    static Vec3f sSoundPos;
    f32 speed = sqrtf(SQ(shell->velocity.x) + SQ(shell->velocity.y) + SQ(shell->velocity.z));
    f32 w;

    if ((speed < ROCKET_MAX_SPEED) && (speed > 1.0f)) {
        f32 faster = MIN(1.13f, ROCKET_MAX_SPEED / speed);

        shell->velocity.x *= faster;
        shell->velocity.y *= faster;
        shell->velocity.z *= faster;
    }
    if (isLoud) {
        SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &shell->pos, &sSoundPos, &w);
        AudioSfx_PlaySfx(NA_SE_EV_FIREWORKS_LAUNCH - SFX_FLAG, &sSoundPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    }
}

static void UpdateShells(PlayState* play, Player* player) {
    Vec3f center;
    s32 isLoud = true;
    s32 i;

    GetPlayerCenter(player, &center);
    for (i = 0; i < MAX_SHELLS; i++) {
        Shell* shell = &sShells[i];
        Vec3f from = shell->pos;
        Vec3f hit;

        if (shell->life == 0) {
            continue;
        }
        shell->life--;
        if (shell->isRocket) {
            PushRocket(play, shell, isLoud);
            isLoud = false; // One of them is enough.
        } else {
            shell->velocity.y -= 0.2f;
        }
        shell->pos.x += shell->velocity.x;
        shell->pos.y += shell->velocity.y;
        shell->pos.z += shell->velocity.z;
        if (IsBlocked(play, &from, &shell->pos, &hit, true)) {
            // A little in front of whatever it hit
            hit.x -= shell->velocity.x * 0.15f;
            hit.y -= shell->velocity.y * 0.15f;
            hit.z -= shell->velocity.z * 0.15f;
            shell->life = 0;
        } else if (shell->isPlayers ? HitsSomeone(play, &from, &shell->pos)
                                    : (GetDistToLine(&center, &from, &shell->pos) < 20.0f)) {
            hit = shell->isPlayers ? shell->pos : center;
            shell->life = 0;
        } else {
            hit = shell->pos;
            Smoke(play, &from, 3.0f, 60, false);
        }
        if (shell->life == 0) {
            Explode(play, &hit, false, shell);
        }
    }
}

static void SetActorPos(PlayState* play, Unit* unit) {
    Actor* actor = &unit->actor;

    actor->prevPos = actor->world.pos;
    actor->world.pos = unit->pos;
    actor->focus.pos = unit->pos;
    actor->focus.pos.y += 40.0f;
    actor->shape.rot.y = actor->world.rot.y = unit->yaw;
    actor->speed = unit->speed;
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(&unit->pos, &GET_PLAYER(play)->actor.world.pos);
    actor->xzDistToPlayer = Math_Vec3f_DistXZ(&unit->pos, &GET_PLAYER(play)->actor.world.pos);
    actor->xyzDistToPlayerSq = SQ(actor->xzDistToPlayer) + SQ(unit->pos.y - GET_PLAYER(play)->actor.world.pos.y);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &actor->focus.pos, &actor->projectedPos,
                                 &actor->projectedW);
}

static void InitActor(PlayState* play, Unit* unit) {
    s32 i;

    unit->actor.id = ACTOR_EN_TEST; // Nothing that the game treats in a special way
    unit->actor.category = ACTORCAT_PROP;
    unit->actor.hintId = TATL_HINT_ID_NONE;
    unit->actor.attentionRangeType = ATTENTION_RANGE_5;
    unit->actor.update = Unit_Update;
    unit->actor.colChkInfo.mass = MASS_IMMOVABLE;
    unit->actor.colChkInfo.health = 1;
    for (i = 0; i < MAX_COLLIDERS; i++) {
        Collider_InitAndSetCylinder(play, &unit->colliders[i], &unit->actor, &sColliderInit);
    }
}

static Unit* StartUnit(PlayState* play, s32 isHeli, Vec3f* pos) {

    Unit* unit = NULL;
    s32 i;

    for (i = isHeli ? MAX_TANKS : 0; i < (isHeli ? MAX_UNITS : MAX_TANKS); i++) {
        if (sUnits[i].state == UNIT_NONE) {
            unit = &sUnits[i];
            break;
        }
    }
    if (unit == NULL) {
        return NULL;
    }
    bzero(unit, sizeof(*unit));
    unit->state = UNIT_ACTIVE;
    unit->isHeli = isHeli;
    unit->health = isHeli ? HELI_HEALTH : TANK_HEALTH;
    unit->pos = *pos;
    unit->up.y = 1.0f;
    unit->side = (Rand_ZeroOne() < 0.5f) ? -1 : 1;
    unit->fireWait = 50;
    unit->runWait = 100;
    InitActor(play, unit);
    unit->gunners = isHeli ? (GUNNER_BIT(-1) | GUNNER_BIT(1)) : 0;
    unit->yaw = unit->turretYaw = Math_Vec3f_Yaw(pos, &GET_PLAYER(play)->actor.world.pos);
    GetPlayerCenter(GET_PLAYER(play), &unit->aim);
    SetActorPos(play, unit);
    return unit;
}

static s32 GetHitDamage(u32 dmgFlags, s32 isHeli) {
    if (dmgFlags & DMG_POWDER_KEG) {
        return 24;
    }
    if (dmgFlags & DMG_EXPLOSIVES) {
        return isHeli ? 7 : 6;
    }
    if (dmgFlags & (DMG_GORON_PUNCH | DMG_GORON_POUND | DMG_GORON_SPIKES)) {
        return 4;
    }
    if (dmgFlags & (DMG_FIRE_ARROW | DMG_ICE_ARROW | DMG_LIGHT_ARROW)) {
        return 3;
    }
    return ((dmgFlags & DMG_NORMAL_ARROW) && isHeli) ? 2 : 1;
}

static void DamageUnit(PlayState* play, Unit* unit, s32 damage);

static void UpdateHits(PlayState* play, Unit* unit) {
    s32 damage = 0;
    s32 i;

    DECR(unit->hitWait);
    for (i = 0; i < (unit->isHeli ? MAX_COLLIDERS : 2); i++) {
        ColliderCylinder* collider = &unit->colliders[i];

        if ((collider->base.acFlags & AC_HIT) && (collider->elem.acHitElem != NULL) &&
            !Army_IsBlast(play, collider->base.ac)) {
            damage = MAX(damage, GetHitDamage(collider->elem.acHitElem->atDmgInfo.dmgFlags, unit->isHeli));
        }
        collider->base.acFlags &= ~AC_HIT;
    }
    if ((damage == 0) || (unit->hitWait > 0) || (unit->state != UNIT_ACTIVE)) {
        return;
    }
    unit->hitWait = 10;
    DamageUnit(play, unit, damage);
}

static void DamageUnit(PlayState* play, Unit* unit, s32 damage) {
    if (IsTheirs(unit)) {
        SendHit(unit, HIT_DAMAGE, damage, NULL);
        return;
    }
    unit->health -= damage;
    Wanted_Provoke();
    if (unit->health > 0) {
        return;
    }
    unit->timer = 0;
    if (unit->isHeli) {
        unit->state = UNIT_CRASHING;
        Actor_PlaySfx(&unit->actor, NA_SE_IT_BOMB_EXPLOSION);
        sHeliWait = 600;
    } else {
        unit->state = UNIT_WRECK;
        unit->gunPitch = 0x600; // The barrel droops.
        Explode(play, &unit->actor.focus.pos, true, NULL);
        sTankWait = 700;
    }
}

static void SetHeliMatrix(Unit* unit);

static void GetGunnerPos(Unit* unit, s32 side, f32 x, f32 height, Vec3f* pos) {
    Vec3f offset;

    offset.x = side * x;
    offset.y = height;
    offset.z = 0.0f;
    Matrix_Push();
    SetHeliMatrix(unit);
    Matrix_MultVec3f(&offset, pos);
    Matrix_Pop();
}

static void SetGunnerColliders(PlayState* play, Unit* unit) {
    s32 side;

    for (side = -1; side <= 1; side += 2) {
        ColliderCylinder* collider = &unit->colliders[2 + GUNNER_INDEX(side)];
        Vec3f pos;

        if (!(unit->gunners & GUNNER_BIT(side)) || (unit->state != UNIT_ACTIVE)) {
            continue;
        }
        GetGunnerPos(unit, side, 32.0f, 2.0f, &pos);
        collider->dim.radius = 17;
        collider->dim.height = 58;
        collider->dim.pos.x = (s16)pos.x;
        collider->dim.pos.y = (s16)pos.y;
        collider->dim.pos.z = (s16)pos.z;
        CollisionCheck_SetAC(play, &play->colChkCtx, &collider->base);
    }
}

static void SetColliders(PlayState* play, Unit* unit) {
    s32 i;

    for (i = 0; i < 2; i++) {
        ColliderCylinder* collider = &unit->colliders[i];
        f32 along = unit->isHeli ? ((i == 0) ? 32.0f : -46.0f) : ((i == 0) ? 46.0f : -46.0f);

        collider->dim.pos.x = (s16)(unit->pos.x + (Math_SinS(unit->yaw) * along));
        collider->dim.pos.y = (s16)unit->pos.y;
        collider->dim.pos.z = (s16)(unit->pos.z + (Math_CosS(unit->yaw) * along));
        if (unit->isHeli) {
            collider->dim.radius = 44;
            collider->dim.height = 80;
        }
        if (unit->state == UNIT_ACTIVE) {
            CollisionCheck_SetAC(play, &play->colChkCtx, &collider->base);
        }
        if (!unit->isHeli || (unit->state == UNIT_WRECK)) {
            CollisionCheck_SetOC(play, &play->colChkCtx, &collider->base);
        }
    }
    if (unit->isHeli) {
        SetGunnerColliders(play, unit);
    }
}

// Tanks

static s32 IsPathFree(PlayState* play, Unit* unit, s16 yaw, f32 dist) {
    s32 i;

    for (i = -1; i <= 1; i += 2) {
        Vec3f from = unit->pos;
        Vec3f to;
        Vec3f hit;

        from.x += Math_CosS(yaw) * 40.0f * i;
        from.y += 32.0f;
        from.z -= Math_SinS(yaw) * 40.0f * i;
        to.x = from.x + (Math_SinS(yaw) * dist);
        to.y = from.y;
        to.z = from.z + (Math_CosS(yaw) * dist);
        if (IsBlocked(play, &from, &to, &hit, false)) {
            return false;
        }
    }
    return true;
}

// Around the corner instead of into the wall
static s16 ChooseWay(PlayState* play, Unit* unit, s16 yaw, f32 dist) {
    s32 i;
    s32 k;

    DECR(unit->detour);
    dist = MIN(dist, 190.0f);
    if ((unit->detour == 0) && IsPathFree(play, unit, yaw, dist)) {
        return yaw;
    }
    if (unit->detour == 0) {
        unit->detour = 30;
    }
    for (i = 1; i <= 6; i++) {
        for (k = 0; k < 2; k++) {
            s16 way = yaw + (s16)(i * 0x1300 * ((k == 0) ? unit->side : -unit->side));

            if (IsPathFree(play, unit, way, 150.0f)) {
                if (k == 1) {
                    unit->side = -unit->side;
                }
                return way;
            }
        }
    }
    return yaw + 0x8000;
}

// Puts the tracks on the ground. Returns false if there is none, or if it's too steep.
static s32 PlaceTank(PlayState* play, Unit* unit) {
    f32 sin = Math_SinS(unit->yaw);
    f32 cos = Math_CosS(unit->yaw);
    f32 heights[4];
    f32 average = 0.0f;
    f32 pitch;
    f32 roll;
    f32 length;
    Vec3f up;
    s32 i;

    for (i = 0; i < 4; i++) {
        f32 along = (i & 2) ? -58.0f : 58.0f;
        f32 across = (i & 1) ? -38.0f : 38.0f;

        heights[i] = GetFloor(play, unit->pos.x + (sin * along) + (cos * across), unit->pos.y + 45.0f,
                              unit->pos.z + (cos * along) - (sin * across));
        if ((heights[i] <= BGCHECK_Y_MIN) || ((unit->pos.y - heights[i]) > 60.0f)) {
            return false;
        }
        average += heights[i] * 0.25f;
    }
    pitch = (heights[0] + heights[1] - heights[2] - heights[3]) / (2.0f * 116.0f);
    roll = (heights[0] + heights[2] - heights[1] - heights[3]) / (2.0f * 76.0f);
    if ((fabsf(pitch) > 0.8f) || (fabsf(roll) > 0.8f)) {
        return false;
    }
    Math_StepToF(&unit->pos.y, average, 1.0f + (fabsf(average - unit->pos.y) * 0.4f));
    up.x = -(sin * pitch) - (cos * roll);
    up.y = 1.0f;
    up.z = -(cos * pitch) + (sin * roll);
    unit->up.x += (up.x - unit->up.x) * 0.3f;
    unit->up.y += (up.y - unit->up.y) * 0.3f;
    unit->up.z += (up.z - unit->up.z) * 0.3f;
    length = sqrtf(SQ(unit->up.x) + SQ(unit->up.y) + SQ(unit->up.z));
    unit->up.x /= length;
    unit->up.y /= length;
    unit->up.z /= length;
    return true;
}

static void DriveTank(PlayState* play, Unit* unit) {
    Vec3f prev = unit->pos;
    s32 isBlocked = false;
    s32 i;

    unit->pos.x += Math_SinS(unit->yaw) * unit->speed;
    unit->pos.z += Math_CosS(unit->yaw) * unit->speed;
    // Around the other tank, or what's left of it
    for (i = 0; i < MAX_TANKS; i++) {
        Unit* other = &sUnits[i];
        f32 dist = Math_Vec3f_DistXZ(&unit->pos, &other->pos);

        if ((other != unit) && (other->state != UNIT_NONE) && (dist < 165.0f) && (dist > 1.0f)) {
            f32 push = MIN((165.0f - dist) * 0.5f, 10.0f) / dist;

            unit->pos.x += (unit->pos.x - other->pos.x) * push;
            unit->pos.z += (unit->pos.z - other->pos.z) * push;
            isBlocked = true;
        }
    }
    for (i = -1; i <= 1; i += 2) {
        f32 x = Math_SinS(unit->yaw) * 46.0f * i;
        f32 z = Math_CosS(unit->yaw) * 46.0f * i;
        Vec3f from = prev;
        Vec3f to = unit->pos;
        Vec3f result;
        CollisionPoly* poly;
        s32 bgId;

        from.x += x;
        from.z += z;
        to.x += x;
        to.z += z;
        result = to;
        if (BgCheck_EntitySphVsWall3(&play->colCtx, &result, &to, &from, 46.0f, &poly, &bgId, &unit->actor, 30.0f)) {
            unit->pos.x += result.x - to.x;
            unit->pos.z += result.z - to.z;
            isBlocked = true;
        }
    }
    if (!PlaceTank(play, unit)) {
        unit->pos = prev;
        unit->speed = 0.0f;
        isBlocked = true;
    }
    unit->stuck = isBlocked ? (unit->stuck + 1) : MAX(unit->stuck - 1, 0);
    if (unit->stuck > 30) {
        unit->stuck = 0;
        unit->reverse = 35;
        unit->side = -unit->side;
    }
    sTread += unit->speed;
}

// Whatever they roll over comes out behind them.
void Army_LeaveTracks(PlayState* play) {
    s32 i;
    s32 k;
    s32 side;

    for (i = 0; i < MAX_TANKS; i++) {
        Unit* unit = &sUnits[i];
        f32 sin = Math_SinS(unit->yaw);
        f32 cos = Math_CosS(unit->yaw);

        if (unit->state != UNIT_ACTIVE) {
            continue;
        }
        for (side = 0; side < 2; side++) {
            f32 across = side ? 40.0f : -40.0f;
            Vec3f touching[3];

            for (k = 0; k < 3; k++) {
                f32 along = (k - 1) * 54.0f;
                f32 x = (sin * along) + (cos * across);
                f32 z = (cos * along) - (sin * across);

                touching[k].x = unit->pos.x + x;
                touching[k].y = unit->pos.y - (((unit->up.x * x) + (unit->up.z * z)) / MAX(unit->up.y, 0.3f));
                touching[k].z = unit->pos.z + z;
            }
            Tracks_Roll(play, ROLLER_TANKS + (i * 2) + side, TRACK_TANK, (unit->speed < 0.0f) ? &touching[2] : &touching[0], touching, 3, true);
        }
    }
}

// Nobody survives being run over by a tank, not even the guards.
static void CrushNpcs(PlayState* play, Player* player, Unit* unit) {
    Actor* actor;
    Actor* next;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = next) {
        f32 dx = actor->world.pos.x - unit->pos.x;
        f32 dz = actor->world.pos.z - unit->pos.z;
        f32 along = (dx * Math_SinS(unit->yaw)) + (dz * Math_CosS(unit->yaw));
        f32 across = (dx * Math_CosS(unit->yaw)) - (dz * Math_SinS(unit->yaw));

        next = actor->next;
        if ((fabsf(along) < 98.0f) && (fabsf(across) < 54.0f) && (fabsf(actor->world.pos.y - unit->pos.y) < 50.0f) &&
            IsAttackable(actor, player) && CanBeKilled() && Reactions_TakeOver(play, actor, NULL)) {
            Wanted_SetPaused(true);
            Reactions_Gib(play, player, actor);
            Wanted_SetPaused(false);
        }
    }
}

static void SetTankMatrix(Unit* unit) {
    Vec3f ahead;
    Vec3f left;
    MtxF mtx;
    f32 length;
    f32 dot;

    ahead.x = Math_SinS(unit->yaw);
    ahead.y = 0.0f;
    ahead.z = Math_CosS(unit->yaw);
    dot = (ahead.x * unit->up.x) + (ahead.z * unit->up.z);
    ahead.x -= unit->up.x * dot;
    ahead.y -= unit->up.y * dot;
    ahead.z -= unit->up.z * dot;
    length = sqrtf(SQ(ahead.x) + SQ(ahead.y) + SQ(ahead.z));
    ahead.x /= length;
    ahead.y /= length;
    ahead.z /= length;
    left.x = (unit->up.y * ahead.z) - (unit->up.z * ahead.y);
    left.y = (unit->up.z * ahead.x) - (unit->up.x * ahead.z);
    left.z = (unit->up.x * ahead.y) - (unit->up.y * ahead.x);

    mtx.xx = left.x;
    mtx.yx = left.y;
    mtx.zx = left.z;
    mtx.xy = unit->up.x;
    mtx.yy = unit->up.y;
    mtx.zy = unit->up.z;
    mtx.xz = ahead.x;
    mtx.yz = ahead.y;
    mtx.zz = ahead.z;
    mtx.xw = unit->pos.x;
    mtx.yw = unit->pos.y;
    mtx.zw = unit->pos.z;
    mtx.wx = mtx.wy = mtx.wz = 0.0f;
    mtx.ww = 1.0f;
    Matrix_Put(&mtx);
    // Firing rocks the whole tank.
    Matrix_RotateXS((s16)(-unit->recoil * 0x180 * Math_CosS(unit->turretYaw - unit->yaw)), MTXMODE_APPLY);
}

static void MoveToTurret(Unit* unit) {
    Matrix_Translate(0.0f, TURRET_HEIGHT, -4.0f, MTXMODE_APPLY);
    Matrix_RotateYS(unit->turretYaw - unit->yaw, MTXMODE_APPLY);
}

static void MoveToBarrel(Unit* unit) {
    Matrix_Translate(0.0f, 10.5f, 36.0f, MTXMODE_APPLY);
    Matrix_RotateXS(unit->gunPitch, MTXMODE_APPLY);
    Matrix_Translate(0.0f, 0.0f, -unit->recoil * 14.0f, MTXMODE_APPLY);
}

static void UpdateTank(PlayState* play, Player* player, Unit* unit, s32 isLeaving) {
    static Vec3f sMuzzle = { 0.0f, 0.0f, 102.0f };
    static Vec3f sBreech = { 0.0f, 0.0f, 0.0f };
    Vec3f turret = unit->pos;
    Vec3f target;
    Vec3f hit;
    f32 dist = Math_Vec3f_DistXZ(&unit->pos, &player->actor.world.pos);
    f32 speed;
    s32 canSee;
    s32 i;
    s16 yaw = Math_Vec3f_Yaw(&unit->pos, &player->actor.world.pos);
    s16 diff;
    s16 pitch;

    GetPlayerCenter(player, &target);
    turret.y += 50.0f;
    canSee = !IsBlocked(play, &turret, &target, &hit, true);

    // Where he will be once the shell gets there
    target.x += ((player->actor.world.pos.x - player->actor.prevPos.x) * (dist / SHELL_SPEED) * 0.6f) + unit->aim.x;
    target.z += ((player->actor.world.pos.z - player->actor.prevPos.z) * (dist / SHELL_SPEED) * 0.6f) + unit->aim.z;
    target.y -= 12.0f; // Even a near miss should hit the ground close to him.

    // Drive at him, stop to aim, and drive at him again.
    if (unit->charge > 0) {
        if (--unit->charge == 0) {
            unit->charge = -60 - (s16)(Rand_ZeroOne() * 60.0f);
        }
    } else if (++unit->charge >= 0) {
        unit->charge = 80 + (s16)(Rand_ZeroOne() * 60.0f);
    }
    speed = (unit->charge > 0) ? 8.5f : 6.0f;
    if (isLeaving) {
        yaw += 0x8000;
    } else if (canSee && (unit->charge <= 0) && (dist < 420.0f)) {
        // Too close to aim, so back off a bit.
        speed = (dist < 200.0f) ? -4.5f : 0.0f;
    }
    if (unit->reverse > 0) {
        unit->reverse--;
        unit->yaw += unit->side * 0x130;
        speed = -4.0f;
    } else if (speed > 0.0f) {
        yaw = ChooseWay(play, unit, yaw, isLeaving ? 190.0f : dist);
        diff = yaw - unit->yaw;
        Math_ScaledStepToS(&unit->yaw, yaw, 0x110);
        speed *= CLAMP(Math_CosS(diff), 0.0f, 1.0f);
    }
    Math_StepToF(&unit->speed, speed, 0.35f);
    DriveTank(play, unit);

    if (fabsf(unit->speed) > 2.0f) {
        CrushNpcs(play, player, unit);
        if ((play->gameplayFrames % 5) == 0) {
            Vec3f dust = unit->pos;

            dust.x -= Math_SinS(unit->yaw) * 85.0f;
            dust.z -= Math_CosS(unit->yaw) * 85.0f;
            dust.y += 6.0f;
            Smoke(play, &dust, 70.0f, 120, false);
        }
    }
    // Running into the player throws him aside.
    if (((unit->colliders[0].base.ocFlags2 | unit->colliders[1].base.ocFlags2) & OC2_HIT_PLAYER) &&
        (fabsf(unit->speed) > 3.0f) && !Vehicle_IsDriving() && (player->invincibilityTimer == 0)) {
        func_800B8D50(play, NULL, 9.0f, Math_Vec3f_Yaw(&unit->pos, &player->actor.world.pos), 7.0f, 0x10);
    }
    unit->colliders[0].base.ocFlags2 &= ~OC2_HIT_PLAYER;
    unit->colliders[1].base.ocFlags2 &= ~OC2_HIT_PLAYER;
    for (i = 0; i < 2; i++) {
        Vec3f end = unit->pos;

        end.x += Math_SinS(unit->yaw) * ((i == 0) ? 46.0f : -46.0f);
        end.z += Math_CosS(unit->yaw) * ((i == 0) ? 46.0f : -46.0f);
        Vehicle_Push(play, &end, 50.0f, unit->speed);
    }

    // The turret follows him wherever the tank itself is going.
    yaw = Math_Vec3f_Yaw(&turret, &target);
    diff = yaw - unit->turretYaw;
    Math_ScaledStepToS(&unit->turretYaw, yaw, 0x150);
    pitch = Math_Atan2S(turret.y - target.y, MAX(dist, 60.0f));
    pitch = CLAMP(pitch, -0xE00, 0x700);
    Math_ScaledStepToS(&unit->gunPitch, pitch, 0x100);
    Math_StepToF(&unit->recoil, 0.0f, 0.09f);

    DECR(unit->fireWait);
    if (!isLeaving && (unit->fireWait == 0) && canSee && (ABS_ALT(diff) < 0x280) && (dist > 130.0f) && (dist < 1500.0f)) {
        Vec3f muzzle;
        Vec3f breech;
        Vec3f dir;

        Matrix_Push();
        SetTankMatrix(unit);
        MoveToTurret(unit);
        MoveToBarrel(unit);
        Matrix_MultVec3f(&sMuzzle, &muzzle);
        Matrix_MultVec3f(&sBreech, &breech);
        Matrix_Pop();
        dir.x = (muzzle.x - breech.x) / sMuzzle.z;
        dir.y = (muzzle.y - breech.y) / sMuzzle.z;
        dir.z = (muzzle.z - breech.z) / sMuzzle.z;
        FireShell(play, &muzzle, &dir);
        unit->recoil = 1.0f;
        // The next one lands somewhere else.
        unit->aim.x = Rand_CenteredFloat(130.0f);
        unit->aim.z = Rand_CenteredFloat(130.0f);
        unit->fireWait = 85 + (s16)(Rand_ZeroOne() * 45.0f);
        AudioSfx_PlaySfx(NA_SE_IT_BIG_BOMB_EXPLOSION, &unit->actor.projectedPos, 4, &sCannonPitch, &sLoud,
                         &gSfxDefaultReverb);
        Actor_RequestQuakeAndRumble(&unit->actor, play, 4, 8);
    }
}

// Helicopters

static void SetHeliMatrix(Unit* unit) {
    Matrix_Translate(unit->pos.x, unit->pos.y, unit->pos.z, MTXMODE_NEW);
    Matrix_RotateYS(unit->yaw, MTXMODE_APPLY);
    // It tilts around the rotor that it hangs from.
    Matrix_Translate(0.0f, 74.0f, 0.0f, MTXMODE_APPLY);
    Matrix_RotateXS(unit->pitch, MTXMODE_APPLY);
    Matrix_RotateZS(unit->roll, MTXMODE_APPLY);
    Matrix_Translate(0.0f, -74.0f, 0.0f, MTXMODE_APPLY);
}

// Sitting behind the gun in the door, from tools/make_gunner_pose.pl
static const Vec3s sGunnerPose[GUARD_JOINTS] = {
    { 0, 2350, 0 },
    { 0, 0, 0 },
    { -16384, 314, -16384 },
    { -12107, -850, -18745 },
    { -7528, -10886, 23510 },
    { 2871, -5747, -17128 },
    { -2137, 852, -18742 },
    { -3518, -2166, 19822 },
    { -2724, 8667, -17628 },
    { 16391, -2091, 16380 },
    { 25721, -1903, 21550 },
    { 2379, -16523, 2621 },
    { -13908, -11433, 9203 },
    { -5084, 1454, 20923 },
    { 364, -4914, -26305 },
    { 3665, -1344, 364 },
    { -9, 13, 1043 },
};

// A gunner leaves his seat, one way or another. From then on he is a real guard, who falls like anyone else.
static void ThrowOut(PlayState* play, Player* player, Unit* unit, s32 side, Vec3f* velocity, s32 isBurning) {
    Vec3f pos;
    Vec3f chest;
    Actor* guard;
    NpcData* data;
    s32 i;

    if (IsTheirs(unit)) {
        SendHit(unit, isBurning ? HIT_THROW_BURNING : HIT_THROW, side, velocity);
        return;
    }
    unit->gunners &= ~GUNNER_BIT(side);
    unit->gunnerActors[GUNNER_INDEX(side)].update = NULL;
    if (unit->side == side) {
        unit->burst = 0;
    }
    Wanted_Provoke();
    GetGunnerPos(unit, side, 22.0f, 0.0f, &pos);
    GetGunnerPos(unit, side, 34.0f, 34.0f, &chest);

    guard = Wanted_SpawnGuard(play, &pos, unit->yaw + (side * 0x4000));
    if (guard == NULL) {
        // No memory left for a guard in this area
        Blood_SpawnHit(play, &chest);
        Splatter_Chunks(&chest, 8, 6.0f);
        return;
    }
    if (Link_CanSend()) {
        Wanted_TellGuard(guard);
    }
    data = GetNpcData(guard);
    if (isBurning) {
        Reactions_Ignite(play, guard, true);
    }
    if ((data->skelAnime != NULL) && (data->skelAnime->limbCount == GUARD_JOINTS)) {
        for (i = 0; i < GUARD_JOINTS; i++) {
            data->skelAnime->jointTable[i] = sGunnerPose[i];
        }
    }
    Reactions_DieAs(play, player, guard, DEATH_BLOWN_AWAY);
    guard->world.rot.y = Math_Atan2S(velocity->x, velocity->z);
    guard->speed = sqrtf(SQ(velocity->x) + SQ(velocity->z));
    guard->velocity.y = velocity->y;
}

// Whether something that flies past would hit one of the gunners before anything else. Returns his side, or 0.
static s32 FindGunner(Unit* unit, Player* player, Actor* attacker) {
    static const f32 sHeights[3] = { 14.0f, 32.0f, 50.0f };
    Vec3f from = attacker->prevPos;
    Vec3f to = attacker->world.pos;
    Vec3f dir;
    f32 length;
    f32 best = 1.0f;
    s32 found = 0;
    s32 side;
    s32 i;

    dir.x = to.x - from.x;
    dir.y = to.y - from.y;
    dir.z = to.z - from.z;
    length = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
    if (length < 0.5f) {
        return 0;
    }
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    from.x -= dir.x * 90.0f;
    from.y -= dir.y * 90.0f;
    from.z -= dir.z * 90.0f;
    to.x += dir.x * 110.0f;
    to.y += dir.y * 110.0f;
    to.z += dir.z * 110.0f;

    for (side = -1; side <= 1; side += 2) {
        // The one the player has locked onto is moving, so don't be too strict.
        f32 limit = (player->focusActor == &unit->gunnerActors[GUNNER_INDEX(side)]) ? 60.0f : 21.0f;

        // The helicopter itself is in the way of the one on the far side.
        if (!(unit->gunners & GUNNER_BIT(side)) ||
            (((dir.x * Math_CosS(unit->yaw)) - (dir.z * Math_SinS(unit->yaw))) * side) > 0.3f) {
            continue;
        }
        for (i = 0; i < ARRAY_COUNT(sHeights); i++) {
            Vec3f pos;
            f32 dist;

            GetGunnerPos(unit, side, 32.0f, sHeights[i], &pos);
            dist = GetDistToLine(&pos, &from, &to) / limit;
            if (dist < best) {
                best = dist;
                found = side;
            }
        }
    }
    return found;
}

// Right after the game has found out what hit what, and before anyone can react to it
void Army_ProcessHits(PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 i;
    s32 k;

    for (i = MAX_TANKS; i < ALL_UNITS; i++) {
        Unit* unit = &sUnits[i];
        s32 isDone = false;

        if ((unit->state != UNIT_ACTIVE) || unit->isHooked || !unit->isHeli) {
            continue;
        }
        unit->actor.flags &= ~ACTOR_FLAG_HOOKSHOT_PULLS_PLAYER;
        for (k = 0; (k < MAX_COLLIDERS) && !isDone; k++) {
            ColliderCylinder* collider = &unit->colliders[k];
            Actor* attacker = collider->base.ac;
            Vec3f velocity = unit->velocity;
            u32 dmgFlags;
            f32 dist;
            s16 yaw;
            s32 side;

            if (!(collider->base.acFlags & AC_HIT) || (attacker == NULL) || (collider->elem.acHitElem == NULL)) {
                continue;
            }
            dmgFlags = collider->elem.acHitElem->atDmgInfo.dmgFlags;
            if (attacker->id == ACTOR_ARMS_HOOK) {
                side = FindGunner(unit, player, attacker);
                if (side != 0) {
                    // Yanked out of his seat, towards the player
                    dist = Math_Vec3f_DistXZ(&unit->pos, &player->actor.world.pos);
                    yaw = Math_Vec3f_Yaw(&unit->pos, &player->actor.world.pos);
                    dist = CLAMP(dist * 0.05f, 5.0f, 15.0f);
                    velocity.x += Math_SinS(yaw) * dist;
                    velocity.y = 2.0f;
                    velocity.z += Math_CosS(yaw) * dist;
                    ThrowOut(play, player, unit, side, &velocity, false);
                } else if (!IsTheirs(unit) && Vehicle_CanHijack(player)) {
                    // The hook sees this flag later in the same frame, and pulls the player in.
                    unit->actor.flags |= ACTOR_FLAG_HOOKSHOT_PULLS_PLAYER;
                    unit->isHooked = true;
                    unit->hookTime = 0;
                    unit->burst = 0;
                }
                isDone = true;
            } else if (dmgFlags & (DMG_NORMAL_ARROW | DMG_FIRE_ARROW | DMG_ICE_ARROW | DMG_LIGHT_ARROW |
                                   DMG_ZORA_BOOMERANG)) {
                side = FindGunner(unit, player, attacker);
                if (side != 0) {
                    // Knocked out sideways, along with the arrow
                    velocity.x += (Math_CosS(unit->yaw) * side * 6.0f) + (Math_SinS(attacker->world.rot.y) * 2.0f);
                    velocity.y = 3.0f;
                    velocity.z += (-Math_SinS(unit->yaw) * side * 6.0f) + (Math_CosS(attacker->world.rot.y) * 2.0f);
                    ThrowOut(play, player, unit, side, &velocity, (dmgFlags & DMG_FIRE_ARROW) != 0);
                    isDone = true;
                }
            }
        }
        for (k = 0; isDone && (k < MAX_COLLIDERS); k++) {
            unit->colliders[k].base.acFlags &= ~AC_HIT;
        }
    }
}

// A bullet of the player. Returns false if this isn't part of the army.
s32 Army_Shoot(PlayState* play, Player* player, GunHit* hit) {
    static Actor sBullet;
    Unit* unit = NULL;
    Vec3f velocity;
    s32 side;
    s32 i;

    for (i = 0; i < ALL_UNITS; i++) {
        if (hit->actor == &sUnits[i].actor) {
            unit = &sUnits[i];
        }
    }
    if (unit == NULL) {
        return false;
    }
    if (unit->state != UNIT_ACTIVE) {
        return true;
    }
    if (unit->isHeli) {
        sBullet.world.pos = hit->pos;
        sBullet.prevPos.x = hit->pos.x - (hit->dir.x * 40.0f);
        sBullet.prevPos.y = hit->pos.y - (hit->dir.y * 40.0f);
        sBullet.prevPos.z = hit->pos.z - (hit->dir.z * 40.0f);
        side = FindGunner(unit, player, &sBullet);
        if (side != 0) {
            velocity = unit->velocity;
            velocity.x += (Math_CosS(unit->yaw) * side * 6.0f) + (hit->dir.x * 3.0f);
            velocity.y = 3.0f;
            velocity.z += (-Math_SinS(unit->yaw) * side * 6.0f) + (hit->dir.z * 3.0f);
            ThrowOut(play, player, unit, side, &velocity, false);
            Blood_SpawnHit(play, &hit->pos);
            Splatter_Spray(&hit->pos, 12, 9.0f, 5.0f, 8.0f);
            return true;
        }
    }
    CollisionCheck_SpawnShieldParticlesMetalSound(play, &hit->pos, &unit->actor.projectedPos);
    // A helicopter takes about a magazine, and a tank a lot more than that.
    unit->bulletDamage += hit->damage * (unit->isHeli ? 0.14f : 0.05f);
    if (unit->bulletDamage >= 1.0f) {
        i = (s32)unit->bulletDamage;
        unit->bulletDamage -= i;
        DamageUnit(play, unit, i);
    }
    return true;
}

static void EndUnit(Unit* unit) {
    unit->state = UNIT_NONE;
    unit->isHooked = false;
    unit->actor.flags &= ~(ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_HOOKSHOT_PULLS_PLAYER);
    unit->actor.update = NULL;
    unit->gunnerActors[0].update = unit->gunnerActors[1].update = NULL;
}

// The player throws everyone out and takes the controls.
static void Hijack(PlayState* play, Player* player, Unit* unit) {
    s32 side;

    for (side = -1; side <= 1; side += 2) {
        Vec3f velocity = unit->velocity;

        if (unit->gunners & GUNNER_BIT(side)) {
            velocity.x += Math_CosS(unit->yaw) * side * 9.0f;
            velocity.y = 5.0f;
            velocity.z += -Math_SinS(unit->yaw) * side * 9.0f;
            ThrowOut(play, player, unit, side, &velocity, false);
        }
    }
    Player_DestroyHookshot(player);
    player->actor.parent = NULL;
    player->stateFlags3 &= ~PLAYER_STATE3_FLYING_WITH_HOOKSHOT;
    Vehicle_Hijack(play, player, &unit->pos, &unit->velocity, unit->yaw, unit->isArmy);
    EndUnit(unit);
    sHeliWait = 600;
}

static void UpdateHooked(PlayState* play, Player* player, Unit* unit) {
    s32 isFlying = (player->actor.parent != NULL) || (player->stateFlags3 & PLAYER_STATE3_FLYING_WITH_HOOKSHOT);
    f32 sin = Math_SinS(unit->yaw);
    f32 cos = Math_CosS(unit->yaw);
    Vec3f nose = unit->pos;
    Vec3f tail = unit->pos;
    Vec3f center = player->actor.world.pos;

    center.y += 25.0f;
    nose.x += sin * 60.0f;
    nose.y += 35.0f;
    nose.z += cos * 60.0f;
    tail.x -= sin * 90.0f;
    tail.y += 35.0f;
    tail.z -= cos * 90.0f;
    unit->hookTime++;
    if ((unit->hookTime > 1) && (GetDistToLine(&center, &nose, &tail) < 90.0f)) {
        Hijack(play, player, unit);
    } else if (((unit->hookTime > 4) && !isFlying) || (unit->hookTime > 90)) {
        // He let go.
        unit->isHooked = false;
        unit->actor.flags &= ~ACTOR_FLAG_HOOKSHOT_PULLS_PLAYER;
    }
}

static void SetTarget(PlayState* play, Player* player, Actor* actor, Vec3f* pos) {
    actor->focus.pos = *pos;
    actor->xzDistToPlayer = Math_Vec3f_DistXZ(pos, &player->actor.world.pos);
    actor->playerHeightRel = player->actor.world.pos.y - pos->y;
    actor->xyzDistToPlayerSq = SQ(actor->xzDistToPlayer) + SQ(actor->playerHeightRel);
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(pos, &player->actor.world.pos);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, pos, &actor->projectedPos, &actor->projectedW);
}

// Things to lock onto: the gunners, and the nose of the helicopter itself for the hookshot
static void UpdateTargets(PlayState* play, Player* player, Unit* unit) {
    s32 isTarget = (unit->state == UNIT_ACTIVE) && !unit->isHooked;
    s32 side;

    for (side = -1; side <= 1; side += 2) {
        Actor* actor = &unit->gunnerActors[GUNNER_INDEX(side)];
        Vec3f pos;

        if (!isTarget || !(unit->gunners & GUNNER_BIT(side))) {
            actor->update = NULL; // This also makes the player let go of him.
            continue;
        }
        actor->id = ACTOR_EN_TEST;
        actor->category = ACTORCAT_ENEMY;
        actor->flags = ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_HOSTILE;
        actor->update = Unit_Update;
        actor->hintId = TATL_HINT_ID_NONE;
        actor->attentionRangeType = ATTENTION_RANGE_5;
        actor->scale.x = actor->scale.y = actor->scale.z = 0.01f;
        actor->lockOnArrowOffset = 2800.0f;
        GetGunnerPos(unit, side, 32.0f, 32.0f, &pos);
        actor->prevPos = actor->world.pos;
        actor->world.pos = pos;
        SetTarget(play, player, actor, &pos);
    }

    if (isTarget) {
        Vec3f offset = { 0.0f, 38.0f, 60.0f };
        Vec3f pos;

        Matrix_Push();
        SetHeliMatrix(unit);
        Matrix_MultVec3f(&offset, &pos);
        Matrix_Pop();
        unit->actor.flags |= ACTOR_FLAG_ATTENTION_ENABLED;
        unit->actor.scale.y = 0.01f;
        unit->actor.lockOnArrowOffset = 3000.0f;
        SetTarget(play, player, &unit->actor, &pos);
    } else {
        unit->actor.flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    }
}

// The best thing of the army to lock onto. The game only looks through its own list of actors.
Actor* Army_FindTarget(PlayState* play, Player* player, f32* distSq) {
    Actor* best = NULL;
    s32 i;
    s32 k;

    for (i = MAX_TANKS; i < ALL_UNITS; i++) {
        Unit* unit = &sUnits[i];

        if (!unit->isHeli) {
            continue;
        }

        for (k = 0; k < 3; k++) {
            Actor* actor = (k < 2) ? &unit->gunnerActors[k] : &unit->actor;
            CollisionPoly* poly;
            Vec3f hit;
            f32 dist;
            s16 diff;
            s32 bgId;

            if ((unit->state != UNIT_ACTIVE) || (actor->update == NULL) || (actor == player->focusActor) ||
                !(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
                continue;
            }
            diff = actor->yawTowardsPlayer - 0x8000 - player->actor.shape.rot.y;
            if ((player->focusActor == NULL) && (ABS_ALT(diff) > 0x2AAA)) {
                continue;
            }
            // First the gunner on this side, then the helicopter, and the one behind it comes last.
            dist = actor->xyzDistToPlayerSq;
            if (k == 2) {
                dist *= (unit->gunners != 0) ? 1.5f : 1.0f;
            } else if (((Math_SinS(actor->yawTowardsPlayer) * Math_CosS(unit->yaw)) -
                        (Math_CosS(actor->yawTowardsPlayer) * Math_SinS(unit->yaw))) *
                           ((k == 1) ? 1.0f : -1.0f) <
                       -0.2f) {
                dist *= 2.5f;
            }
            if ((actor->xyzDistToPlayerSq > SQ(1000.0f)) || ((best != NULL) && (dist >= *distSq)) ||
                !Attention_ActorOnScreen(play, actor) ||
                BgCheck_CameraLineTest1(&play->colCtx, &player->actor.focus.pos, &actor->focus.pos, &hit, &poly, true,
                                        true, true, true, &bgId)) {
                continue;
            }
            best = actor;
            *distSq = dist;
        }
    }
    return best;
}

static void AddVelocity(Vec3f* pos, Vec3f* velocity) {
    pos->x += velocity->x;
    pos->y += velocity->y;
    pos->z += velocity->z;
}

// Finding a way for the helicopters. They go straight to where they want to be if nothing is in between. Otherwise they
// look for a place from which they can get there, a few tries per frame: around a corner, or over a roof.

#define HELI_WIDTH 75.0f
#define WAY_FRAMES 90
#define SEARCH_TRIES 32
#define TRIES_PER_FRAME 3
#define NO_WAY 1e8f

// Wide enough for the whole helicopter
static s32 IsAirFree(PlayState* play, Vec3f* from, Vec3f* to) {
    Vec3f normal;
    f32 dist;
    f32 x = to->x - from->x;
    f32 z = to->z - from->z;
    f32 length = sqrtf(SQ(x) + SQ(z));
    s32 i;

    if (length < 1.0f) {
        x = 1.0f;
        z = 0.0f;
    } else {
        x /= length;
        z /= length;
    }
    for (i = -1; i <= 1; i++) {
        Vec3f a = *from;
        Vec3f b = *to;

        a.x += z * HELI_WIDTH * i;
        a.z -= x * HELI_WIDTH * i;
        b.x += z * HELI_WIDTH * i;
        b.z -= x * HELI_WIDTH * i;
        a.y -= (i == 0) ? 25.0f : 0.0f;
        b.y -= (i == 0) ? 25.0f : 0.0f;
        if (Surface_IsInAir(play, &a, &b, &dist, &normal)) {
            return false;
        }
    }
    return true;
}

// Moves the place where it wants to be out of walls and roofs.
static void FitTarget(PlayState* play, Vec3f* center, Vec3f* target) {
    Vec3f above = *center;
    Vec3f normal;
    Vec3f to;
    f32 length;
    f32 dist;

    // Something over the player's head? Then above that.
    above.y = target->y;
    if (Surface_IsInAir(play, center, &above, &dist, &normal)) {
        to = above;
        to.y = center->y + 1200.0f;
        if (Surface_IsInAir(play, &to, center, &dist, &normal)) {
            above.y = to.y - dist + 120.0f;
        }
    }
    target->y = above.y;
    if (Surface_IsInAir(play, &above, target, &dist, &normal)) {
        length = MAX(Math_Vec3f_DistXZ(&above, target), 1.0f);
        dist -= HELI_WIDTH + 20.0f;
        if (dist < 90.0f) {
            // A narrow street: over the roofs instead
            to = *target;
            to.y = above.y + 260.0f;
            above.y = to.y;
            if (!Surface_IsInAir(play, &above, &to, &dist, &normal)) {
                target->y = to.y;
                return;
            }
            dist = MAX(dist - HELI_WIDTH - 20.0f, 0.0f);
            target->y = to.y;
        }
        target->x = above.x + ((target->x - above.x) * dist / length);
        target->z = above.z + ((target->z - above.z) * dist / length);
    }
}

static void TryWay(PlayState* play, Unit* unit, Vec3f* target, s32 index) {
    static const s16 sPitches[] = { 0, 0x1800, 0x3000 };
    Vec3f way;
    Vec3f normal;
    f32 dist;
    f32 cost;

    if (index < 24) {
        s16 yaw = Math_Vec3f_Yaw(&unit->pos, target) + ((index & 1) ? 1 : -1) * (((index % 8) + 1) / 2) * 0x2000;
        s16 pitch = sPitches[index / 8];
        f32 length = (unit->search & 0x40) ? 260.0f : 520.0f;

        way.x = unit->pos.x + (Math_SinS(yaw) * Math_CosS(pitch) * length);
        way.y = unit->pos.y + (Math_SinS(pitch) * length);
        way.z = unit->pos.z + (Math_CosS(yaw) * Math_CosS(pitch) * length);
    } else {
        // Straight up, and also over the place where it wants to be
        way = (index & 1) ? unit->pos : *target;
        way.y = MAX(unit->pos.y, target->y) + (((index - 24) / 2) * 200.0f) + 100.0f;
    }
    if (!IsAirFree(play, &unit->pos, &way)) {
        return;
    }
    cost = Math_Vec3f_DistXYZ(&unit->pos, &way) + Math_Vec3f_DistXYZ(&way, target);
    if (!IsAirFree(play, &way, target)) {
        Vec3f over = *target;

        over.y = MAX(way.y, target->y);
        // Two more legs, or just somewhere to look further from. Higher is better: there's less in the way.
        cost += IsAirFree(play, &way, &over) ? (IsAirFree(play, &over, target) ? 300.0f : 1500.0f)
                                             : (3000.0f - (way.y - unit->pos.y));
        if (Surface_IsInAir(play, &way, target, &dist, &normal)) {
            cost -= dist * 0.5f;
        }
    }
    if (cost < unit->bestCost) {
        unit->bestCost = cost;
        unit->bestWay = way;
    }
}

// Where to fly to right now
static Vec3f FindWay(PlayState* play, Unit* unit, Vec3f* target) {
    s32 i;

    if (((unit->timer + unit->side) % 4) == 0) {
        unit->blocked = !IsAirFree(play, &unit->pos, target);
    }
    if (!unit->blocked) {
        unit->wayTime = 0;
        unit->search = 0;
        return *target;
    }
    if (unit->wayTime > 0) {
        unit->wayTime--;
        if (Math_Vec3f_DistXYZ(&unit->pos, &unit->way) < 90.0f) {
            unit->wayTime = 0;
        }
    }
    if (unit->wayTime == 0) {
        s32 index = unit->search % SEARCH_TRIES;

        if (index == 0) {
            unit->bestCost = NO_WAY;
        }
        for (i = 0; (i < TRIES_PER_FRAME) && (index < SEARCH_TRIES); i++, index++) {
            TryWay(play, unit, target, index);
        }
        unit->search += i;
        if ((unit->search % SEARCH_TRIES) == 0) {
            unit->search &= 0xFF;
            if (unit->bestCost < NO_WAY) {
                unit->way = unit->bestWay;
                unit->wayTime = WAY_FRAMES;
            }
        }
        if (unit->wayTime == 0) {
            // Hangs in the air while it looks around.
            Vec3f here = unit->pos;

            here.y += 30.0f;
            return here;
        }
    }
    return unit->way;
}

// Never through a wall, whatever the plan was
static void StayOutOfWalls(PlayState* play, Unit* unit) {
    Vec3f normal;
    Vec3f to;
    f32 speed = sqrtf(SQ(unit->velocity.x) + SQ(unit->velocity.y) + SQ(unit->velocity.z));
    f32 dist;
    f32 into;
    s32 i;

    for (i = 0; (i < 3) && (speed > 0.1f); i++) {
        f32 reach = (HELI_WIDTH + speed) / speed;

        to.x = unit->pos.x + (unit->velocity.x * reach);
        to.y = unit->pos.y + (unit->velocity.y * reach);
        to.z = unit->pos.z + (unit->velocity.z * reach);
        if (!Surface_IsInAir(play, &unit->pos, &to, &dist, &normal)) {
            break;
        }
        // Slides along it
        into = (unit->velocity.x * normal.x) + (unit->velocity.y * normal.y) + (unit->velocity.z * normal.z);
        if (into >= 0.0f) {
            break;
        }
        unit->velocity.x -= normal.x * into;
        unit->velocity.y -= normal.y * into;
        unit->velocity.z -= normal.z * into;
        speed = sqrtf(SQ(unit->velocity.x) + SQ(unit->velocity.y) + SQ(unit->velocity.z));
    }
    if (i == 3) {
        unit->velocity.x = unit->velocity.y = unit->velocity.z = 0.0f; // In a corner
    }
    // And away from what is next to it
    for (i = 0; i < 2; i++) {
        s16 yaw = (unit->timer * 0x2000) + (i * 0x8000);

        to.x = unit->pos.x + (Math_SinS(yaw) * HELI_WIDTH);
        to.y = unit->pos.y;
        to.z = unit->pos.z + (Math_CosS(yaw) * HELI_WIDTH);
        if (Surface_IsInAir(play, &unit->pos, &to, &dist, &normal)) {
            f32 push = (HELI_WIDTH - dist) * 0.04f;

            unit->velocity.x -= Math_SinS(yaw) * push;
            unit->velocity.z -= Math_CosS(yaw) * push;
        }
    }
    // The last push could also be towards something.
    to = unit->pos;
    AddVelocity(&to, &unit->velocity);
    if (Surface_IsInAir(play, &unit->pos, &to, &dist, &normal)) {
        unit->velocity.x = unit->velocity.y = unit->velocity.z = 0.0f;
    }
    AddVelocity(&unit->pos, &unit->velocity);
}

static void GetPodPos(s32 side, Vec3f* pos) {
    Vec3f offset = { 35.4f, 14.0f, 52.0f };

    offset.x *= side;
    Matrix_MultVec3f(&offset, pos);
}

// Now and then it stops circling around, turns its nose towards the player, and fires a salvo as soon as it can see him.
static s32 UpdateRun(PlayState* play, Unit* unit, Vec3f* center, f32 dist, s16 toPlayer) {
    s16 diff = toPlayer - unit->yaw;
    s32 side = (unit->salvo & 1) ? 1 : -1;
    Vec3f muzzle;
    Vec3f dir;
    Vec3f hit;
    f32 length;

    if (unit->run == 0) {
        if ((DECR(unit->runWait) == 0) && (unit->burst == 0) && (dist < 620.0f) && (dist > 150.0f)) {
            unit->run = 150;
            unit->salvo = SALVO;
            unit->aimTime = 0;
        }
        return unit->run > 0;
    }
    unit->run--;
    Matrix_Push();
    SetHeliMatrix(unit);
    GetPodPos(side, &muzzle);
    Matrix_Pop();
    if ((ABS_ALT(diff) < 0x700) && (dist > 120.0f) && !IsBlocked(play, &muzzle, center, &hit, true)) {
        unit->aimTime++;
    } else {
        unit->aimTime = MAX(unit->aimTime - 1, 0);
    }
    if ((unit->aimTime >= 14) && ((unit->run % 6) == 0)) {
        dir.x = unit->aim.x + Rand_CenteredFloat(90.0f) - muzzle.x;
        dir.y = unit->aim.y - 14.0f + Rand_CenteredFloat(20.0f) - muzzle.y;
        dir.z = unit->aim.z + Rand_CenteredFloat(90.0f) - muzzle.z;
        length = MAX(sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z)), 1.0f);
        dir.x /= length;
        dir.y /= length;
        dir.z /= length;
        FireRocket(play, &muzzle, &dir, ROCKET_SPEED, false);
        if (--unit->salvo == 0) {
            unit->run = 0;
        }
    }
    if (unit->run == 0) {
        unit->runWait = 170 + (s16)(Rand_ZeroOne() * 130.0f);
        unit->fireWait = MAX(unit->fireWait, 30);
    }
    return true;
}

static void UpdateHeli(PlayState* play, Player* player, Unit* unit, s32 isLeaving) {
    Vec3f center;
    Vec3f target;
    Vec3f hit;
    Vec3f muzzle;
    f32 dist = Math_Vec3f_DistXZ(&unit->pos, &player->actor.world.pos);
    f32 floorY;
    f32 sin = Math_SinS(unit->yaw);
    f32 cos = Math_CosS(unit->yaw);
    f32 aheadSpeed;
    f32 sideSpeed;
    f32 follow;
    s32 isRun;
    s16 toPlayer = Math_Vec3f_Yaw(&unit->pos, &player->actor.world.pos);
    s16 yaw;
    s16 tilt;

    if (unit->isHooked) {
        // Hold still while someone hangs on the hook.
        unit->velocity.x *= 0.8f;
        unit->velocity.y *= 0.8f;
        unit->velocity.z *= 0.8f;
        unit->pos.x += unit->velocity.x;
        unit->pos.y += unit->velocity.y;
        unit->pos.z += unit->velocity.z;
        unit->pitch -= unit->pitch / 8;
        unit->roll -= unit->roll / 8;
        return;
    }
    if ((unit->gunners == 0) && !unit->isArmy) {
        // Nothing left to do here, but it doesn't leave at once. One with rockets doesn't need them.
        unit->emptyTime = MIN(unit->emptyTime + 1, EMPTY_FRAMES);
        isLeaving |= unit->emptyTime >= EMPTY_FRAMES;
    } else if ((unit->gunners != 0) && !(unit->gunners & GUNNER_BIT(unit->side))) {
        unit->side = -unit->side; // Turn the other gunner towards him.
        unit->burst = 0;
        unit->fireWait = 60;
    }
    GetPlayerCenter(player, &center);

    isRun = unit->isArmy && !isLeaving && UpdateRun(play, unit, &center, dist, toPlayer);

    // Around the player in circles, with one of the gunners towards him
    unit->orbit += isRun ? 0 : (unit->side * 0xB0);
    follow = isLeaving ? 3000.0f : (isRun ? 380.0f : 270.0f);
    target.x = center.x + (Math_SinS(unit->orbit) * follow);
    target.z = center.z + (Math_CosS(unit->orbit) * follow);
    target.y = center.y + (isLeaving ? 900.0f : 190.0f) + (Math_SinS(unit->timer * 0x1C0) * 16.0f);
    floorY = GetFloor(play, unit->pos.x, unit->pos.y + 250.0f, unit->pos.z);
    if (floorY > BGCHECK_Y_MIN) {
        target.y = MAX(target.y, floorY + 110.0f);
    }
    if (!isLeaving) {
        FitTarget(play, &center, &target);
    }
    target = FindWay(play, unit, &target);
    follow = isLeaving ? 0.02f : 0.05f;
    unit->velocity.x += (CLAMP((target.x - unit->pos.x) * follow, -24.0f, 24.0f) - unit->velocity.x) * 0.07f;
    unit->velocity.y += (CLAMP((target.y - unit->pos.y) * 0.06f, -9.0f, 9.0f) - unit->velocity.y) * 0.1f;
    unit->velocity.z += (CLAMP((target.z - unit->pos.z) * follow, -24.0f, 24.0f) - unit->velocity.z) * 0.07f;
    StayOutOfWalls(play, unit);

    if ((dist > 620.0f) || isLeaving) {
        yaw = Math_Atan2S(unit->velocity.x, unit->velocity.z);
    } else {
        yaw = isRun ? toPlayer : (toPlayer - (unit->side * 0x4000));
    }
    tilt = yaw - unit->yaw;
    unit->yaw += CLAMP(tilt / 14, -0x2C0, 0x2C0);
    aheadSpeed = (unit->velocity.x * sin) + (unit->velocity.z * cos);
    sideSpeed = (unit->velocity.x * cos) - (unit->velocity.z * sin);
    tilt = isRun ? 0xB00 : (s16)CLAMP(aheadSpeed * 0x90, -0xE00, 0xE00); // The nose points down at him.
    unit->pitch += (s16)((tilt - unit->pitch) * 0.12f);
    // It also leans over towards the player, so that the gunner can see him.
    tilt = (s16)CLAMP(-sideSpeed * 0xA0, -0xC00, 0xC00) - (((dist < 620.0f) && !isRun) ? (unit->side * 0x500) : 0);
    unit->roll += (s16)((tilt - unit->roll) * 0.12f);

    // The gunner needs a moment to follow someone who runs, so keep moving.
    unit->aim.x += (center.x - unit->aim.x) * 0.13f;
    unit->aim.y += (center.y - unit->aim.y) * 0.3f;
    unit->aim.z += (center.z - unit->aim.z) * 0.13f;

    if (isLeaving || isRun || (dist > 560.0f) || (unit->gunners == 0)) {
        return;
    }
    if (unit->burst > 0) {
        unit->burst--;
        if ((unit->burst % 2) == 0) {
            Vec3f offset = { 50.0f, 33.8f, 0.0f };

            offset.x *= unit->side;
            Matrix_Push();
            SetHeliMatrix(unit);
            Matrix_MultVec3f(&offset, &muzzle);
            Matrix_Pop();
            FireBullet(play, player, unit, &muzzle);
        }
    } else if (DECR(unit->fireWait) == 0) {
        muzzle = unit->pos;
        muzzle.y += 20.0f;
        if (IsBlocked(play, &muzzle, &center, &hit, true)) {
            unit->fireWait = 8;
            unit->orbit += unit->side * 0x700; // Quickly on to where he can be seen
        } else {
            unit->burst = 24 + (s16)(Rand_ZeroOne() * 16.0f);
            unit->fireWait = 35 + (s16)(Rand_ZeroOne() * 35.0f);
        }
    }
}

// Spins out of control, leaving a trail of smoke.
static void UpdateCrash(PlayState* play, Unit* unit) {
    f32 floorY = GetFloor(play, unit->pos.x, unit->pos.y + 50.0f, unit->pos.z);
    Vec3f from = unit->pos;
    Vec3f hit;

    unit->yaw += 0x500 + MIN(unit->timer * 0x40, 0xA00);
    unit->roll = Math_SinS(unit->timer * 0x900) * 0x1000;
    unit->pitch = 0x700;
    unit->velocity.x *= 0.98f;
    unit->velocity.z *= 0.98f;
    unit->velocity.y = MAX(unit->velocity.y - 0.35f, -16.0f);
    unit->pos.x += unit->velocity.x;
    unit->pos.y += unit->velocity.y;
    unit->pos.z += unit->velocity.z;
    Smoke(play, &unit->actor.focus.pos, 20.0f, 200, true);
    if ((unit->timer % 14) == 7) {
        static Vec3f sZero;

        EffectSsBomb2_SpawnLayered(play, &unit->actor.focus.pos, &sZero, &sZero, 50, 10);
    }

    from.y += 20.0f;
    if ((floorY > BGCHECK_Y_MIN) && (unit->pos.y <= floorY)) {
        unit->pos.y = floorY;
    } else if (IsBlocked(play, &from, &unit->pos, &hit, false)) {
        unit->pos.x -= unit->velocity.x;
        unit->pos.z -= unit->velocity.z;
        unit->velocity.x = unit->velocity.z = 0.0f;
        return;
    } else if (unit->timer < 160) {
        return;
    } else {
        EndUnit(unit); // Fell out of the level
        return;
    }
    unit->state = UNIT_WRECK;
    unit->timer = 0;
    unit->pitch = 0x500;
    unit->roll = unit->side * 0x1400;
    unit->pos.y -= 12.0f;
    Explode(play, &unit->actor.focus.pos, true, NULL);
    Actor_RequestQuakeAndRumble(&unit->actor, play, 8, 14);
}

static void UpdateWreck(PlayState* play, Unit* unit) {
    if ((unit->timer < 200) && ((unit->timer % 3) == 0)) {
        Vec3f pos = unit->actor.focus.pos;

        Smoke(play, &pos, 50.0f, 240, true);
        if ((unit->timer % 6) == 0) {
            pos.x += Rand_CenteredFloat(60.0f);
            pos.z += Rand_CenteredFloat(60.0f);
            EffectSsGFire_Spawn(play, &pos);
        }
    }
    if ((unit->timer > WRECK_FRAMES) && (!IsOnScreen(play, &unit->pos) || (unit->timer > (WRECK_FRAMES * 3)))) {
        EndUnit(unit);
    }
}

static void SendTank(PlayState* play, Player* player) {
    static s16 sTries;
    s16 yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    f32 dist = MAX(950.0f - (sTries * 6.0f), 380.0f);
    Vec3f pos = player->actor.world.pos;
    static Unit test; // Too big for the game's small stack
    Unit* unit;
    f32 floorY;
    s32 i;

    // One try per frame
    sTries = MIN(sTries + 1, 1000);
    pos.x += Math_SinS(yaw) * dist;
    pos.z += Math_CosS(yaw) * dist;
    floorY = GetFloor(play, pos.x, pos.y + 120.0f, pos.z);
    if ((floorY <= BGCHECK_Y_MIN) || (fabsf(floorY - pos.y) > 150.0f)) {
        return;
    }
    pos.y = floorY;
    if (IsOnScreen(play, &pos) && (sTries < 120)) {
        return;
    }
    // It has to fit, and stand on its own tracks.
    bzero(&test, sizeof(test));
    test.pos = pos;
    test.up.y = 1.0f;
    test.yaw = yaw + 0x8000;
    for (i = 0; i < 4; i++) {
        if (!IsPathFree(play, &test, test.yaw + (i * 0x4000), 110.0f)) {
            return;
        }
    }
    if (!PlaceTank(play, &test) || (test.up.y < 0.9f)) {
        return;
    }
    // And not end up inside another one
    for (i = 0; i < MAX_TANKS; i++) {
        if ((sUnits[i].state != UNIT_NONE) && (Math_Vec3f_DistXZ(&pos, &sUnits[i].pos) < 230.0f)) {
            return;
        }
    }
    unit = StartUnit(play, false, &pos);
    if (unit != NULL) {
        sTries = 0;
        sTankWait = 500;
        unit->charge = 100;
        unit->aim.x = Rand_CenteredFloat(130.0f);
        unit->aim.z = Rand_CenteredFloat(130.0f);
    }
}

static void SendHeli(PlayState* play, Player* player, s32 isArmy) {
    static s32 sTries;
    Vec3f above;
    s16 yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    Vec3f pos = player->actor.world.pos;
    Unit* unit;

    pos.x += Math_SinS(yaw) * 1700.0f;
    pos.y += 520.0f;
    pos.z += Math_CosS(yaw) * 1700.0f;
    // From a side where nothing is in the way, if there is one
    above = player->actor.world.pos;
    above.y += 420.0f;
    if ((sTries++ < 40) && !IsAirFree(play, &pos, &above)) {
        return;
    }
    sTries = 0;
    Wanted_LoadGuardModel(play); // For the gunners
    unit = StartUnit(play, true, &pos);
    if (unit != NULL) {
        unit->orbit = yaw;
        unit->isArmy = isArmy;
        sHeliWait = 420;
    }
}

// Whether this is an outdoor area at all. A lot of rooms have nothing solid above them.
s32 Army_HasSky(PlayState* play) {
    switch (play->sceneId) {
        // These are inside as well, but the game gives them a sky.
        case SCENE_16GORON_HOUSE: // Goron Shrine
        case SCENE_DEKU_KING:     // Deku King's chamber
        case SCENE_SONCHONOIE:    // Mayor's Residence
        case SCENE_OMOYA:         // Ranch house and barn
        case SCENE_LABO:          // Marine Research Lab
        case SCENE_FISHERMAN:     // Fisherman's Hut
        case SCENE_SINKAI:        // Pinnacle Rock, under water
        case SCENE_HAKASHITA:     // Beneath the Graveyard
        case SCENE_INISIE_N:      // Stone Tower Temple
        case SCENE_INISIE_R:
            return false;
        default:
            break;
    }
    return (play->skyboxId != SKYBOX_NONE) && !play->envCtx.skyboxDisabled &&
           (play->roomCtx.curRoom.type != ROOM_TYPE_INDOORS);
}

static s32 IsOutside(PlayState* play, Player* player) {
    Vec3f from = player->actor.world.pos;
    Vec3f to;
    Vec3f hit;

    from.y += 30.0f;
    to = from;
    to.y += 900.0f;
    return !IsBlocked(play, &from, &to, &hit, true);
}

static s32 Count(s32 isHeli, s32 isArmyOnly) {
    s32 count = 0;
    s32 i;

    for (i = isHeli ? MAX_TANKS : 0; i < (isHeli ? MAX_UNITS : MAX_TANKS); i++) {
        if ((sUnits[i].state != UNIT_NONE) && (!isArmyOnly || sUnits[i].isArmy)) {
            count++;
        }
    }
    return count;
}

// Chop, chop, chop. Every frame. It gets higher while it comes closer, and lower while it flies away.
void Army_PlayRotor(PlayState* play, Vec3f* pos, Vec3f* velocity, Vec3f* projectedPos, f32 pitch, f32 loudness) {
    Vec3f* eye = &play->view.eye;
    f32 dist = Math_Vec3f_DistXYZ(eye, pos);
    s16 side = Math_Vec3f_Yaw(eye, pos) - Math_Vec3f_Yaw(eye, &play->view.at);
    f32 near = 1.0f / (1.0f + SQ(MAX(dist - 150.0f, 0.0f) / 650.0f));

    if (velocity != NULL) {
        f32 away = ((velocity->x * (pos->x - eye->x)) + (velocity->y * (pos->y - eye->y)) + (velocity->z * (pos->z - eye->z))) /
                   MAX(dist, 100.0f);

        pitch *= 1.0f - CLAMP(away * 0.006f, -0.14f, 0.14f);
    }
    near *= CLAMP((3200.0f - dist) / 800.0f, 0.0f, 1.0f);
    if (near * loudness < 0.004f) {
        return;
    }
    // From the side when it's far enough away to be at one side
    if (!GunSound_AddRotor(loudness * near, -Math_SinS(side) * MIN(dist / 300.0f, 1.0f), pitch) &&
        ((play->gameplayFrames % 2) == 0)) {
        sRotorPitch = pitch * 0.55f;
        AudioSfx_PlaySfx(NA_SE_EN_KAICHO_FLUTTER, projectedPos, 4, &sRotorPitch, &sRotorVolume, &gSfxDefaultReverb);
    }
}

// One without a pilot. It spins out of control, or explodes at once when it's already on the ground.
void Army_DropHelicopter(PlayState* play, Vec3f* pos, Vec3f* velocity, s16 yaw, s32 isArmy) {
    Unit* unit = StartUnit(play, true, pos);

    if (unit == NULL) {
        Explode(play, pos, true, NULL);
        return;
    }
    unit->state = UNIT_CRASHING;
    unit->isArmy = isArmy;
    unit->gunners = 0;
    unit->yaw = yaw;
    unit->velocity = *velocity;
    Actor_PlaySfx(&unit->actor, NA_SE_IT_BOMB_EXPLOSION);
}

// The player's rockets go where the nose points, or to whoever is roughly in front of it. Nobody can aim a helicopter that
// well with a stick.
static s32 FindRocketTarget(PlayState* play, Player* player, Vec3f* from, s16 yaw, Vec3f* target) {
    static const u8 sCategories[] = { ACTORCAT_ENEMY, ACTORCAT_NPC, ACTORCAT_BOSS };
    f32 best = 1e8f;
    s32 found = false;
    s32 i;

    for (i = -ALL_UNITS; i < ARRAY_COUNT(sCategories); i++) {
        Unit* unit = (i < 0) ? &sUnits[i + ALL_UNITS] : NULL;
        Actor* actor = (i < 0) ? &unit->actor : play->actorCtx.actorLists[sCategories[i]].first;

        for (; actor != NULL; actor = (i < 0) ? NULL : actor->next) {
            Vec3f at = actor->world.pos;
            Vec3f hit;
            f32 dist;
            f32 score;
            s16 diff;
            s16 pitch;

            if (i < 0) {
                if (unit->state != UNIT_ACTIVE) {
                    continue;
                }
                at.y += 38.0f;
            } else {
                if ((actor->update == NULL) || (actor->draw == NULL) ||
                    ((sCategories[i] == ACTORCAT_NPC) && (!IsAttackable(actor, player) || GetNpcData(actor)->defeated))) {
                    continue;
                }
                at.y += 14.0f;
            }
            dist = Math_Vec3f_DistXZ(from, &at);
            diff = Math_Vec3f_Yaw(from, &at) - yaw;
            pitch = Math_Atan2S(from->y - at.y, MAX(dist, 1.0f));
            if ((ABS_ALT(diff) > 0xE00) || (pitch > 0x3000) || (pitch < -0x1C00) || (dist > 1700.0f)) {
                continue;
            }
            score = (dist + 200.0f) * (1.0f + (ABS_ALT(diff) / 1500.0f)) * ((i < 0) ? 0.6f : 1.0f);
            if ((score < best) && !IsBlocked(play, from, &at, &hit, true)) {
                best = score;
                *target = at;
                found = true;
            }
        }
    }
    return found;
}

// Expects the position of the helicopter from Army_SetHelicopterMatrix.
void Army_FireRocket(PlayState* play, Player* player, Vec3f* velocity, s16 yaw, s16 pitch, s32 side) {
    Vec3f muzzle;
    Vec3f target;
    Vec3f dir;
    f32 length;
    f32 speed;

    GetPodPos(side, &muzzle);
    if (FindRocketTarget(play, player, &muzzle, yaw, &target)) {
        Math_Vec3f_Diff(&target, &muzzle, &dir);
        dir.x += Rand_CenteredFloat(24.0f);
        dir.z += Rand_CenteredFloat(24.0f);
    } else {
        pitch += 0x500; // A bit below the horizon, or they would all end up in the sky
        dir.x = Math_SinS(yaw) * Math_CosS(pitch);
        dir.y = -Math_SinS(pitch);
        dir.z = Math_CosS(yaw) * Math_CosS(pitch);
    }
    length = MAX(sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z)), 0.01f);
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    // Never slower than the helicopter that fires them
    speed = (velocity->x * dir.x) + (velocity->y * dir.y) + (velocity->z * dir.z);
    FireRocket(play, &muzzle, &dir, ROCKET_SPEED + MAX(speed, 0.0f), true);
}

// One that lives in the other game. It can be hit here, but does nothing by itself. Returns true if it makes the noise of
// a tank.
static s32 UpdateTheirs(PlayState* play, Unit* unit) {
    UpdateHits(play, unit);
    SetActorPos(play, unit);
    SetColliders(play, unit);
    if (unit->state == UNIT_WRECK) {
        return false;
    }
    if (unit->isHeli) {
        Army_PlayRotor(play, &unit->pos, &unit->velocity, &unit->actor.projectedPos,
                       (unit->state == UNIT_CRASHING) ? 1.25f + (Math_SinS(unit->timer * 0x1800) * 0.2f)
                                                      : (unit->isArmy ? 0.92f : 1.04f),
                       0.62f);
        Water_Downwash(play, &unit->pos, 1.0f);
        return false;
    }
    if (Vehicle_IsDriving()) {
        return false;
    }
    VehicleSound_PlayTank(&unit->actor.projectedPos, fabsf(unit->speed) / 8.5f);
    return true;
}

void Army_Update(PlayState* play) {

    Player* player = GET_PLAYER(play);
    static s8 sLastStars;
    s32 stars = Army_HasSky(play) ? Wanted_GetStars() : 0;
    s32 isArmy = stars >= ARMY_STARS;
    s32 isRelieved;
    s32 isPaused;
    s32 i;
    static u8 sHasEngine;
    s32 hasEngine = false;

    if ((player == NULL) || (player->actor.init != NULL)) {
        return;
    }
    isPaused = !IsSafeToAttack(play, player) || (gSaveContext.save.saveInfo.playerData.health <= 0);
    for (i = 0; i < MAX_TRACERS; i++) {
        DECR(sTracers[i].life);
    }

    if (stars < HELI_STARS) {
        sHeliWait = 40;
    } else if (isArmy && (sLastStars < ARMY_STARS)) {
        sHeliWait = MIN(sHeliWait, 60);
    }
    if (!isArmy) {
        sTankWait = 100;
    }
    sLastStars = stars;
    if (!isPaused) {
        // One of the police, or two of the army
        if ((stars >= HELI_STARS) && (DECR(sHeliWait) == 0) && (Count(true, isArmy) < (isArmy ? MAX_HELIS : 1)) &&
            IsOutside(play, player)) {
            SendHeli(play, player, isArmy);
        }
        if (isArmy && (DECR(sTankWait) == 0) && (Count(false, false) < MAX_TANKS) && IsOutside(play, player)) {
            SendTank(play, player);
        }
    }
    isRelieved = isArmy && (Count(true, true) > 0); // The police goes home when the army is there.

    for (i = 0; i < MAX_UNITS; i++) {
        Unit* unit = &sUnits[i];
        s32 isLeaving = (stars < ((unit->isHeli && !unit->isArmy) ? HELI_STARS : ARMY_STARS)) ||
                        (unit->isHeli && !unit->isArmy && isRelieved);

        if (unit->state == UNIT_NONE) {
            continue;
        }
        UpdateHits(play, unit);
        unit->rotor += 0x2B00;
        if (!isPaused || (unit->state != UNIT_ACTIVE)) {
            unit->timer = MIN(unit->timer + 1, 30000);
            if (unit->state == UNIT_CRASHING) {
                UpdateCrash(play, unit);
            } else if (unit->state == UNIT_WRECK) {
                UpdateWreck(play, unit);
            } else if (unit->isHeli) {
                UpdateHeli(play, player, unit, isLeaving);
                if (unit->isHooked) {
                    UpdateHooked(play, player, unit);
                }
            } else {
                UpdateTank(play, player, unit, isLeaving);
            }
        }
        if (unit->state == UNIT_NONE) {
            continue;
        }
        SetActorPos(play, unit);
        SetColliders(play, unit);

        if (unit->state == UNIT_WRECK) {
            continue;
        }
        if (unit->isHeli) {
            // The heavier one of the army sounds a bit deeper. One that falls howls and stutters.
            Army_PlayRotor(play, &unit->pos, &unit->velocity, &unit->actor.projectedPos,
                           (unit->state == UNIT_CRASHING) ? 1.25f + (Math_SinS(unit->timer * 0x1800) * 0.2f)
                                                          : (unit->isArmy ? 0.92f : 1.04f),
                           0.62f);
            Water_Downwash(play, &unit->pos, 1.0f);
        } else if (!Vehicle_IsDriving()) {
            VehicleSound_PlayTank(&unit->actor.projectedPos, fabsf(unit->speed) / 8.5f);
            hasEngine = true;
        }
        // Gone once nobody can see it anymore
        if ((isLeaving || (unit->emptyTime >= EMPTY_FRAMES)) && !IsOnScreen(play, &unit->pos) &&
            (Math_Vec3f_DistXZ(&unit->pos, &player->actor.world.pos) > (unit->isHeli ? 1200.0f : 300.0f))) {
            EndUnit(unit);
        }
    }
    for (i = MAX_UNITS; i < ALL_UNITS; i++) {
        if (sUnits[i].state != UNIT_NONE) {
            hasEngine |= UpdateTheirs(play, &sUnits[i]);
        }
    }
    for (i = MAX_TANKS; i < ALL_UNITS; i++) {
        if (sUnits[i].isHeli) {
            UpdateTargets(play, player, &sUnits[i]);
        }
    }
    if (sHasEngine && !hasEngine && !Vehicle_IsDriving()) {
        VehicleSound_StopEngine();
    }
    sHasEngine = hasEngine;
    if (!isPaused) {
        UpdateShells(play, player);
    }
}

// Drawing

static void DrawPart(GraphicsContext* gfxCtx, Gfx* part) {
    Matrix_Push();
    Vehicle_DrawModel(gfxCtx, part);
    Matrix_Pop();
}

// The belts roll by moving their texture.
static void RollTracks(void) {
    static Gfx* sTileSize;
    s32 offset = (s32)(sTread * (16.0f * 4.0f / 15.0f)) & 0x3F;
    s32 i;

    if (sTileSize == NULL) {
        for (i = 0; i < 40; i++) {
            if ((tracks_tank_dl[i].words.w0 >> 24) == G_SETTILESIZE) {
                sTileSize = &tracks_tank_dl[i];
                break;
            }
        }
        if (sTileSize == NULL) {
            return;
        }
    }
    sTileSize->words.w0 = (sTileSize->words.w0 & ~0xFFF) | offset;
    sTileSize->words.w1 = (sTileSize->words.w1 & ~0xFFF) | (offset + (15 << 2));
}

static void DrawShadow(PlayState* play, Unit* unit) {
    CollisionPoly* poly = NULL;
    Vec3f from = unit->pos;
    f32 floorY;
    f32 height;
    MtxF mtx;

    from.y += 30.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    height = unit->pos.y - floorY;
    if ((floorY <= BGCHECK_Y_MIN) || (poly == NULL) || (height > 700.0f)) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, unit->isHeli ? 110 : 180);
    func_800C0094(poly, unit->pos.x, floorY, unit->pos.z, &mtx);
    Matrix_Put(&mtx);
    Matrix_RotateYS(unit->yaw, MTXMODE_APPLY);
    Matrix_Scale(unit->isHeli ? 0.8f : 0.75f, 1.0f, unit->isHeli ? 1.35f : 1.25f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, gCircleShadowDL);
    CLOSE_DISPS(play->state.gfxCtx);
}

// At night the helicopters keep a bright spot on the player.
static void DrawSearchlight(PlayState* play, Unit* unit) {
    CollisionPoly* poly = NULL;
    Vec3f at = unit->aim;
    f32 floorY;
    MtxF mtx;

    if ((!gSaveContext.save.isNight) || (unit->state != UNIT_ACTIVE)) {
        return;
    }
    at.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &at);
    if ((floorY <= BGCHECK_Y_MIN) || (poly == NULL)) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    POLY_XLU_DISP = Gfx_SetupDL(POLY_XLU_DISP, SETUPDL_44);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 250, 215, 95);
    func_800C0094(poly, at.x, floorY + 0.5f, at.z, &mtx);
    Matrix_Put(&mtx);
    Matrix_Scale(0.7f, 1.0f, 0.7f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_XLU_DISP++, gCircleShadowDL);
    CLOSE_DISPS(play->state.gfxCtx);
}

// Strips of light that always face the camera
static void DrawStreak(PlayState* play, Vec3f* from, Vec3f* to, f32 width, s32 alpha, s32 isSlash) {
    Vtx* vtx = GRAPH_ALLOC(play->state.gfxCtx, 4 * sizeof(Vtx));
    Vec3f line;
    Vec3f eye;
    Vec3f side;
    f32 length;
    s32 i;

    line.x = to->x - from->x;
    line.y = to->y - from->y;
    line.z = to->z - from->z;
    eye.x = play->view.eye.x - from->x;
    eye.y = play->view.eye.y - from->y;
    eye.z = play->view.eye.z - from->z;
    side.x = (line.y * eye.z) - (line.z * eye.y);
    side.y = (line.z * eye.x) - (line.x * eye.z);
    side.z = (line.x * eye.y) - (line.y * eye.x);
    length = sqrtf(SQ(side.x) + SQ(side.y) + SQ(side.z));
    if (length < 0.01f) {
        return;
    }
    width *= 10.0f / length;
    for (i = 0; i < 4; i++) {
        f32 sign = (i & 1) ? width : -width;
        f32 along = (i & 2) ? 10.0f : 0.0f;

        if (isSlash) {
            // Pointed at both ends, and the widest in the middle
            sign = (i == 1) ? width : (i == 2) ? -width : 0.0f;
            along = (i == 0) ? 0.0f : (i == 3) ? 10.0f : 5.0f;
        }

        // In tenths, compared to where it starts
        vtx[i].v.ob[0] = (s16)CLAMP((line.x * along) + (side.x * sign), -32000.0f, 32000.0f);
        vtx[i].v.ob[1] = (s16)CLAMP((line.y * along) + (side.y * sign), -32000.0f, 32000.0f);
        vtx[i].v.ob[2] = (s16)CLAMP((line.z * along) + (side.z * sign), -32000.0f, 32000.0f);
        vtx[i].v.flag = 0;
        vtx[i].v.tc[0] = vtx[i].v.tc[1] = 0;
        vtx[i].v.cn[0] = isSlash ? 200 : 255;
        vtx[i].v.cn[1] = isSlash ? 245 : 225;
        vtx[i].v.cn[2] = isSlash ? 255 : 130;
        vtx[i].v.cn[3] = ((i & 2) || isSlash) ? alpha : (alpha / 4);
    }
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Translate(from->x, from->y, from->z, MTXMODE_NEW);
    Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPVertex(POLY_XLU_DISP++, vtx, 4, 0);
    gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 1, 3, 2, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}

void Army_StartStreaks(PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    CLOSE_DISPS(play->state.gfxCtx);
    Matrix_Push();
}

// Pointed at both ends
void Army_DrawStreak(PlayState* play, Vec3f* from, Vec3f* to, f32 width, s32 alpha) {
    DrawStreak(play, from, to, width, alpha, true);
}

void Army_EndStreaks(PlayState* play) {
    Matrix_Pop();
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_XLU_DISP++);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawStreaks(PlayState* play) {
    s32 isAny = false;
    s32 i;

    for (i = 0; i < MAX_TRACERS; i++) {
        isAny |= sTracers[i].life > 0;
    }
    for (i = 0; i < ALL_SHELLS; i++) {
        isAny |= sShells[i].life > 0;
    }
    if (!isAny) {
        return;
    }
    Army_StartStreaks(play);
    for (i = 0; i < MAX_TRACERS; i++) {
        if (sTracers[i].life > 0) {
            if (sTracers[i].slash > 0) {
                // Gets thinner until it's gone
                DrawStreak(play, &sTracers[i].from, &sTracers[i].to, sTracers[i].slash * 0.1f * (sTracers[i].life / 6.0f),
                           MIN(sTracers[i].life * 60, 255), true);
            } else {
                DrawStreak(play, &sTracers[i].from, &sTracers[i].to, 0.9f, sTracers[i].life * 110, false);
            }
        }
    }
    for (i = 0; i < ALL_SHELLS; i++) {
        if (sShells[i].life > 0) {
            Vec3f tail = sShells[i].pos;

            tail.x -= sShells[i].velocity.x * 0.6f;
            tail.y -= sShells[i].velocity.y * 0.6f;
            tail.z -= sShells[i].velocity.z * 0.6f;
            DrawStreak(play, &tail, &sShells[i].pos, 3.0f, 255, false);
        }
    }
    Army_EndStreaks(play);
}

// Covered in thick black fog, like burnt people
static void SetBurnt(GraphicsContext* gfxCtx) {
    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetFogColor(POLY_OPA_DISP++, 0, 0, 0, 255);
    gSPFogPosition(POLY_OPA_DISP++, 0, 1080);
    CLOSE_DISPS(gfxCtx);
}

static Gfx sHandModel[HAND_MODEL_SIZE];
static u8 sHasHandModel;

// The guard's right hand and his spear are a single model. This copies it without the spear, which has corners far away.
static s32 MakeHandModel(u8* object) {
    Gfx* src = (Gfx*)(object + (GUARD_HAND_DL & 0xFFFFFF));
    s16 lengths[32];
    s32 count = 0;
    s32 i;
    s32 k;

    bzero(lengths, sizeof(lengths));
    for (i = 0; i < HAND_MODEL_SIZE; i++) {
        u32 w0 = src[i].words.w0;
        u32 w1 = src[i].words.w1;
        u32 op = w0 >> 24;

        if (op == G_VTX) {
            s32 number = (w0 >> 12) & 0xFF;
            s32 first = ((w0 & 0xFF) >> 1) - number;

            for (k = 0; k < number; k++) {
                if (((first + k) >= 0) && ((first + k) < 32) && ((w1 >> 24) == 0x06)) {
                    lengths[first + k] = ABS_ALT(((Vtx*)(object + (w1 & 0xFFFFFF)))[k].v.ob[1]);
                }
            }
        } else if ((op == G_TRI1) || (op == G_TRI2)) {
            u32 words[2];
            u32 kept[2];
            s32 keptCount = 0;

            words[0] = w0 & 0xFFFFFF;
            words[1] = w1 & 0xFFFFFF;
            for (k = 0; k < ((op == G_TRI2) ? 2 : 1); k++) {
                if ((lengths[(words[k] >> 17) & 0x1F] <= 420) && (lengths[(words[k] >> 9) & 0x1F] <= 420) &&
                    (lengths[(words[k] >> 1) & 0x1F] <= 420)) {
                    kept[keptCount++] = words[k];
                }
            }
            if (keptCount == 0) {
                continue;
            }
            w0 = (((keptCount == 2) ? G_TRI2 : G_TRI1) << 24) | kept[0];
            w1 = (keptCount == 2) ? kept[1] : 0;
        }
        sHandModel[count].words.w0 = w0;
        sHandModel[count].words.w1 = w1;
        count++;
        if (op == G_ENDDL) {
            return true;
        }
    }
    return false;
}

static s32 Gunner_OverrideLimbDraw(UNUSED PlayState* play, s32 limbIndex, Gfx** dList, UNUSED Vec3f* pos,
                                   UNUSED Vec3s* rot, UNUSED Actor* actor) {
    if ((limbIndex == GUARD_LIMB_RIGHT_HAND) && sHasHandModel) {
        *dList = sHandModel;
    }
    return false;
}

// They are guards like any other, drawn with the game's own model.
static void DrawGunners(PlayState* play, Unit* unit) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    s32 slot = Object_GetSlot(&play->objectCtx, OBJECT_SDN);
    uintptr_t savedSegment = gSegments[0x06];
    FlexSkeletonHeader* skeleton;
    void** limbs;
    u8* object;
    s32 side;

    if (unit->gunners == 0) {
        return;
    }
    if ((slot <= OBJECT_SLOT_NONE) || !Object_IsLoaded(&play->objectCtx, slot)) {
        Matrix_Push();
        Matrix_Scale(HELI_SCALE, HELI_SCALE, HELI_SCALE, MTXMODE_APPLY);
        DrawPart(gfxCtx, gunner_heli_dl);
        Matrix_Pop();
        return;
    }
    object = play->objectCtx.slots[slot].segment;
    if (!sHasHandModel) {
        sHasHandModel = MakeHandModel(object);
    }

    OPEN_DISPS(gfxCtx);
    gSegments[0x06] = OS_K0_TO_PHYSICAL(object);
    gSPSegment(POLY_OPA_DISP++, 0x06, object);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    skeleton = Lib_SegmentedToVirtual((void*)GUARD_SKELETON);
    limbs = Lib_SegmentedToVirtual(skeleton->sh.segment);
    for (side = -1; side <= 1; side += 2) {
        Vec3s joints[GUARD_JOINTS];
        s32 isShooting = (unit->burst > 0) && (unit->side == side);
        s32 i;

        if (!(unit->gunners & GUNNER_BIT(side))) {
            continue;
        }
        for (i = 0; i < GUARD_JOINTS; i++) {
            joints[i] = sGunnerPose[i];
        }
        // The gun shakes him, and otherwise he looks around.
        if (isShooting) {
            joints[9].z += (play->gameplayFrames & 2) ? 0x140 : -0x140;
            joints[16].y += (s16)Rand_CenteredFloat(0x300);
        } else {
            joints[16].x += (s16)(Math_SinS((play->gameplayFrames * 0x180) + (side * 0x2000)) * 0xC00);
        }
        Matrix_Push();
        Matrix_Translate(side * 22.0f, 0.0f, 0.0f, MTXMODE_APPLY);
        Matrix_RotateYS(side * 0x4000, MTXMODE_APPLY);
        Matrix_Scale(0.01f, 0.01f, 0.01f, MTXMODE_APPLY);
        // Without an actor, because the renderer keeps extra data for those, and a unit isn't a real one.
        SkelAnime_DrawFlexOpa(play, limbs, joints, skeleton->dListCount, Gunner_OverrideLimbDraw, NULL, NULL);
        Matrix_Pop();
    }
    gSegments[0x06] = savedSegment;
    CLOSE_DISPS(gfxCtx);
}

// Red and blue in turns, below the nose of a police helicopter. Expects the matrix of its body.
static void DrawSirens(GraphicsContext* gfxCtx, s32 time) {
    s32 beat = time % 16;
    s32 isRed = (beat < 8) && (beat != 3);
    s32 isBlue = (beat >= 8) && (beat != 11);

    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, isRed ? 255 : 90, isRed ? 50 : 8, isRed ? 40 : 8, 255);
    gSPDisplayList(POLY_OPA_DISP++, light_red_dl);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, isBlue ? 70 : 8, isBlue ? 130 : 20, isBlue ? 255 : 90, 255);
    gSPDisplayList(POLY_OPA_DISP++, light_blue_dl);
    gDPPipeSync(POLY_OPA_DISP++);
    CLOSE_DISPS(gfxCtx);
}

// Expects the matrix of the helicopter itself. The time is for its lights, and below 0 they are off.
// The guns can be NULL if they just point straight out.
static void DrawHeli(GraphicsContext* gfxCtx, s16 rotor, s16 tailRotor, s32 hasPilot, s32 isArmy, s32 time, const DoorGun* guns) {
    s32 i;

    Matrix_Push();
    Matrix_Scale(HELI_SCALE, HELI_SCALE, HELI_SCALE, MTXMODE_APPLY);
    DrawPart(gfxCtx, isArmy ? body_army_dl : body_police_dl);
    for (i = 0; i < 2; i++) {
        s32 side = (i == 0) ? 1 : -1;

        Matrix_Push();
        Matrix_Translate(side * (DOOR_GUN_OUT / HELI_SCALE), DOOR_GUN_HEIGHT / HELI_SCALE, 0.0f, MTXMODE_APPLY);
        Matrix_RotateYS((side * 0x4000) + ((guns != NULL) ? guns[i].yaw : 0), MTXMODE_APPLY);
        Matrix_RotateXS((guns != NULL) ? guns[i].pitch : 0, MTXMODE_APPLY);
        DrawPart(gfxCtx, doorgun_heli_dl);
        Matrix_Pop();
    }
    if (!isArmy && (time >= 0)) {
        DrawSirens(gfxCtx, time);
    }
    DrawPart(gfxCtx, hasPilot ? cabin_heli_dl : windshield_heli_dl);
    Matrix_Push();
    Matrix_Translate(0.0f, 62.5f, 0.0f, MTXMODE_APPLY);
    Matrix_RotateYS(rotor, MTXMODE_APPLY);
    DrawPart(gfxCtx, rotor_heli_dl);
    Matrix_Pop();
    Matrix_Push();
    Matrix_Translate(4.0f, 35.0f, -113.0f, MTXMODE_APPLY);
    Matrix_RotateXS(tailRotor, MTXMODE_APPLY);
    DrawPart(gfxCtx, tailrotor_heli_dl);
    Matrix_Pop();
    if (hasPilot) {
        // See-through, so that he can be seen
        OPEN_DISPS(gfxCtx);
        gDPPipeSync(POLY_OPA_DISP++);
        gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
        Gfx_SetupDL25_Xlu(gfxCtx);
        gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK);
        gDPSetCombineLERP(POLY_XLU_DISP++, PRIMITIVE, 0, SHADE, 0, 0, 0, 0, PRIMITIVE, 0, 0, 0, COMBINED, 0, 0, 0,
                          COMBINED);
        gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 80, 110, 140, 90);
        Matrix_Scale(0.1f, 0.1f, 0.1f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx);
        gSPDisplayList(POLY_XLU_DISP++, glass_heli_dl);
        gDPPipeSync(POLY_XLU_DISP++);
        gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK);
        CLOSE_DISPS(gfxCtx);
    }
    Matrix_Pop();
}

// The one that the player flies
void Army_SetHelicopterMatrix(Vec3f* pos, s16 yaw, s16 pitch, s16 roll) {
    static Unit sUnit;

    sUnit.pos = *pos;
    sUnit.yaw = yaw;
    sUnit.pitch = pitch;
    sUnit.roll = roll;
    SetHeliMatrix(&sUnit);
}

void Army_DrawHelicopter(PlayState* play, Vec3f* pos, s16 rotor, s16 tailRotor, s32 isArmy, const DoorGun* guns) {
    Vehicle_SetupModels(play, pos);
    DrawHeli(play->state.gfxCtx, rotor, tailRotor, true, isArmy, play->gameplayFrames & 0xFFFF, guns);
}

static void DrawRockets(PlayState* play) {
    s32 i;

    for (i = 0; i < ALL_SHELLS; i++) {
        Shell* rocket = &sShells[i];
        Vec3f* velocity = &rocket->velocity;

        if ((rocket->life == 0) || !rocket->isRocket) {
            continue;
        }
        Vehicle_SetupModels(play, &rocket->pos);
        Matrix_Translate(rocket->pos.x, rocket->pos.y, rocket->pos.z, MTXMODE_NEW);
        Matrix_RotateYS(Math_Atan2S(velocity->x, velocity->z), MTXMODE_APPLY);
        Matrix_RotateXS(Math_Atan2S(-velocity->y, sqrtf(SQ(velocity->x) + SQ(velocity->z))), MTXMODE_APPLY);
        Matrix_RotateZS(rocket->life * 0x900, MTXMODE_APPLY);
        DrawPart(play->state.gfxCtx, rocket_dl);
        DrawPart(play->state.gfxCtx, glow_rocket_dl);
    }
}

#define UNIT_REACH 350.0f // From the middle to the end of a barrel or rotor, with room to spare

void Army_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    s32 isAnyone = false;
    s32 i;

    for (i = 0; i < ALL_SHELLS; i++) {
        isAnyone |= sShells[i].life > 0;
    }
    for (i = 0; i < ALL_UNITS; i++) {
        isAnyone |= sUnits[i].state != UNIT_NONE;
    }
    if (!isAnyone) {
        DrawStreaks(play); // What a blade leaves behind doesn't need any of them.
        return;
    }

    Matrix_Push();
    RollTracks();
    OPEN_DISPS(gfxCtx);
    for (i = 0; i < ALL_UNITS; i++) {
        Unit* unit = &sUnits[i];
        s32 isBurnt = unit->state == UNIT_WRECK;
        Vec3f middle;

        if (unit->state == UNIT_NONE) {
            continue;
        }
        // Apart from the rest: the shadow of a helicopter can be seen while it flies overhead itself.
        DrawShadow(play, unit);
        middle = unit->pos;
        middle.y += 40.0f;
        if (!Camera_CanSee(play, &middle, UNIT_REACH, 20000.0f)) {
            continue;
        }
        Vehicle_SetupModels(play, &unit->actor.focus.pos);
        if (isBurnt) {
            SetBurnt(gfxCtx);
        }
        if (unit->isHeli) {
            SetHeliMatrix(unit);
            DrawGunners(play, unit);
            Vehicle_SetupModels(play, &unit->actor.focus.pos);
            if (isBurnt) {
                SetBurnt(gfxCtx);
            }
            DrawHeli(gfxCtx, isBurnt ? 0x1200 : unit->rotor, isBurnt ? 0x900 : (s16)(unit->rotor * 3), false, unit->isArmy,
                     (unit->state == UNIT_ACTIVE) ? (s32)(play->gameplayFrames & 0xFFFF) : -1, NULL);
        } else {
            SetTankMatrix(unit);
            DrawPart(gfxCtx, hull_tank_dl);
            DrawPart(gfxCtx, tracks_tank_dl);
            DrawPart(gfxCtx, wheels_tank_dl);
            MoveToTurret(unit);
            DrawPart(gfxCtx, turret_tank_dl);
            MoveToBarrel(unit);
            DrawPart(gfxCtx, barrel_tank_dl);
        }
        if (isBurnt) {
            func_800AE5A0(play);
        }
    }
    DrawRockets(play);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    for (i = MAX_TANKS; i < ALL_UNITS; i++) {
        if ((sUnits[i].state != UNIT_NONE) && sUnits[i].isHeli) {
            DrawSearchlight(play, &sUnits[i]);
        }
    }
    CLOSE_DISPS(gfxCtx);
    DrawStreaks(play);
    Matrix_Pop();
}

// ---- Playing together ----

void Army_Describe(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_UNITS; i++) {
        if (sUnits[i].state != UNIT_NONE) {
            Link_AddShow(SHOW_UNIT, i, &sUnits[i], offsetof(Unit, actor));
        }
    }
    for (i = 0; i < MAX_SHELLS; i++) {
        if (sShells[i].life > 0) {
            Link_AddShow(SHOW_SHELL, i, &sShells[i], sizeof(Shell));
        }
    }
}

void Army_Unsee(void) {
    s32 i;

    for (i = FIRST_UNIT; i < (FIRST_UNIT + MAX_UNITS); i++) {
        sIsSeen[i] = false;
    }
    for (i = FIRST_SHELL; i < (FIRST_SHELL + MAX_SHELLS); i++) {
        sWasShell[i] = sShells[i].life > 0;
        sShells[i].life = 0;
    }
}

// Whatever wasn't in what was shown last is gone.
void Army_Settle(void) {
    s32 i;

    for (i = FIRST_UNIT; i < (FIRST_UNIT + MAX_UNITS); i++) {
        if (!sIsSeen[i] && (sUnits[i].state != UNIT_NONE)) {
            EndUnit(&sUnits[i]);
        }
    }
}

void Army_See(PlayState* play, LinkShow kind, s32 index, u32* words, s32 size) {
    if (kind == SHOW_SHELL) {
        Shell* shell = &sShells[FIRST_SHELL + index];
        Vec3f from = shell->pos;

        if ((index >= MAX_SHELLS) || (size != ((s32)sizeof(Shell) / 4))) {
            return;
        }
        Link_Copy(shell, words, size);
        if (!sWasShell[FIRST_SHELL + index]) {
            f32 near = CLAMP(1.1f - (Math_Vec3f_DistXYZ(&play->view.eye, &shell->pos) / 1500.0f), 0.0f, 0.9f);

            if (shell->isRocket && (near > 0.05f)) {
                GunSound_Play(&gSfxDefaultPos, GUN_SOUND_CANNON, 0.85f + (Rand_ZeroOne() * 0.1f), near);
            }
            Smoke(play, &shell->pos, 8.0f, 100, false);
        } else {
            Smoke(play, &from, 3.0f, 60, false);
        }
    } else if ((index < MAX_UNITS) && (size == ((s32)offsetof(Unit, actor) / 4)) && ((words[0] >> 24) <= UNIT_WRECK) &&
               (((words[0] >> 24) != UNIT_NONE))) {
        Unit* unit = &sUnits[FIRST_UNIT + index];
        s16 hitWait = unit->hitWait;
        s32 isNew = unit->state == UNIT_NONE;

        if (isNew) {
            bzero(unit, sizeof(*unit));
        }
        Link_Copy(unit, words, size);
        unit->isHooked = false;
        unit->hitWait = hitWait;
        if (isNew) {
            InitActor(play, unit);
        }
        sIsSeen[FIRST_UNIT + index] = true;
        SetActorPos(play, unit);
    }
}

void Army_OnHit(PlayState* play, u32* words) {
    Unit* unit;
    Vec3f velocity;
    s32 side = words[2];

    if ((words[0] >= MAX_UNITS) || (sUnits[words[0]].state != UNIT_ACTIVE)) {
        return;
    }
    unit = &sUnits[words[0]];
    if (words[1] == HIT_DAMAGE) {
        DamageUnit(play, unit, CLAMP(side, 0, 30));
    } else if (((side == 1) || (side == -1)) && unit->isHeli && (unit->gunners & GUNNER_BIT(side))) {
        velocity.x = Link_Float(words[3]);
        velocity.y = Link_Float(words[4]);
        velocity.z = Link_Float(words[5]);
        ThrowOut(play, GET_PLAYER(play), unit, side, &velocity, words[1] == HIT_THROW_BURNING);
    }
}

void Army_OnTracer(PlayState* play, u32* words) {
    Vec3f from;
    Vec3f to;

    from.x = Link_Float(words[1]);
    from.y = Link_Float(words[2]);
    from.z = Link_Float(words[3]);
    to.x = Link_Float(words[4]);
    to.y = Link_Float(words[5]);
    to.z = Link_Float(words[6]);
    if (words[0] & SLASH_BIT) {
        AddSlash(&from, &to, words[0] & 0xFF);
        return;
    }
    AddTracer(&from, &to);
    Smoke(play, &to, 4.0f, 50, false);
    if ((words[0] < MAX_UNITS) && (sUnits[FIRST_UNIT + words[0]].state != UNIT_NONE)) {
        PlayShot(play, &sUnits[FIRST_UNIT + words[0]], &from);
    }
}

void Army_OnBlast(PlayState* play, Vec3f* pos, u32 flags) {
    ShowBlast(play, pos, (flags & BLAST_BIG) != 0, (flags & BLAST_ROCKET) != 0, (flags & BLAST_PLAYERS) != 0);
}
