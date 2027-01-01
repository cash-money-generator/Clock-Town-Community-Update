#include "base.h"
#include "link.h"
#include "flesh.h"
#include "guns.h"
#include "sprout_models.h"
#include "gun_sound.h"

extern Gfx gCircleShadowDL[];
extern PlayerAnimationHeader gPlayerAnim_link_normal_give_other;
void func_8085B384(Player* player, PlayState* play);
bool Attention_ActorOnScreen(PlayState* play, Actor* actor);

// Offer someone a magic bean and they eat it. Some seconds later it sprouts: their belly swells, they can't move anymore,
// and a Gutsprout breaks out of their chest. That is a man-eating plant on four roots that hunts everyone it can find,
// the player included, until somebody kills it.
//
// Like the army, these aren't real actors. Each only has an actor's data for its colliders.

#define MAX_SPROUTS 3
#define MAX_HOSTS 3
// The second half of these lists are the other player's. His game moves them.
#define ALL_SPROUTS (MAX_SPROUTS * (1 + LINK_PEERS))
#define ALL_HOSTS (MAX_HOSTS * (1 + LINK_PEERS))
// Where those of the player in gLinkPeer start
#define FIRST_SPROUT (MAX_SPROUTS * (1 + gLinkPeer))
#define FIRST_HOST (MAX_HOSTS * (1 + gLinkPeer))
#define FEED_REACH 85.0f
#define SPROUT_HEALTH 70
#define FEET 4
#define HIP_HEIGHT 31.0f
#define THIGH 27.0f
#define SHIN 37.0f
#define WALK_SPEED 19.0f // Link runs at about 6, and Epona at 15.
#define DASH_SPEED 31.0f
#define REACH 70.0f
#define MEAL_RANGE 420.0f
#define MEAL_BITES 5
#define SIGHT 1300.0f
#define SIGHT_UP 420.0f // How much higher or lower someone can be
#define JUMP_HEIGHT 105.0f // What is higher has to be climbed
#define CLIMB_HEIGHT 620.0f
#define CLIMB_SPEED 15.0f
#define MOUNT_FRAMES 6
#define LIP_FRAMES 6
#define RAD(angle) ((s16)(s32)((angle) * 10430.4f))

// Frames, at 20 a second
enum {
    BEAN_THROWN = 12,
    BEAN_EATEN = 21,
    PLAYER_DONE = 26,
    CHEW_END = 62,
    SWELL_FRAMES = 112,
    EMERGE_FRAMES = 24,
    ROAR_END = 58,
    STRIKE_FRAME = 5,
    STRIKE_END = 12,
    SNAP_FRAMES = 8,
    LEAP_FRAMES = 11,
    LOST_FRAMES = 600,
    DEAD_DELAY = 40,
    WILT_FRAMES = 260,
};

typedef enum {
    HOST_NONE,
    HOST_EATING,
    HOST_WAITING,
    HOST_SWELLING,
} HostState;

typedef struct {
    u8 state;
    s16 frame;
    s16 delay;
    s16 yaw;
    s16 lost; // Updates since they were last seen
    u32 key;
    Actor* actor;
    Vec3f pos;
    Vec3f scale;
} Host;

typedef enum {
    SPROUT_NONE,
    SPROUT_EMERGE,
    SPROUT_HUNT,
    SPROUT_BITE,
    SPROUT_SLASH,
    SPROUT_LEAP,
    SPROUT_CLIMB,
    SPROUT_GRAB,
    SPROUT_FEED,
    SPROUT_HURT,
    SPROUT_WILT,
} SproutState;

// What it does with someone it picked up
typedef enum {
    GRAB_TEAR,  // In two
    GRAB_LIMBS, // One after the other
    GRAB_SLAM,  // Against the floor
    GRAB_EAT,   // Whole, if they are small
} GrabKind;

typedef enum {
    MOOD_RUN,
    MOOD_DASH,
    MOOD_ZIGZAG,
    MOOD_TWITCH,
} Mood;

typedef struct {
    Vec3f pos;
    Vec3f from;
    Vec3f to;
    f32 step; // 1 when it stands
} Foot;

typedef struct {
    u8 state;
    u8 hasStruck;
    s8 side; // Which arm, or which way around obstacles
    s16 frame;
    s16 health;
    s16 hitWait;
    s16 flash;
    s16 burn;
    f32 charred; // By fire, 0 to 1. This stays.
    s16 yaw;
    s16 detour;
    s16 detourYaw;
    s16 stuck;
    s16 think;
    s16 voiceWait;
    s16 headYaw;
    f32 bulletDamage;
    f32 speed;
    f32 fall;
    f32 scale;
    f32 open; // Of the mouth, 0 to 1
    f32 rear; // Head and arms up in the air
    f32 lunge;
    f32 slash;
    f32 sink; // 1 when it lies on the floor
    Vec3f pos;
    Vec3f start;
    Actor* target;
    Actor* skipped; // Can't be reached
    Actor* prey;    // In its claws
    Actor* meal;    // A body
    Vec3f preyScale;
    Vec3f mouth; // These are only known if it was drawn.
    Vec3f claws[2];
    u32 drawnFrame;
    u8 mood;
    u8 grab;
    u8 isHungry;
    s16 moodTime;
    s16 snap;
    s16 drool;
    s16 twitchWait;
    s16 sated; // Frames in which the player is left alone
    s16 roll;
    s16 rollTo;
    s16 swerve;
    f32 hop; // Above the floor
    f32 hopSpeed;
    f32 hold; // Arms closed around someone, 0 to 1
    f32 lift;
    f32 tear;
    f32 tilt; // 1 when it hangs on a wall
    u8 isOnWall;
    u8 isJump; // Up in one go
    s16 lipFrame; // Since it reached the edge
    s16 climbWait;
    Vec3f wallNormal;
    Vec3f climbFrom;
    Vec3f climbTo; // On top
    Foot feet[FEET];
    Actor actor;
    ColliderCylinder body;
    ColliderCylinder bite;
} Sprout;

static Host sHosts[ALL_HOSTS];
static Sprout sSprouts[ALL_SPROUTS];
static u8 sIsSeen[ALL_SPROUTS];
static struct {
    Host* host; // NULL if nothing is going on
    ActorFunc playerUpdate;
} sFeed;
static s32 sIsKilling;
static f32 sScreamPitch[] = { 0.55f, 1.2f, 0.8f, 0.7f };
static f32 sLoud = 1.0f;

static ColliderCylinderInit sBodyInit = {
    { COL_MATERIAL_WOOD, AT_NONE, AC_ON | AC_TYPE_PLAYER | AC_TYPE_ENEMY, OC1_ON | OC1_TYPE_PLAYER, OC2_TYPE_1, COLSHAPE_CYLINDER },
    { ELEM_MATERIAL_UNK2, { 0x00000000, 0x00, 0x00 }, { 0xF7CFFFFF, 0x00, 0x00 }, ATELEM_NONE, ACELEM_ON, OCELEM_ON },
    { 26, 74, 0, { 0, 0, 0 } },
};

static ColliderCylinderInit sBiteInit = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER | AT_TYPE_ENEMY, AC_NONE, OC1_NONE, OC2_NONE, COLSHAPE_CYLINDER },
    { ELEM_MATERIAL_UNK2, { DMG_SWORD, 0x00, 0x08 }, { 0x00000000, 0x00, 0x00 }, ATELEM_ON | ATELEM_SFX_NORMAL, ACELEM_NONE, OCELEM_NONE },
    { 25, 72, 0, { 0, 0, 0 } },
};

// Colliders only work for actors with an update function.
static void Sprout_ActorUpdate(UNUSED Actor* thisx, UNUSED PlayState* play) {
}

void Sprout_Reset(void) {
    bzero(sHosts, sizeof(sHosts));
    bzero(sSprouts, sizeof(sSprouts));
    sFeed.host = NULL;
    sIsKilling = false;
}

static s32 IsTheirs(Sprout* sprout) {
    return sprout >= &sSprouts[MAX_SPROUTS];
}

static s32 IsAlive(Sprout* sprout) {
    return (sprout->state != SPROUT_NONE) && (sprout->state != SPROUT_WILT);
}

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

static f32 GetFloor(PlayState* play, f32 x, f32 y, f32 z) {
    CollisionPoly* poly;
    Vec3f pos;

    pos.x = x;
    pos.y = y;
    pos.z = z;
    return BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
}

static s32 IsWallBetween(PlayState* play, Vec3f* from, Vec3f* to, f32 height) {
    CollisionPoly* poly;
    Vec3f a = *from;
    Vec3f b = *to;
    Vec3f hit;
    s32 bgId;

    a.y += height;
    b.y += height;
    return BgCheck_EntityLineTest1(&play->colCtx, &a, &b, &hit, &poly, true, false, false, true, &bgId);
}

static void SendSound(Sprout* sprout, u32 kind, u32 id, f32 loudness);

static void PlaySound(Sprout* sprout, u16 sfxId, s32 pitch) {
    SendSound(sprout, 1 + pitch, sfxId, 1.0f);
    AudioSfx_PlaySfx(sfxId, &sprout->actor.projectedPos, 4, &sScreamPitch[pitch], &sLoud, &gSfxDefaultReverb);
}

// Its own voice
static void SendSound(Sprout* sprout, u32 kind, u32 id, f32 loudness) {
    u32 words[3];

    if (!Link_CanSend() || IsTheirs(sprout)) {
        return;
    }
    words[0] = sprout - sSprouts;
    words[1] = (kind << 16) | id;
    words[2] = Link_Word(loudness);
    Link_Send(LINK_SOUND, words, 3);
}

static void Voice(Sprout* sprout, GunSoundId id, f32 loudness) {
    Actor* actor = &sprout->actor;
    f32 near = 1.0f - (sqrtf(actor->xyzDistToPlayerSq) / 1500.0f);
    f32 side = actor->projectedPos.x / MAX(fabsf(actor->projectedPos.z) + 60.0f, 60.0f);

    SendSound(sprout, 0, id, loudness);
    if (near > 0.05f) {
        GunSound_PlayBeast(id, 0.86f + (Rand_ZeroOne() * 0.32f), CLAMP(near * near * loudness, 0.0f, 1.0f), CLAMP(side, -1.0f, 1.0f));
    }
}

// Something with too many legs, coming closer
static void Tap(Sprout* sprout) {
    Actor* actor = &sprout->actor;
    f32 near = 1.0f - (sqrtf(actor->xyzDistToPlayerSq) / 1100.0f);
    f32 side = actor->projectedPos.x / MAX(fabsf(actor->projectedPos.z) + 60.0f, 60.0f);

    if (near > 0.05f) {
        GunSound_PlayTap(0.8f + (Rand_ZeroOne() * 0.45f), CLAMP(near * near * (0.55f + (Rand_ZeroOne() * 0.35f)), 0.0f, 1.0f),
                         CLAMP(side, -1.0f, 1.0f));
    }
}

static void Scream(Sprout* sprout) {
    Voice(sprout, GUN_SOUND_SHRIEK, 1.0f);
    PlaySound(sprout, NA_SE_EN_KAICHO_ATTACK, 0);
    sprout->voiceWait = 40 + (s16)(Rand_ZeroOne() * 50.0f);
}

// It's never quiet.
static void Mutter(Sprout* sprout) {
    Voice(sprout, (Rand_ZeroOne() < 0.45f) ? GUN_SOUND_SNARL : GUN_SOUND_CHITTER, 0.8f);
    sprout->voiceWait = 14 + (s16)(Rand_ZeroOne() * 34.0f);
}

// For the rest of the mod

// Whether the player's own hands are busy with it
s32 Sprout_IsFeeding(void) {
    return sFeed.host != NULL;
}

s32 Sprout_IsHost(Actor* actor) {
    s32 i;

    for (i = 0; i < ALL_HOSTS; i++) {
        if ((sHosts[i].state != HOST_NONE) && (sHosts[i].state != HOST_WAITING) && (sHosts[i].actor == actor)) {
            return true;
        }
    }
    for (i = 0; i < ALL_SPROUTS; i++) {
        if ((sSprouts[i].state == SPROUT_GRAB) && (sSprouts[i].prey == actor)) {
            return true; // Not grown in there, but just as helpless
        }
    }
    return false;
}

s32 Sprout_IsChewing(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_HOSTS; i++) {
        if ((sHosts[i].state == HOST_EATING) && (sHosts[i].actor == actor)) {
            return true;
        }
    }
    return false;
}

// Something of ours grows in there already, so the other plants leave them alone.
static s32 IsSown(Actor* actor) {
    s32 i;

    for (i = 0; i < MAX_HOSTS; i++) {
        if ((sHosts[i].state != HOST_NONE) && (sHosts[i].actor == actor)) {
            return true;
        }
    }
    return false;
}

s32 Sprout_IsSprout(Actor* actor) {
    return (actor >= &sSprouts[0].actor) && ((u8*)actor < (u8*)&sSprouts[ALL_SPROUTS]);
}

s32 Sprout_IsKilling(void) {
    return sIsKilling;
}

static Sprout* FindNear(Vec3f* pos, f32 reach) {
    Sprout* best = NULL;
    s32 i;

    for (i = 0; i < ALL_SPROUTS; i++) {
        if (IsAlive(&sSprouts[i])) {
            f32 dist = Math_Vec3f_DistXYZ(&sSprouts[i].pos, pos);

            if (dist < reach) {
                reach = dist;
                best = &sSprouts[i];
            }
        }
    }
    return best;
}

// Everyone near one of these runs from it, or fights it, instead of the player. They all look at how far away the player
// is and in which direction, so for as long as it's close, those say where the plant is.
s32 Sprout_Distract(Actor* actor) {
    Sprout* sprout = FindNear(&actor->world.pos, 450.0f);
    f32 dist;

    if ((sprout == NULL) || (GetNpcData(actor)->state == NPC_STATE_DOWNED)) {
        return false;
    }
    dist = Math_Vec3f_DistXZ(&sprout->pos, &actor->world.pos);
    if (!GetNpcData(actor)->isOnSprout && (actor->xzDistToPlayer < dist)) {
        return false;
    }
    actor->xzDistToPlayer = dist;
    actor->playerHeightRel = sprout->pos.y - actor->world.pos.y;
    actor->xyzDistToPlayerSq = SQ(dist) + SQ(actor->playerHeightRel);
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(&actor->world.pos, &sprout->pos);
    return true;
}

// How far the belly sticks out at the moment. See dismember.c.
s32 Sprout_GetSwell(Actor* actor, Swell* swell) {
    s32 i;

    for (i = 0; i < ALL_HOSTS; i++) {
        Host* host = &sHosts[i];

        if ((host->state == HOST_SWELLING) && (host->actor == actor)) {
            f32 grown = Ease(host->frame / 88.0f);
            f32 force = grown * (0.6f + (0.4f * Ease((host->frame - 70) / 30.0f)));
            f32 kick = Math_SinS(host->frame * 0x1D00) * Math_SinS(host->frame * 0x0B00);

            // Something in there is looking for a way out.
            // The rest is a belly of its own, because most people don't have enough corners there to look round.
            swell->forward = (0.42f * grown) + (0.10f * force * fabsf(kick));
            swell->side = (0.34f * grown) + (0.08f * force * kick);
            swell->grown = grown;
            swell->force = force;
            swell->time = host->frame;
            swell->up = (0.10f * grown) + (0.08f * force * Math_SinS(host->frame * 0x2900));
            swell->shift = 0.22f * force * Math_SinS(host->frame * 0x1700);
            swell->yaw = actor->shape.rot.y;
            return true;
        }
    }
    return false;
}

// The hosts

static s32 IsInList(PlayState* play, Actor* actor) {
    Actor* other;
    s32 category;

    if (Link_IsFriend(actor)) {
        return true;
    }

    for (category = 0; category < ACTORCAT_MAX; category++) {
        for (other = play->actorCtx.actorLists[category].first; other != NULL; other = other->next) {
            if (other == actor) {
                return actor->update != NULL;
            }
        }
    }
    return false;
}

static s32 StillExists(PlayState* play, Actor* actor) {
    return (actor != NULL) && IsInList(play, actor) && GetNpcData(actor)->hasEatenBean;
}

static void SetActorPos(PlayState* play, Sprout* sprout) {
    Player* player = GET_PLAYER(play);
    Actor* actor = &sprout->actor;

    actor->prevPos = actor->world.pos;
    actor->world.pos = sprout->pos;
    actor->focus.pos = sprout->pos;
    actor->focus.pos.x += Math_SinS(sprout->yaw) * 12.0f;
    actor->focus.pos.y += sprout->hop + 56.0f * (1.0f - (0.8f * sprout->sink)) * sprout->scale;
    actor->focus.pos.z += Math_CosS(sprout->yaw) * 12.0f;
    actor->shape.rot.y = actor->world.rot.y = sprout->yaw;
    actor->shape.rot.x = (s16)(-0x4000 * sprout->tilt);
    if (sprout->isOnWall) {
        // Its back is away from the wall.
        actor->focus.pos.x = sprout->pos.x + (sprout->wallNormal.x * 44.0f);
        actor->focus.pos.y = sprout->pos.y + 12.0f;
        actor->focus.pos.z = sprout->pos.z + (sprout->wallNormal.z * 44.0f);
    }
    actor->speed = sprout->speed;
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(&sprout->pos, &player->actor.world.pos);
    actor->xzDistToPlayer = Math_Vec3f_DistXZ(&sprout->pos, &player->actor.world.pos);
    actor->playerHeightRel = player->actor.world.pos.y - sprout->pos.y;
    actor->xyzDistToPlayerSq = SQ(actor->xzDistToPlayer) + SQ(actor->playerHeightRel);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &actor->focus.pos, &actor->projectedPos, &actor->projectedW);
}

static void GetHome(Sprout* sprout, s32 index, Vec3f* pos) {
    f32 x = ((index & 1) ? 23.0f : -23.0f) * sprout->scale;
    f32 z = ((index & 2) ? 18.0f : -18.0f) * sprout->scale;
    f32 sin = Math_SinS(sprout->yaw);
    f32 cos = Math_CosS(sprout->yaw);
    s16 pitch = (s16)(-0x4000 * sprout->tilt);

    pos->y = sprout->pos.y - (z * Math_SinS(pitch));
    z *= Math_CosS(pitch);
    pos->x = sprout->pos.x + (x * cos) + (z * sin);
    pos->z = sprout->pos.z - (x * sin) + (z * cos);
}

static void InitActor(PlayState* play, Sprout* sprout) {
    sprout->actor.id = ACTOR_EN_TEST; // Nothing that the game treats in a special way
    sprout->actor.category = ACTORCAT_PROP;
    sprout->actor.hintId = TATL_HINT_ID_NONE;
    sprout->actor.attentionRangeType = ATTENTION_RANGE_5;
    sprout->actor.flags = ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_HOSTILE;
    sprout->actor.update = Sprout_ActorUpdate;
    sprout->actor.colChkInfo.mass = MASS_IMMOVABLE;
    sprout->actor.colChkInfo.health = 1;
    Collider_InitAndSetCylinder(play, &sprout->body, &sprout->actor, &sBodyInit);
    Collider_InitAndSetCylinder(play, &sprout->bite, &sprout->actor, &sBiteInit);
}

static void StartSprout(PlayState* play, Vec3f* pos, s16 yaw) {
    Sprout* sprout = NULL;
    s32 i;

    for (i = 0; i < MAX_SPROUTS; i++) {
        if (sSprouts[i].state == SPROUT_NONE) {
            sprout = &sSprouts[i];
        }
    }
    if (sprout == NULL) {
        return;
    }
    bzero(sprout, sizeof(*sprout));
    sprout->state = SPROUT_EMERGE;
    sprout->health = SPROUT_HEALTH;
    sprout->pos = sprout->start = *pos;
    sprout->yaw = yaw;
    sprout->scale = 0.2f;
    sprout->side = (Rand_ZeroOne() < 0.5f) ? -1 : 1;
    InitActor(play, sprout);
    for (i = 0; i < FEET; i++) {
        GetHome(sprout, i, &sprout->feet[i].pos);
        sprout->feet[i].step = 1.0f;
    }
    SetActorPos(play, sprout);
    Scream(sprout);
}

static void Burst(PlayState* play, Player* player, Host* host) {
    Actor* actor = host->actor;
    NpcData* data = GetNpcData(actor);
    Vec3f pos;
    s16 yaw = actor->shape.rot.y;

    actor->scale = host->scale;
    Reactions_GetChestPos(actor, &pos);
    if (!data->defeated) {
        Reactions_DieAs(play, player, actor, DEATH_FALL_BACK);
        // On their back, whichever way that is
        data->baseRot.y = yaw;
        actor->world.rot.y = yaw + 0x8000;
        actor->speed = 4.5f;
        data->holeState = HOLE_REQUESTED;
        data->holeYaw = yaw;
    }
    pos.x += Math_SinS(yaw) * 8.0f;
    pos.z += Math_CosS(yaw) * 8.0f;
    if (data->canBleed) {
        Blood_SpawnHit(play, &pos);
        Splatter_Jet(&pos, yaw, 26, 13.0f, 9.0f, 10.0f);
        Splatter_Spray(&pos, 40, 12.0f, 14.0f, 10.0f);
        Blood_SplashPlayer(play, &pos, 170.0f, 5, 1.1f);
        Splatter_Pool(play, &actor->world.pos, 42.0f);
    }
    Splatter_ChunksOf(actor, &pos, 16, 10.0f);
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
    Actor_RequestQuakeAndRumble(actor, play, 5, 10);
    StartSprout(play, &host->pos, yaw);
    host->state = HOST_NONE;
}

static void UpdateHost(PlayState* play, Player* player, Host* host) {
    Actor* actor = host->actor;
    NpcData* data;

    if (!StillExists(play, actor)) {
        if (sFeed.host == host) {
            host->frame = CHEW_END; // The player has to stop first, and he only does that at the end.
            return;
        }
        // Whoever the other game takes away and brings back is somebody new to this one.
        host->actor = actor = (host->state == HOST_WAITING) ? Link_FindActor(play, host->key) : NULL;
        if (actor == NULL) {
            if ((host->state != HOST_WAITING) || (++host->lost > LOST_FRAMES)) {
                host->state = HOST_NONE;
            }
            return;
        }
        GetNpcData(actor)->hasEatenBean = true;
    }
    host->lost = 0;
    data = GetNpcData(actor);
    if (data->defeated && (host->state != HOST_SWELLING)) {
        if (sFeed.host == host) {
            host->frame = CHEW_END;
            return;
        }
        // It also grows in someone who has died in the meantime, if there is enough left.
        if (host->state == HOST_EATING) {
            actor->scale = host->scale;
            host->state = HOST_WAITING;
            host->delay = DEAD_DELAY;
        }
        if (data->isEaten || (actor->draw == NULL) || (actor->scale.x < 0.0001f)) {
            host->state = HOST_NONE;
            return;
        }
        host->delay = MIN(host->delay, DEAD_DELAY);
        if ((--host->delay > 0) || !IsSafeToAttack(play, player)) {
            return;
        }
        host->pos = actor->world.pos;
        host->scale = actor->scale;
        Burst(play, player, host);
        return;
    }

    if (host->state == HOST_WAITING) {
        if ((--host->delay > 0) || !IsSafeToAttack(play, player)) {
            return;
        }
        if (!Reactions_TakeOver(play, actor, NULL)) {
            host->delay = 20; // Not now
            return;
        }
        host->state = HOST_SWELLING;
        host->frame = 0;
        host->pos = actor->world.pos;
        host->scale = actor->scale;
        host->yaw = actor->shape.rot.y;
        data->state = NPC_STATE_EXECUTED;
        DetachNpcFromPlayer(player, actor);
        Reactions_CryHurt(actor);
        return;
    }

    host->frame++;
    if (host->state == HOST_EATING) {
        Math_ScaledStepToS(&actor->shape.rot.y, actor->yawTowardsPlayer, 0xA00);
        Reactions_Animate(play, actor, 1.0f);
        if (host->frame == BEAN_EATEN) {
            Actor_PlaySfx(actor, NA_SE_EN_SUISEN_EAT);
        }
        if (host->frame > BEAN_EATEN) {
            actor->scale.y = host->scale.y * (1.0f + (0.02f * Math_SinS(host->frame * 0x3000)));
            if ((host->frame % 11) == 0) {
                Actor_PlaySfx(actor, NA_SE_EN_DODO_M_EAT);
            }
        }
        if ((data->state != NPC_STATE_EXECUTED) || (host->frame >= CHEW_END)) {
            actor->scale = host->scale;
            if (data->state == NPC_STATE_EXECUTED) {
                Reactions_Return(actor);
            }
            host->state = HOST_WAITING;
            host->delay = 60 + (s16)(Rand_ZeroOne() * 100.0f); // Together with the chewing, 5 to 10 seconds
        }
        return;
    }

    // Swelling
    if (!data->defeated) {
        f32 fear = Ease(host->frame / 40.0f);
        f32 end = Ease((host->frame - (SWELL_FRAMES - 24)) / 20.0f);
        Vec3f chest;

        data->state = NPC_STATE_EXECUTED;
        actor->speed = 0.0f;
        actor->world.pos = host->pos;
        actor->world.pos.y += fabsf(Math_SinS(host->frame * 0x3300)) * 3.0f * end;
        actor->shape.rot.y = host->yaw + (s16)(Math_SinS(host->frame * 0x4600) * ((0x180 * fear) + (0x700 * end)));
        actor->shape.rot.z = (s16)(Math_SinS(host->frame * 0x3900) * ((0x80 * fear) + (0x300 * end)));
        actor->shape.rot.x = (s16)(-0x700 * end);
        Reactions_Animate(play, actor, 1.0f + (2.4f * fear));
        if ((host->frame % 21) == 12) {
            if (host->frame > 45) {
                Reactions_Shout(actor);
            } else {
                Reactions_CryHurt(actor);
            }
        }
        if ((host->frame % 13) == 5) {
            Actor_PlaySfx(actor, NA_SE_PL_DEKUNUTS_STRUGGLE);
        }
        Reactions_GetChestPos(actor, &chest);
        chest.x += Math_SinS(actor->shape.rot.y) * 12.0f;
        chest.z += Math_CosS(actor->shape.rot.y) * 12.0f;
        if ((end > 0.0f) && data->canBleed && ((host->frame % 3) == 0)) {
            Splatter_Jet(&chest, actor->shape.rot.y, 4, 6.0f, 4.0f, 7.0f);
            Blood_SpawnDroplets(play, &chest, 3, 2.0f, 3.0f);
        }
    } else if (data->isEaten) {
        host->state = HOST_NONE;
        return;
    }
    if (host->frame >= SWELL_FRAMES) {
        actor->shape.rot.y = host->yaw;
        actor->shape.rot.x = actor->shape.rot.z = 0;
        Burst(play, player, host);
    } else if (data->defeated) {
        host->pos = actor->world.pos;
        Burst(play, player, host);
    }
}

static void EndFeeding(PlayState* play, Player* player) {
    player->actor.update = sFeed.playerUpdate;
    sFeed.host = NULL;
    func_8085B384(player, play); // Stand idle
}

static void Sprout_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;

    if (sFeed.host == NULL) {
        thisx->update = sFeed.playerUpdate;
        return;
    }
    if ((sFeed.host->state != HOST_EATING) || (sFeed.host->frame >= PLAYER_DONE) || (play->csCtx.state != CS_STATE_IDLE) ||
        (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        EndFeeding(play, player);
        return;
    }
    PlayerAnimation_Update(play, &player->skelAnime);
}

static Actor* FindEater(PlayState* play, Player* player) {
    Actor* nearest = NULL;
    f32 nearestDist = FEED_REACH;
    s32 category;

    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            s16 yaw;

            if ((actor->draw == NULL) || !(actor->flags & ACTOR_FLAG_INSIDE_CULLING_VOLUME) || !IsAttackable(actor, player) ||
                !Reactions_IsLiving(actor) || (actor->xzDistToPlayer >= nearestDist) || (fabsf(actor->playerHeightRel) > 40.0f)) {
                continue;
            }
            yaw = actor->yawTowardsPlayer + 0x8000 - player->actor.shape.rot.y;
            if ((ABS_ALT(yaw) > 0x3800) || GetNpcData(actor)->hasEatenBean || (GetNpcData(actor)->state == NPC_STATE_FIGHT) ||
                (GetNpcData(actor)->state == NPC_STATE_DOWNED) ||
                IsWallBetween(play, &player->actor.world.pos, &actor->world.pos, 25.0f)) {
                continue;
            }
            nearest = actor;
            nearestDist = actor->xzDistToPlayer;
        }
    }
    return nearest;
}

static s32 HasRoom(void) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < MAX_HOSTS; i++) {
        count += sHosts[i].state != HOST_NONE;
    }
    for (i = 0; i < MAX_SPROUTS; i++) {
        count += sSprouts[i].state != SPROUT_NONE;
    }
    return count < MAX_SPROUTS;
}

s32 Sprout_Feed(PlayState* play, Player* player, Actor* actor) {
    NpcData* data = GetNpcData(actor);
    Host* host = NULL;
    s32 i;

    for (i = 0; i < MAX_HOSTS; i++) {
        if (sHosts[i].state == HOST_NONE) {
            host = &sHosts[i];
        }
    }
    if ((host == NULL) || !HasRoom() || !Reactions_TakeOver(play, actor, NULL)) {
        return false;
    }
    if (data->isFloating) {
        return false;
    }
    bzero(host, sizeof(*host));
    host->state = HOST_EATING;
    host->actor = actor;
    host->key = Link_GetKey(actor);
    host->scale = actor->scale;
    data->hasEatenBean = true;
    data->state = NPC_STATE_EXECUTED;
    actor->speed = 0.0f;
    DetachNpcFromPlayer(player, actor);

    sFeed.host = host;
    sFeed.playerUpdate = player->actor.update;
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.shape.rot.y = player->yaw = actor->yawTowardsPlayer + 0x8000;
    player->actor.update = Sprout_PlayerUpdate;
    PlayerAnimation_Change(play, &player->skelAnime, &gPlayerAnim_link_normal_give_other, 1.0f, 0.0f,
                           Animation_GetLastFrame(&gPlayerAnim_link_normal_give_other), ANIMMODE_ONCE, -4.0f);
    return true;
}

// The bean's button normally only does something in soft soil.
void Sprout_PreUpdate(PlayState* play) {
    static const u16 sButtons[] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT };
    Input* input = CONTROLLER1(&play->state);
    Player* player = GET_PLAYER(play);
    s32 i;

    if ((player == NULL) || (player->transformation != PLAYER_FORM_HUMAN) || Sprout_IsFeeding() || !CanBeKilled() ||
        !IsPlayerReady(play, player) || (AMMO(ITEM_MAGIC_BEANS) <= 0)) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sButtons); i++) {
        Actor* actor;

        if (!CHECK_BTN_ALL(input->press.button, sButtons[i]) ||
            (GET_CUR_FORM_BTN_ITEM(EQUIP_SLOT_C_LEFT + i) != ITEM_MAGIC_BEANS)) {
            continue;
        }
        actor = FindEater(play, player);
        if ((actor != NULL) && Sprout_Feed(play, player, actor)) {
            input->press.button &= ~sButtons[i];
            Inventory_ChangeAmmo(ITEM_MAGIC_BEANS, -1);
        }
        return;
    }
}

// The plant

static void StartState(Sprout* sprout, SproutState state) {
    sprout->state = state;
    sprout->frame = 0;
    sprout->hasStruck = false;
}

static void Kill(PlayState* play, Player* player, Sprout* sprout, Actor* actor, s32 isBite) {
    NpcData* data = GetNpcData(actor);
    f32 chance = Rand_ZeroOne();
    Vec3f pos;

    if (!Reactions_TakeOver(play, actor, NULL)) {
        sprout->skipped = actor;
        return;
    }
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(&actor->world.pos, &sprout->pos);
    if (!CanBeKilled()) {
        Reactions_Panic(play, actor);
        sprout->skipped = actor;
        return;
    }
    // None of this is the player's fault.
    sIsKilling = true;
    Wanted_SetPaused(true);
    Reactions_GetChestPos(actor, &pos);
    if (!isBite && (chance < 0.3f)) {
        Reactions_Gib(play, player, actor);
    } else {
        if (Dismember_IsEnabled()) {
            data->severRequest = isBite ? ((chance < 0.6f) ? SEVER_HEAD : SEVER_ANY) : ((chance < 0.7f) ? SEVER_HALF : SEVER_ANY);
        }
        Reactions_DieAs(play, player, actor, isBite ? DEATH_FALL_BACK : DEATH_BLOWN_AWAY);
        if (!isBite) {
            actor->velocity.y = 8.0f;
            actor->speed = 9.0f;
        }
        if (data->canBleed) {
            Blood_SpawnHit(play, &pos);
            Splatter_Spray(&pos, 26, 9.0f, 9.0f, 9.0f);
            Splatter_Jet(&pos, sprout->yaw + (isBite ? 0 : (sprout->side * 0x3000)), 16, 13.0f, 6.0f, 9.0f);
        }
        Splatter_ChunksOf(actor, &pos, 5, 6.0f);
        Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
    }
    actor->world.rot.y = sprout->yaw + (s16)Rand_CenteredFloat(0x2000);
    Wanted_SetPaused(false);
    sIsKilling = false;
}

// Dogs are in the same category as monsters, but they're as easy to eat as anyone else.
static s32 IsMonster(Actor* actor) {
    return (actor->category == ACTORCAT_ENEMY) && !IsPerson(actor);
}

static s32 IsFriend(Actor* actor) {
    return Link_IsFriend(actor);
}

static s32 IsPrey(Actor* actor, Player* player) {
    if (IsFriend(actor)) {
        return true;
    }
    if (actor == &player->actor) {
        return (gSaveContext.save.saveInfo.playerData.health > 0) && !Vest_IsActive();
    }
    if (IsMonster(actor)) {
        return (actor->update != NULL) && (actor->draw != NULL) && (actor->flags & ACTOR_FLAG_ATTENTION_ENABLED) &&
               (actor->colChkInfo.health > 0);
    }
    return (actor->draw != NULL) && !(actor->scale.x < 0.0001f) && IsAttackable(actor, player) && Reactions_IsLiving(actor) &&
           (GetNpcData(actor)->state != NPC_STATE_EXECUTED) && !Sprout_IsHost(actor) && !IsSown(actor);
}

static void FindPrey(PlayState* play, Player* player, Sprout* sprout) {
    f32 best = SIGHT;
    s32 i;
    s32 category;

    sprout->target = NULL;
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            f32 dist = Math_Vec3f_DistXZ(&sprout->pos, &actor->world.pos);

            if (actor == &player->actor) {
                if (sprout->sated > 0) {
                    continue;
                }
                dist = (dist * 1.7f) + 160.0f; // He's the one who fed it. That counts for something, but not for much.
            }
            if ((dist >= best) || (actor == sprout->skipped) || (fabsf(actor->world.pos.y - sprout->pos.y) > SIGHT_UP) ||
                !IsPrey(actor, player)) {
                continue;
            }
            if (fabsf(actor->world.pos.y - sprout->pos.y) > 130.0f) {
                dist += 200.0f + fabsf(actor->world.pos.y - sprout->pos.y); // Has to be climbed to
                if (dist >= best) {
                    continue;
                }
            }
            if ((dist > 90.0f) && IsWallBetween(play, &sprout->pos, &actor->world.pos, 30.0f)) {
                dist = (dist * 2.2f) + 100.0f; // The long way around
                if (dist >= best) {
                    continue;
                }
            }
            best = dist;
            sprout->target = actor;
        }
    }
    for (i = 0; (i < LINK_PEERS) && (sprout->sated == 0); i++) {
        if (Link_GetFriend(i) == NULL) {
            continue;
        }
        Actor* other = &Link_GetFriend(i)->actor;
        f32 dist = (Math_Vec3f_DistXZ(&sprout->pos, &other->world.pos) * 1.7f) + 160.0f;

        if ((dist < best) && (other != sprout->skipped) && (fabsf(other->world.pos.y - sprout->pos.y) < 130.0f)) {
            best = dist;
            sprout->target = other;
        }
    }
}

static s32 CanGo(PlayState* play, Sprout* sprout, s16 yaw, f32 dist) {
    Vec3f to = sprout->pos;
    f32 floorY;

    to.x += Math_SinS(yaw) * dist;
    to.z += Math_CosS(yaw) * dist;
    if (IsWallBetween(play, &sprout->pos, &to, 26.0f)) {
        return false;
    }
    floorY = GetFloor(play, to.x, to.y + 60.0f, to.z);
    if ((sprout->target != NULL) && (sprout->target->world.pos.y < (sprout->pos.y - 90.0f)) &&
        (floorY > (sprout->target->world.pos.y - 60.0f))) {
        return floorY > (sprout->pos.y - 390.0f); // It just drops down on them.
    }
    return (floorY > (sprout->pos.y - 130.0f)) && (floorY > BGCHECK_Y_MIN);
}

static s16 ChooseWay(PlayState* play, Sprout* sprout, s16 yaw, f32 dist) {
    s32 i;

    if (sprout->detour > 0) {
        sprout->detour--;
        if (CanGo(play, sprout, sprout->detourYaw, 40.0f)) {
            return sprout->detourYaw;
        }
        sprout->detour = 0;
    }
    if (CanGo(play, sprout, yaw, MIN(dist, 70.0f))) {
        return yaw;
    }
    for (i = 1; i <= 7; i++) {
        s16 left = yaw + (sprout->side * i * 0x1000);
        s16 right = yaw - (sprout->side * i * 0x1000);

        if (CanGo(play, sprout, left, 70.0f)) {
            sprout->detour = 5 + i;
            return sprout->detourYaw = left;
        }
        if ((i < 4) && CanGo(play, sprout, right, 70.0f)) {
            sprout->side = -sprout->side;
            sprout->detour = 5 + i;
            return sprout->detourYaw = right;
        }
    }
    return yaw;
}

static void Move(PlayState* play, Sprout* sprout) {
    Vec3f prev = sprout->pos;
    Vec3f next = prev;
    CollisionPoly* poly;
    f32 floorY;
    s32 bgId;
    s32 i;

    next.x += Math_SinS(sprout->yaw) * sprout->speed;
    next.z += Math_CosS(sprout->yaw) * sprout->speed;
    for (i = 0; i < MAX_SPROUTS; i++) {
        f32 dist = Math_Vec3f_DistXZ(&sSprouts[i].pos, &next);

        if ((&sSprouts[i] != sprout) && IsAlive(&sSprouts[i]) && (dist < 60.0f)) {
            s16 yaw = (dist < 1.0f) ? (s16)(i * 0x5000) : Math_Vec3f_Yaw(&sSprouts[i].pos, &next);

            next.x += Math_SinS(yaw) * 2.0f;
            next.z += Math_CosS(yaw) * 2.0f;
        }
    }
    BgCheck_EntitySphVsWall3(&play->colCtx, &sprout->pos, &next, &prev, 22.0f, &poly, &bgId, NULL, 26.0f);
    floorY = GetFloor(play, sprout->pos.x, sprout->pos.y + 50.0f, sprout->pos.z);
    if ((floorY <= BGCHECK_Y_MIN) || (floorY < (prev.y - 400.0f))) {
        sprout->pos = prev;
        sprout->fall = 0.0f;
        return;
    }
    if (floorY >= (sprout->pos.y - 3.0f)) {
        Math_StepToF(&sprout->pos.y, floorY, MAX(14.0f, sprout->speed));
        sprout->fall = 0.0f;
    } else {
        sprout->fall = MAX(sprout->fall - 1.8f, -22.0f);
        sprout->pos.y = MAX(sprout->pos.y + sprout->fall, floorY);
    }
}

// Roots only move when the plant has moved on without them, two at a time.
static void UpdateFeet(PlayState* play, Sprout* sprout) {
    s32 isMoving[2] = { false, false };
    s32 hasLanded = false;
    f32 rate = CLAMP(0.36f + (sprout->speed * 0.008f), 0.42f, 0.5f);
    s32 i;

    for (i = 0; i < FEET; i++) {
        isMoving[((i == 1) || (i == 2)) ? 1 : 0] |= sprout->feet[i].step < 1.0f;
    }
    for (i = 0; i < FEET; i++) {
        Foot* foot = &sprout->feet[i];
        s32 pair = ((i == 1) || (i == 2)) ? 1 : 0;
        Vec3f home;
        f32 dist;

        GetHome(sprout, i, &home);
        if ((sprout->scale < 0.98f) || (sprout->hop > 1.0f) ||
            ((sprout->state == SPROUT_CLIMB) && (sprout->isJump || (sprout->tilt < 1.0f)))) { // Still coming out, or in the air
            home.y += sprout->hop * 1.15f;
            foot->pos = home;
            foot->step = 1.0f;
            continue;
        }
        if (foot->step >= 1.0f) {
            dist = Math_Vec3f_DistXYZ(&home, &foot->pos);
            if ((dist < (sprout->speed > 1.0f ? 13.0f : 7.0f)) || (isMoving[1 - pair] && (dist < 42.0f))) {
                continue;
            }
            isMoving[pair] = true;
            foot->step = 0.0f;
            foot->from = foot->pos;
        }
        // Lands a bit further ahead
        foot->to = home;
        // As far as the body still moves until then, and half of the time that it stands there
        dist = CLAMP(sprout->speed * (((1.0f - MIN(foot->step + rate, 1.0f)) / rate) + 1.0f), 0.0f, 48.0f);
        if (sprout->isOnWall) {
            foot->to.y += dist;
        } else {
            foot->to.x += Math_SinS(sprout->yaw) * dist;
            foot->to.z += Math_CosS(sprout->yaw) * dist;
            dist = GetFloor(play, foot->to.x, sprout->pos.y + 40.0f, foot->to.z);
            if (fabsf(dist - sprout->pos.y) < 40.0f) {
                foot->to.y = dist;
            }
        }
        foot->step = MIN(foot->step + rate, 1.0f);
        foot->pos.x = foot->from.x + ((foot->to.x - foot->from.x) * foot->step);
        foot->pos.y = foot->from.y + ((foot->to.y - foot->from.y) * foot->step);
        foot->pos.z = foot->from.z + ((foot->to.z - foot->from.z) * foot->step);
        dist = Math_SinS((s16)(foot->step * 0x7FFF)) * (13.0f + (sprout->speed * 0.25f));
        if (sprout->isOnWall) {
            foot->pos.x += sprout->wallNormal.x * dist;
            foot->pos.z += sprout->wallNormal.z * dist;
        } else {
            foot->pos.y += dist;
        }
        hasLanded |= foot->step >= 1.0f;
    }
    if (hasLanded) {
        Tap(sprout);
    }
}

// Whoever was in its claws dies from it, see Npc_Update.
static void LetGo(Sprout* sprout) {
    if (sprout->prey != NULL) {
        sprout->prey->scale = sprout->preyScale;
        sprout->prey = NULL;
    }
}

enum { HIT_DAMAGE, HIT_BLAST, HIT_FIRE };

// The other game decides what that does to one of theirs.
static void SendHit(Sprout* sprout, s32 kind, s32 damage) {
    u32 words[3];

    s32 place = sprout - &sSprouts[MAX_SPROUTS];

    words[0] = place % MAX_SPROUTS;
    words[1] = kind;
    words[2] = damage;
    Link_SendTo(place / MAX_SPROUTS, LINK_SPROUT_HIT, words, 3);
}

static void Damage(PlayState* play, Sprout* sprout, s32 damage, s32 isBlast) {
    Vec3f pos = sprout->actor.focus.pos;

    if (IsTheirs(sprout)) {
        if (IsAlive(sprout)) {
            SendHit(sprout, isBlast ? HIT_BLAST : HIT_DAMAGE, damage);
        }
        return;
    }

    if (!IsAlive(sprout) || (sprout->state == SPROUT_EMERGE)) {
        return;
    }
    sprout->health -= damage;
    sprout->flash = 4;
    Splatter_ChunksOf(&sprout->actor, &pos, 2, 5.0f);
    if (sprout->health > 0) {
        if (Rand_ZeroOne() < 0.6f) {
            Voice(sprout, GUN_SOUND_SNARL, 1.0f);
        }
        // Most of it only makes it angry.
        if (((sprout->state == SPROUT_HUNT) || (sprout->state == SPROUT_FEED)) && ((damage >= 6) || (Rand_ZeroOne() < 0.15f))) {
            StartState(sprout, SPROUT_HURT);
        }
        return;
    }
    Voice(sprout, GUN_SOUND_SHRIEK, 1.0f);
    LetGo(sprout);
    PlaySound(sprout, NA_SE_EN_MIZUBABA_DEAD, 2);
    PlaySound(sprout, NA_SE_EN_KAICHO_DEAD, 0);
    Splatter_Chunks(&pos, 10, 9.0f);
    Splatter_Spray(&pos, 24, 10.0f, 9.0f, 9.0f);
    if (sprout->actor.flags & ACTOR_FLAG_ATTENTION_ENABLED) {
        Player* player = GET_PLAYER(play);

        if (player->focusActor == &sprout->actor) {
            Player_ReleaseLockOn(player);
        }
    }
    sprout->actor.flags = 0;
    if (isBlast) {
        Splatter_Chunks(&pos, 16, 13.0f);
        Actor_PlaySfx(&sprout->actor, NA_SE_EN_CUTBODY);
        sprout->actor.update = NULL;
        sprout->state = SPROUT_NONE;
        return;
    }
    StartState(sprout, SPROUT_WILT);
}

static void UpdateHits(PlayState* play, Sprout* sprout) {
    ColliderCylinder* body = &sprout->body;

    DECR(sprout->hitWait);
    DECR(sprout->flash);
    if ((body->base.acFlags & AC_HIT) && (body->elem.acHitElem != NULL) && (sprout->hitWait == 0) &&
        !Sprout_IsSprout(body->base.ac)) {
        u32 dmgFlags = body->elem.acHitElem->atDmgInfo.dmgFlags;
        s32 damage = CLAMP(body->elem.acHitElem->atDmgInfo.damage, 1, 8);
        s32 isPlayers = (body->elem.acHit->atFlags & AT_TYPE_PLAYER) != 0;
        s32 isBlast;

        if (!isPlayers) {
            dmgFlags = 0; // Attacks of enemies count as every kind of damage at once, also as explosions and fire.
        }
        isBlast = (dmgFlags & (DMG_EXPLOSIVES | DMG_POWDER_KEG)) != 0;
        if (isBlast) {
            damage = 22;
        } else if (Vehicle_IsAttack(body->elem.acHit)) {
            damage = (s32)(fabsf(Vehicle_GetSpeed()) * 0.5f) + 1;
        } else if (dmgFlags & (DMG_GORON_PUNCH | DMG_GORON_POUND | DMG_GORON_SPIKES | DMG_LIGHT_ARROW)) {
            damage = 7;
        } else if (!isPlayers) {
            damage = 1; // A guard's spear is only a splinter.
        } else {
            damage += 1;
        }
        if (dmgFlags & DMG_FIRE_ARROW) {
            if (IsTheirs(sprout)) {
                SendHit(sprout, HIT_FIRE, 0);
            }
            sprout->burn = 110; // Plants burn well.
            Actor_PlaySfx(&sprout->actor, NA_SE_EV_FLAME_IGNITION);
        }
        sprout->hitWait = 8;
        Damage(play, sprout, damage, isBlast);
    }
    body->base.acFlags &= ~AC_HIT;
    if ((sprout->burn > 0) && !IsTheirs(sprout)) {
        sprout->burn--;
        Math_StepToF(&sprout->charred, 1.0f, 0.007f);
        if (((sprout->burn % 11) == 0) && IsAlive(sprout)) {
            Damage(play, sprout, 2, false);
        }
    }
}

s32 Sprout_Burn(Actor* actor) {
    s32 i;

    for (i = 0; i < ALL_SPROUTS; i++) {
        if (actor == &sSprouts[i].actor) {
            if (sSprouts[i].burn == 0) {
                Actor_PlaySfx(actor, NA_SE_EV_FLAME_IGNITION);
            }
            if (IsTheirs(&sSprouts[i]) && (sSprouts[i].burn < 90)) {
                SendHit(&sSprouts[i], HIT_FIRE, 0);
            }
            sSprouts[i].burn = 110;
            return true;
        }
    }
    return false;
}

// A bullet of the player. Returns false if this isn't one of these.
s32 Sprout_Shoot(PlayState* play, GunHit* hit) {
    Sprout* sprout;
    s32 i;

    for (i = 0; i < ALL_SPROUTS; i++) {
        sprout = &sSprouts[i];
        if (hit->actor != &sprout->actor) {
            continue;
        }
        Splatter_Jet(&hit->pos, Math_Atan2S(hit->dir.x, hit->dir.z), 3, 8.0f, 3.0f, 6.0f);
        sprout->flash = 3;
        sprout->bulletDamage += hit->damage * 0.4f;
        if (sprout->bulletDamage >= 1.0f) {
            s32 damage = (s32)sprout->bulletDamage;

            sprout->bulletDamage -= damage;
            Damage(play, sprout, damage, false);
        }
        return true;
    }
    return false;
}

// Picking people up

static Vec3f GetHeldPos(PlayState* play, Sprout* sprout) {
    Vec3f pos;

    if (sprout->drawnFrame + 2 >= play->gameplayFrames) {
        pos.x = (sprout->claws[0].x + sprout->claws[1].x) * 0.5f;
        pos.y = (sprout->claws[0].y + sprout->claws[1].y) * 0.5f;
        pos.z = (sprout->claws[0].z + sprout->claws[1].z) * 0.5f;
    } else {
        pos.x = sprout->pos.x + (Math_SinS(sprout->yaw) * 46.0f);
        pos.y = sprout->pos.y + 45.0f + (sprout->lift * 40.0f);
        pos.z = sprout->pos.z + (Math_CosS(sprout->yaw) * 46.0f);
    }
    return pos;
}

static s32 TryGrab(PlayState* play, Player* player, Sprout* sprout, Actor* target) {
    NpcData* data = GetNpcData(target);

    if (!CanBeKilled() || (target == &player->actor) || IsFriend(target) || IsMonster(target) || data->isFloating ||
        !Reactions_TakeOver(play, target, NULL) || (data->state == NPC_STATE_DYING)) {
        return false;
    }
    data->state = NPC_STATE_EXECUTED;
    DetachNpcFromPlayer(player, target);
    StartState(sprout, SPROUT_GRAB);
    sprout->prey = target;
    sprout->preyScale = target->scale;
    sprout->tear = 0.0f;
    sprout->snap = 0;
    if (data->dimHeight < 46) {
        sprout->grab = (Rand_ZeroOne() < 0.8f) ? GRAB_EAT : GRAB_SLAM;
    } else {
        f32 chance = Rand_ZeroOne();

        sprout->grab = !Dismember_IsEnabled() ? GRAB_SLAM : (chance < 0.4f) ? GRAB_LIMBS : (chance < 0.75f) ? GRAB_TEAR : GRAB_SLAM;
    }
    Reactions_Shout(target);
    Voice(sprout, GUN_SOUND_SNARL, 1.0f);
    return true;
}

static void Bleed(PlayState* play, Sprout* sprout, Actor* actor, Vec3f* pos, s32 count) {
    if (GetNpcData(actor)->canBleed) {
        Splatter_Spray(pos, count, 9.0f, 8.0f, 9.0f);
        Splatter_Jet(pos, sprout->yaw + (s16)Rand_CenteredFloat(0xC000), count / 2, 11.0f, 7.0f, 9.0f);
        Blood_SplashPlayer(play, pos, 130.0f, 2, 1.0f);
        sprout->drool = 90;
    }
    Splatter_ChunksOf(actor, pos, count / 5, 7.0f);
}

// None of this is the player's fault.
static void KillPrey(PlayState* play, Player* player, Sprout* sprout, Actor* actor, s32 deathType) {
    sIsKilling = true;
    Wanted_SetPaused(true);
    actor->yawTowardsPlayer = Math_Vec3f_Yaw(&actor->world.pos, &sprout->pos);
    if (deathType < 0) {
        Reactions_Gib(play, player, actor);
    } else {
        Reactions_DieAs(play, player, actor, deathType);
    }
    Wanted_SetPaused(false);
    sIsKilling = false;
}

static void Swallow(Sprout* sprout, Actor* actor) {
    NpcData* data = GetNpcData(actor);

    actor->scale = sprout->preyScale;
    data->severRequest = SEVER_NONE;
    data->isEaten = true;
    data->hasPool = true;
    actor->shape.shadowDraw = NULL;
    sprout->health = MIN(sprout->health + 10, SPROUT_HEALTH);
}

static void UpdateGrab(PlayState* play, Player* player, Sprout* sprout) {
    Actor* prey = sprout->prey;
    NpcData* data;
    s32 frame = sprout->frame;
    f32 shake = 0.0f;
    f32 lift = Ease((frame - 3) / 5.0f);
    s32 end = 24;
    Vec3f pos;

    if ((prey == NULL) || !IsInList(play, prey)) {
        sprout->prey = NULL;
        StartState(sprout, SPROUT_HUNT);
        return;
    }
    data = GetNpcData(prey);
    pos = GetHeldPos(play, sprout);
    Math_StepToF(&sprout->hold, 1.0f, 0.34f);
    Math_StepToF(&sprout->speed, (frame > 6) ? 3.5f : 0.0f, 3.0f);
    sprout->yaw += (s16)(Math_SinS(frame * 0x2300) * 0x500);
    sprout->open = 0.3f + (0.3f * Math_SinS(frame * 0x3800));
    Move(play, sprout);

    switch (sprout->grab) {
        case GRAB_TEAR:
            shake = 1.0f;
            sprout->tear = Ease((frame - 9) / 7.0f);
            if (frame == 16) {
                KillPrey(play, player, sprout, prey, DEATH_FALL_BACK);
                data->severRequest = SEVER_HALF;
                Bleed(play, sprout, prey, &pos, 40);
                Voice(sprout, GUN_SOUND_TEAR, 1.0f);
                Splatter_Pool(play, &prey->world.pos, 34.0f);
            } else if (frame == 19) {
                Scream(sprout);
            }
            end = 23;
            break;
        case GRAB_LIMBS:
            shake = 1.2f;
            if ((frame == 10) || (frame == 14)) {
                data->severRequest = SEVER_ARM;
                sprout->tear = 0.8f;
                Bleed(play, sprout, prey, &pos, 16);
                Voice(sprout, GUN_SOUND_TEAR, 0.9f);
                Reactions_Shout(prey);
            }
            Math_StepToF(&sprout->tear, 0.0f, 0.25f);
            sprout->lunge = Ease((frame - 15) / 3.0f) * 1.2f;
            if (frame >= 15) {
                sprout->open = (frame < 18) ? 1.0f : 0.0f;
            }
            if (frame == 18) {
                KillPrey(play, player, sprout, prey, DEATH_BLOWN_AWAY);
                data->severRequest = SEVER_HEAD;
                prey->velocity.y = 6.0f;
                prey->speed = 10.0f;
                Bleed(play, sprout, prey, &pos, 24);
                Voice(sprout, GUN_SOUND_CHOMP, 1.0f);
            }
            break;
        case GRAB_SLAM:
            // Up, down, up, down
            lift = (frame < 8) ? lift : (frame < 11) ? 1.0f - (1.6f * Ease((frame - 8) / 3.0f)) : (frame < 15) ? -0.6f + (1.8f * Ease((frame - 11) / 4.0f)) : 1.2f - (1.9f * Ease((frame - 15) / 3.0f));
            if (frame == 11) {
                Actor_PlaySfx(prey, NA_SE_EV_BOMB_DROP_WATER);
                Actor_PlaySfx(prey, NA_SE_PL_BODY_HIT);
                Actor_RequestQuakeAndRumble(&sprout->actor, play, 4, 6);
                Bleed(play, sprout, prey, &pos, 14);
                Reactions_CryHurt(prey);
            } else if (frame == 18) {
                Actor_RequestQuakeAndRumble(&sprout->actor, play, 6, 8);
                KillPrey(play, player, sprout, prey, -1);
                Bleed(play, sprout, prey, &pos, 30);
                Voice(sprout, GUN_SOUND_TEAR, 1.0f);
            }
            break;
        default:
            // Head first
            shake = 0.7f;
            sprout->open = (frame < 14) ? Ease((frame - 5) / 4.0f) : (0.35f + (0.35f * Math_SinS(frame * 0x4000)));
            if (frame == 14) {
                KillPrey(play, player, sprout, prey, DEATH_FALL_BACK);
                data->severRequest = SEVER_ANY;
                Bleed(play, sprout, prey, &sprout->mouth, 30);
                Voice(sprout, GUN_SOUND_CHOMP, 1.0f);
            } else if (frame == 17) {
                Bleed(play, sprout, prey, &sprout->mouth, 20);
                Swallow(sprout, prey);
                sprout->prey = NULL;
                Voice(sprout, GUN_SOUND_MUNCH, 1.0f);
                return;
            }
            break;
    }
    sprout->lift = lift;

    if (data->state != NPC_STATE_DYING) {
        Reactions_Animate(play, prey, 2.6f);
    }
    if ((data->state != NPC_STATE_DYING) || (sprout->grab == GRAB_EAT)) {
        f32 in = MIN(frame / 4.0f, 1.0f);
        f32 half = CLAMP(data->dimHeight, 20, 90) * 0.55f;

        prey->shape.rot.y = Math_Vec3f_Yaw(&prey->world.pos, &sprout->pos);
        prey->shape.rot.x = (s16)(Math_SinS(frame * 0x5300) * 0xA00 * shake);
        prey->shape.rot.z = (s16)(Math_SinS(frame * 0x6D00) * 0xC00 * shake);
        if ((sprout->grab == GRAB_EAT) && (frame > 7)) {
            // Turned upside down, above the open mouth
            f32 over = Ease((frame - 7) / 5.0f);
            f32 down = Ease((frame - 11) / 6.0f);
            Vec3f mouth = (sprout->drawnFrame + 2 >= play->gameplayFrames) ? sprout->mouth : sprout->actor.focus.pos;

            mouth.y += (half * 2.6f * (1.0f - down)) + 6.0f;
            pos.x += (mouth.x - pos.x) * over;
            pos.y += ((mouth.y - pos.y) * over) - half + (half * 2.0f * over);
            pos.z += (mouth.z - pos.z) * over;
            prey->shape.rot.x += (s16)(over * 0x7FFF);
            prey->scale.x = sprout->preyScale.x * (1.0f - (0.35f * down));
            prey->scale.y = sprout->preyScale.y * (1.0f - (0.35f * down));
            prey->scale.z = sprout->preyScale.z * (1.0f - (0.35f * down));
        } else {
            pos.y -= half;
        }
        prey->world.pos.x += (pos.x - prey->world.pos.x) * in;
        prey->world.pos.y += (pos.y - prey->world.pos.y) * in;
        prey->world.pos.z += (pos.z - prey->world.pos.z) * in;
        prey->speed = 0.0f;
        prey->velocity.y = 0.0f;
    }
    if (frame >= end) {
        LetGo(sprout);
        sprout->isHungry = Rand_ZeroOne() < 0.6f;
        StartState(sprout, SPROUT_HUNT);
        sprout->think = 0;
    }
}

// Bodies

static void FindMeal(PlayState* play, Sprout* sprout) {
    f32 best = MEAL_RANGE;
    s32 category;

    sprout->meal = NULL;
    for (category = 0; category < ACTORCAT_MAX; category++) {
        Actor* actor;

        for (actor = play->actorCtx.actorLists[category].first; actor != NULL; actor = actor->next) {
            f32 dist = Math_Vec3f_DistXZ(&sprout->pos, &actor->world.pos);

            if ((dist < best) && (fabsf(actor->world.pos.y - sprout->pos.y) < 60.0f) && (actor != sprout->skipped) &&
                Feral_CanBeEaten(actor) && !IsSown(actor) && !IsWallBetween(play, &sprout->pos, &actor->world.pos, 30.0f)) {
                best = dist;
                sprout->meal = actor;
            }
        }
    }
}

static void Feed(PlayState* play, Player* player, Sprout* sprout) {
    Actor* meal = sprout->meal;
    s32 frame = sprout->frame;
    NpcData* data;
    Vec3f meat;

    Math_StepToF(&sprout->speed, 0.0f, 4.0f);
    Move(play, sprout);
    if ((meal == NULL) || !IsInList(play, meal) || !Feral_CanBeEaten(meal)) {
        sprout->meal = NULL;
        StartState(sprout, SPROUT_HUNT);
        return;
    }
    data = GetNpcData(meal);
    Feral_GetMeatPos(meal, &meat);
    Math_ScaledStepToS(&sprout->yaw, Math_Vec3f_Yaw(&sprout->pos, &meat), 0x1800);
    // Bites, shakes it like a dog, and tears.
    sprout->lunge = 1.25f + (0.4f * Math_SinS(frame * 0x2A00));
    sprout->open = 0.45f + (0.45f * Math_SinS(frame * 0x2A00));
    sprout->headYaw = (s16)(Math_SinS(frame * 0x4900) * 0x1C00);
    sprout->rollTo = (s16)(Math_SinS(frame * 0x3100) * 0x1A00);
    if ((frame % 6) == 3) {
        Voice(sprout, (frame % 12) == 3 ? GUN_SOUND_CHOMP : GUN_SOUND_MUNCH, 0.9f);
        data->bites++;
        data->twitch = 1.0f;
        Bleed(play, sprout, meal, &meat, 12);
        if (Dismember_IsEnabled() && (data->bomberDraw == NULL) && ((frame % 12) == 9)) {
            data->severRequest = SEVER_ANY;
        }
        sprout->health = MIN(sprout->health + 2, SPROUT_HEALTH);
    }
    if (frame >= (MEAL_BITES * 6)) {
        data->isEaten = true;
        meal->shape.shadowDraw = NULL;
        Bleed(play, sprout, meal, &meat, 26);
        Splatter_Pool(play, &meat, 46.0f);
        sprout->meal = NULL;
        sprout->isHungry = Rand_ZeroOne() < 0.5f;
        StartState(sprout, SPROUT_HUNT);
        sprout->think = 0;
        Scream(sprout);
    }
}

static void Strike(PlayState* play, Player* player, Sprout* sprout, s32 isBite) {
    Actor* target = sprout->target;
    Vec3f ahead = sprout->pos;
    s16 yaw;

    ahead.x += Math_SinS(sprout->yaw) * 36.0f;
    ahead.z += Math_CosS(sprout->yaw) * 36.0f;
    sprout->bite.dim.pos.x = (s16)ahead.x;
    sprout->bite.dim.pos.y = (s16)ahead.y;
    sprout->bite.dim.pos.z = (s16)ahead.z;
    CollisionCheck_SetAT(play, &play->colChkCtx, &sprout->bite.base);
    if (target == &player->actor) {
        // One hit at a time. There are others to eat, and nobody likes to be stuck in a corner.
        sprout->sated = 50 + (s16)(Rand_ZeroOne() * 60.0f);
    }
    if ((target != NULL) && IsFriend(target)) {
        yaw = Math_Vec3f_Yaw(&sprout->pos, &target->world.pos);
        sprout->sated = 50 + (s16)(Rand_ZeroOne() * 60.0f);
        if (!sprout->hasStruck && (Math_Vec3f_DistXZ(&sprout->pos, &target->world.pos) < (REACH + 16.0f))) {
            Link_HurtFriend(target, 8, 6, yaw);
        }
        sprout->hasStruck = true;
        return;
    }
    if (sprout->hasStruck || (target == NULL) || (target == &player->actor) || !IsPrey(target, player) ||
        IsMonster(target)) {
        return;
    }
    yaw = Math_Vec3f_Yaw(&sprout->pos, &target->world.pos) - sprout->yaw;
    if ((Math_Vec3f_DistXZ(&sprout->pos, &target->world.pos) < (REACH + 16.0f)) && (ABS_ALT(yaw) < 0x3000)) {
        sprout->hasStruck = true;
        Kill(play, player, sprout, target, isBite);
    }
}

// It changes its mind all the time.
static void ChangeMood(Sprout* sprout) {
    f32 chance = Rand_ZeroOne();

    if (chance < 0.45f) {
        sprout->mood = MOOD_DASH;
        sprout->moodTime = 10 + (s16)(Rand_ZeroOne() * 12.0f);
    } else if (chance < 0.68f) {
        sprout->mood = MOOD_ZIGZAG;
        sprout->moodTime = 10 + (s16)(Rand_ZeroOne() * 12.0f);
    } else if (chance < 0.82f) {
        // Freezes for a moment, and then it's right in front of you
        sprout->mood = MOOD_TWITCH;
        sprout->moodTime = 3 + (s16)(Rand_ZeroOne() * 5.0f);
        Voice(sprout, GUN_SOUND_CHITTER, 0.8f);
    } else {
        sprout->mood = MOOD_RUN;
        sprout->moodTime = 6 + (s16)(Rand_ZeroOne() * 12.0f);
    }
}

static void StartLeap(Sprout* sprout) {
    StartState(sprout, SPROUT_LEAP);
    sprout->hopSpeed = 12.0f;
    sprout->hop = 2.0f;
    Voice(sprout, GUN_SOUND_SHRIEK, 0.9f);
}

static void Leap(PlayState* play, Player* player, Sprout* sprout) {
    Actor* target = sprout->target;
    f32 dist = 0.0f;

    if ((target != NULL) && (!IsInList(play, target) || !IsPrey(target, player))) {
        target = sprout->target = NULL;
    }
    sprout->hopSpeed -= 2.2f;
    sprout->hop = MAX(sprout->hop + sprout->hopSpeed, 0.0f);
    sprout->open = 1.0f;
    if (target != NULL) {
        dist = Math_Vec3f_DistXZ(&sprout->pos, &target->world.pos);
        Math_ScaledStepToS(&sprout->yaw, Math_Vec3f_Yaw(&sprout->pos, &target->world.pos), 0x600);
    }
    sprout->speed = CLAMP((dist - 44.0f) / MAX(LEAP_FRAMES - sprout->frame, 1), 4.0f, 34.0f);
    Move(play, sprout);
    if (sprout->hop > 0.0f) {
        return;
    }
    Actor_RequestQuakeAndRumble(&sprout->actor, play, 3, 4);
    PlaySound(sprout, NA_SE_EN_MIZUBABA2_WALK - SFX_FLAG, 0);
    if ((target != NULL) && (dist < (REACH + 10.0f)) && (fabsf(target->world.pos.y - sprout->pos.y) < 60.0f) &&
        ((Rand_ZeroOne() < 0.5f) && TryGrab(play, player, sprout, target))) {
        return;
    }
    StartState(sprout, (dist < (REACH + 10.0f)) ? SPROUT_BITE : SPROUT_HUNT);
    sprout->frame = 2;
}

// Looks for a wall in this direction, and for a floor to stand on at the top of it.
static s32 FindClimb(PlayState* play, Sprout* sprout, s16 yaw, f32 reach, Vec3f* wall, Vec3f* n, Vec3f* top) {
    CollisionPoly* poly;
    Vec3f from = sprout->pos;
    Vec3f to;
    Vec3f hit;
    f32 length;
    f32 h;
    s32 bgId;

    from.y += 26.0f;
    to = from;
    to.x += Math_SinS(yaw) * reach;
    to.z += Math_CosS(yaw) * reach;
    if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &to, wall, &poly, true, false, false, true, &bgId) || (bgId != BGCHECK_SCENE)) {
        return false;
    }
    CollisionPoly_GetNormalF(poly, &n->x, &n->y, &n->z);
    length = sqrtf(SQ(n->x) + SQ(n->z));
    if (length < 0.8f) {
        return false;
    }
    n->x /= length;
    n->y = 0.0f;
    n->z /= length;

    // Room to go up in front of it?
    from.x = wall->x + (n->x * 24.0f);
    from.z = wall->z + (n->z * 24.0f);
    to = from;
    to.y = sprout->pos.y + CLIMB_HEIGHT;
    length = to.y;
    if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, false, true, true, true, &bgId)) {
        length = hit.y - 40.0f;
    }
    for (h = sprout->pos.y + 30.0f; h < length; h += 14.0f) {
        from.y = to.y = h;
        to.x = wall->x - (n->x * 52.0f);
        to.z = wall->z - (n->z * 52.0f);
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId)) {
            continue;
        }
        top->x = wall->x - (n->x * 32.0f);
        top->z = wall->z - (n->z * 32.0f);
        top->y = GetFloor(play, top->x, h + 4.0f, top->z);
        if (top->y > (h - 34.0f)) {
            return top->y > (sprout->pos.y + 14.0f);
        }
    }
    return false;
}

static void StartClimb(Sprout* sprout, Vec3f* wall, Vec3f* n, Vec3f* top) {
    StartState(sprout, SPROUT_CLIMB);
    sprout->climbFrom = sprout->pos;
    sprout->climbTo = *top;
    sprout->wallNormal = *n;
    sprout->yaw = Math_Atan2S(-n->x, -n->z);
    sprout->isJump = (top->y - sprout->pos.y) < JUMP_HEIGHT;
    sprout->lipFrame = 0;
    sprout->detour = 0;
    sprout->stuck = 0;
    sprout->snap = 0;
    sprout->fall = 0.0f;
    sprout->start = *wall; // Where it takes hold
    Voice(sprout, sprout->isJump ? GUN_SOUND_SNARL : GUN_SOUND_CHITTER, 1.0f);
}

// Over or up what is in the way, if that is a good way to get there
static s32 TryClimb(PlayState* play, Sprout* sprout, s16 yaw, f32 dist) {
    Vec3f wall;
    Vec3f n;
    Vec3f top;

    if ((sprout->climbWait > 0) || (dist < 30.0f) || !FindClimb(play, sprout, yaw, MIN(dist, 62.0f), &wall, &n, &top)) {
        return false;
    }
    if (((top.y - sprout->pos.y) > JUMP_HEIGHT) && (sprout->target != NULL) && (top.y > (sprout->target->world.pos.y + 190.0f))) {
        sprout->climbWait = 12; // Much higher than it has to be. Around it is better.
        return false;
    }
    StartClimb(sprout, &wall, &n, &top);
    return true;
}

// Any way out
static s32 TryClimbAround(PlayState* play, Sprout* sprout) {
    s16 yaw = (s16)(Rand_ZeroOne() * 65535.0f);
    s32 i;

    for (i = 0; i < 8; i++) {
        Vec3f wall;
        Vec3f n;
        Vec3f top;

        if (FindClimb(play, sprout, yaw + (i * 0x2000), 80.0f, &wall, &n, &top)) {
            StartClimb(sprout, &wall, &n, &top);
            return true;
        }
    }
    return false;
}

static void Climb(PlayState* play, Sprout* sprout) {
    Vec3f* from = &sprout->climbFrom;
    Vec3f* to = &sprout->climbTo;
    f32 part;

    sprout->open = 0.5f;
    if (sprout->isJump) {
        f32 frames = 7.0f + ((to->y - from->y) * 0.03f);

        part = MIN(sprout->frame / frames, 1.0f);
        // Straight up first, so it doesn't go through the edge
        sprout->pos.x = from->x + ((to->x - from->x) * part * part);
        sprout->pos.z = from->z + ((to->z - from->z) * part * part);
        sprout->pos.y = from->y + ((to->y - from->y) * MIN(part * 1.6f, 1.0f)) + (Math_SinS((s16)(part * 0x7FFF)) * 30.0f);
        sprout->tilt = Math_SinS((s16)(part * 0x7FFF)) * 0.3f;
        sprout->speed = 12.0f;
    } else if (sprout->frame <= MOUNT_FRAMES) {
        // Runs at the wall and grabs it
        part = Ease(sprout->frame / (f32)MOUNT_FRAMES);
        sprout->pos.x = from->x + ((sprout->start.x - from->x) * part);
        sprout->pos.y = from->y + (46.0f * part);
        sprout->pos.z = from->z + ((sprout->start.z - from->z) * part);
        sprout->tilt = part;
        sprout->speed = CLIMB_SPEED;
        sprout->isOnWall = sprout->frame == MOUNT_FRAMES;
        return;
    } else if (sprout->lipFrame == 0) {
        CollisionPoly* poly;
        Vec3f out = sprout->pos;
        Vec3f in = sprout->pos;
        Vec3f hit;
        s32 bgId;

        // In bursts, like everything it does
        sprout->speed = CLIMB_SPEED * (((sprout->frame % 11) < 8) ? 1.15f : 0.35f);
        sprout->pos.y = MIN(sprout->pos.y + sprout->speed, to->y - 16.0f);
        out.y = in.y = sprout->pos.y;
        out.x += sprout->wallNormal.x * 24.0f;
        out.z += sprout->wallNormal.z * 24.0f;
        in.x -= sprout->wallNormal.x * 24.0f;
        in.z -= sprout->wallNormal.z * 24.0f;
        if (BgCheck_EntityLineTest1(&play->colCtx, &out, &in, &hit, &poly, true, false, false, true, &bgId)) {
            sprout->pos.x = hit.x;
            sprout->pos.z = hit.z;
        }
        if (sprout->pos.y >= (to->y - 16.5f)) {
            sprout->lipFrame = 1;
            sprout->climbFrom = sprout->pos;
        }
        return;
    } else {
        // Over the edge
        part = MIN(sprout->lipFrame++ / (f32)LIP_FRAMES, 1.0f);
        sprout->pos.x = from->x + ((to->x - from->x) * part * part);
        sprout->pos.z = from->z + ((to->z - from->z) * part * part);
        sprout->pos.y = from->y + ((to->y - from->y) * part) + (Math_SinS((s16)(part * 0x7FFF)) * 14.0f);
        sprout->tilt = 1.0f - Ease(part);
        sprout->isOnWall = false;
    }
    if (part >= 1.0f) {
        sprout->pos = *to;
        sprout->tilt = 0.0f;
        sprout->isOnWall = false;
        sprout->climbWait = 8;
        PlaySound(sprout, NA_SE_EN_MIZUBABA2_WALK - SFX_FLAG, 0);
        StartState(sprout, SPROUT_HUNT);
        sprout->think = 0;
    }
}

static void Hunt(PlayState* play, Player* player, Sprout* sprout) {
    Actor* target;
    Vec3f prev = sprout->pos;
    f32 dist;
    f32 want;
    s16 yaw;

    if (--sprout->think <= 0) {
        sprout->think = 10;
        FindPrey(play, player, sprout);
        if (sprout->isHungry || (sprout->target == NULL) ||
            (Math_Vec3f_DistXZ(&sprout->pos, &sprout->target->world.pos) > 320.0f)) {
            FindMeal(play, sprout);
        } else {
            sprout->meal = NULL;
        }
        Reactions_Scare(play, player, &sprout->pos);
    }
    target = sprout->target;
    if ((target != NULL) && (!IsInList(play, target) || !IsPrey(target, player))) {
        target = sprout->target = NULL;
        sprout->think = 0;
    }
    if ((sprout->meal != NULL) && (!IsInList(play, sprout->meal) || !Feral_CanBeEaten(sprout->meal))) {
        sprout->meal = NULL;
    }
    if (--sprout->moodTime <= 0) {
        ChangeMood(sprout);
    }
    if ((sprout->meal != NULL) && ((target == NULL) || (Math_Vec3f_DistXZ(&sprout->pos, &target->world.pos) > REACH))) {
        // Nobody is close enough to be worth more than what lies there.
        Vec3f meat;

        Feral_GetMeatPos(sprout->meal, &meat);
        dist = Math_Vec3f_DistXZ(&sprout->pos, &meat);
        if (dist < 48.0f) {
            StartState(sprout, SPROUT_FEED);
            return;
        }
        target = NULL;
        if (TryClimb(play, sprout, Math_Vec3f_Yaw(&sprout->pos, &meat), dist)) {
            return;
        }
        yaw = ChooseWay(play, sprout, Math_Vec3f_Yaw(&sprout->pos, &meat), dist);
        want = WALK_SPEED;
    } else if (target == NULL) {
        // Nobody left here. Wanders around.
        if (sprout->detour == 0) {
            if ((Rand_ZeroOne() < 0.4f) && TryClimbAround(play, sprout)) {
                return;
            }
            sprout->detourYaw = sprout->yaw + (s16)Rand_CenteredFloat(0x6000);
            sprout->detour = 30;
        }
        yaw = ChooseWay(play, sprout, sprout->detourYaw, 70.0f);
        want = 9.0f;
        dist = SIGHT;
        if (sprout->skipped != NULL) {
            sprout->skipped = NULL;
        }
    } else {
        dist = Math_Vec3f_DistXZ(&sprout->pos, &target->world.pos);
        if (TryClimb(play, sprout, Math_Vec3f_Yaw(&sprout->pos, &target->world.pos), dist)) {
            return;
        }
        yaw = ChooseWay(play, sprout, Math_Vec3f_Yaw(&sprout->pos, &target->world.pos), dist);
        want = (dist > 46.0f) ? WALK_SPEED : 1.0f;
    }
    if (want > 3.0f) {
        if (sprout->mood == MOOD_DASH) {
            want *= DASH_SPEED / WALK_SPEED;
        } else if (sprout->mood == MOOD_TWITCH) {
            want = 0.0f;
            sprout->yaw += (s16)Rand_CenteredFloat(0x1400);
        } else if ((sprout->mood == MOOD_ZIGZAG) && (dist > 90.0f) && (sprout->detour == 0)) {
            yaw += (s16)(Math_SinS(sprout->moodTime * 0x2000) * 0x3000);
        }
    }
    Math_ScaledStepToS(&sprout->yaw, yaw, 0x2200);
    yaw -= sprout->yaw;
    if (ABS_ALT(yaw) > 0x3000) {
        want *= 0.35f;
    }
    if ((target != NULL) && (want > 3.0f)) {
        want = MIN(want, MAX(dist - 40.0f, 8.0f)); // Not past them
    }
    Math_StepToF(&sprout->speed, want, 7.0f);
    Move(play, sprout);

    if ((want > 3.0f) && (Math_Vec3f_DistXZ(&prev, &sprout->pos) < 1.0f)) {
        if ((++sprout->stuck == 10) && TryClimbAround(play, sprout)) {
            return;
        }
        if (sprout->stuck > 25) {
            sprout->stuck = 0;
            sprout->skipped = target; // Something easier first
            sprout->think = 0;
            sprout->detourYaw = sprout->yaw + 0x8000 + (s16)Rand_CenteredFloat(0x6000);
            sprout->detour = 20;
        }
    } else {
        sprout->stuck = 0;
    }
    if (target != NULL) {
        s16 diff = Math_Vec3f_Yaw(&sprout->pos, &target->world.pos) - sprout->yaw;

        Math_ScaledStepToS(&sprout->headYaw, CLAMP(diff, -0x3000, 0x3000), 0x1000);
        if ((dist > 120.0f) && (dist < 330.0f) && (ABS_ALT(diff) < 0xC00) && (Rand_ZeroOne() < 0.12f) &&
            (fabsf(target->world.pos.y - sprout->pos.y) < 30.0f) && CanGo(play, sprout, sprout->yaw, dist - 20.0f)) {
            StartLeap(sprout);
            return;
        }
        if (sprout->snap > 0) {
            // Bites a head off in passing, without even slowing down
            s32 t = SNAP_FRAMES - --sprout->snap;

            sprout->lunge = Math_SinS((s16)((t * 0x7FFF) / SNAP_FRAMES)) * 1.2f;
            sprout->open = (t < 4) ? 1.0f : 0.0f;
            if (t == 4) {
                Voice(sprout, GUN_SOUND_CHOMP, 1.0f);
                // It may have chosen someone else since it started.
                if ((dist < (REACH + 20.0f)) && (ABS_ALT(diff) < 0x3800) && (target != &player->actor) && !IsFriend(target) &&
                    !IsMonster(target)) {
                    Kill(play, player, sprout, target, true);
                    if (GetNpcData(target)->defeated) {
                        if (Dismember_IsEnabled()) {
                            GetNpcData(target)->severRequest = SEVER_HEAD;
                        }
                        sprout->drool = 90;
                        sprout->isHungry = Rand_ZeroOne() < 0.45f;
                    }
                    sprout->think = 0;
                }
            }
            return;
        }
        if ((dist < (REACH + 14.0f)) && (ABS_ALT(diff) < 0x2800) && (target != &player->actor) && !IsFriend(target) &&
            !IsMonster(target) && (fabsf(target->world.pos.y - sprout->pos.y) < 60.0f)) {
            f32 chance = Rand_ZeroOne();

            if (chance < 0.35f) {
                sprout->snap = SNAP_FRAMES;
                return;
            }
            if ((chance < 0.8f) && TryGrab(play, player, sprout, target)) {
                return;
            }
        }
        if ((dist < REACH) && (ABS_ALT(diff) < 0x2000) && (fabsf(target->world.pos.y - sprout->pos.y) < 60.0f)) {
            StartState(sprout, (Rand_ZeroOne() < 0.5f) ? SPROUT_BITE : SPROUT_SLASH);
            sprout->side = (Rand_ZeroOne() < 0.5f) ? -1 : 1;
            Voice(sprout, GUN_SOUND_SNARL, 1.0f);
        }
    }
}

static void Attack(PlayState* play, Player* player, Sprout* sprout) {
    s32 isBite = sprout->state == SPROUT_BITE;
    s32 frame = sprout->frame;
    f32 back = Ease(frame / (f32)(STRIKE_FRAME - 2));
    f32 out = Ease((frame - (STRIKE_FRAME - 2)) / 3.0f) * (1.0f - Ease((frame - 8) / 4.0f));

    if ((frame < STRIKE_FRAME) && (sprout->target != NULL) && IsPrey(sprout->target, player)) {
        Math_ScaledStepToS(&sprout->yaw, Math_Vec3f_Yaw(&sprout->pos, &sprout->target->world.pos), 0x1000);
    }
    Math_StepToF(&sprout->speed, ((frame >= (STRIKE_FRAME - 3)) && (frame <= (STRIKE_FRAME + 1))) ? 13.0f : 0.0f, 6.0f);
    if (isBite) {
        sprout->lunge = out - (0.5f * back * (1.0f - out));
        sprout->open = (frame < STRIKE_FRAME) ? back : 0.0f;
    } else {
        sprout->slash = (frame < STRIKE_FRAME - 2) ? -back : ((out * 2.0f) - 1.0f + Ease((frame - 8) / 4.0f));
    }
    if (frame == (STRIKE_FRAME - 1)) {
        if (isBite) {
            Voice(sprout, GUN_SOUND_CHOMP, 1.0f);
        } else {
            PlaySound(sprout, NA_SE_IT_SWORD_SWING_HARD, 2);
        }
    }
    if ((frame >= STRIKE_FRAME) && (frame <= (STRIKE_FRAME + 2))) {
        Strike(play, player, sprout, isBite);
    }
    Move(play, sprout);
    if (sprout->bite.base.atFlags & AT_BOUNCED) {
        StartState(sprout, SPROUT_HURT); // Off the shield
        sprout->frame = -8;
    } else if (frame >= STRIKE_END) {
        // Often it wants to eat what it caught.
        sprout->isHungry |= sprout->hasStruck && (Rand_ZeroOne() < 0.65f);
        StartState(sprout, SPROUT_HUNT);
        sprout->think = 0;
    }
    sprout->bite.base.atFlags &= ~(AT_BOUNCED | AT_HIT);
}

static void SetColliders(PlayState* play, Sprout* sprout) {
    sprout->body.dim.pos.x = (s16)sprout->pos.x;
    sprout->body.dim.pos.y = (s16)sprout->pos.y;
    sprout->body.dim.pos.z = (s16)sprout->pos.z;
    CollisionCheck_SetAC(play, &play->colChkCtx, &sprout->body.base);
    CollisionCheck_SetOC(play, &play->colChkCtx, &sprout->body.base);
}

static void UpdateSprout(PlayState* play, Player* player, Sprout* sprout, s32 isPaused) {
    s32 frame;
    f32 rear = 0.0f;

    // They may have left.
    if ((sprout->target != NULL) && !IsInList(play, sprout->target)) {
        sprout->target = NULL;
    }
    if ((sprout->prey != NULL) && !IsInList(play, sprout->prey)) {
        sprout->prey = NULL;
    }
    UpdateHits(play, sprout);
    if (sprout->state == SPROUT_NONE) {
        return;
    }
    if (isPaused && (sprout->state != SPROUT_EMERGE) && (sprout->state != SPROUT_WILT)) {
        sprout->speed = 0.0f;
        SetActorPos(play, sprout);
        return;
    }
    frame = ++sprout->frame;
    if (sprout->state != SPROUT_GRAB) {
        LetGo(sprout);
        Math_StepToF(&sprout->hold, 0.0f, 0.2f);
        Math_StepToF(&sprout->lift, 0.0f, 0.2f);
        Math_StepToF(&sprout->tear, 0.0f, 0.2f);
    }
    if (sprout->state != SPROUT_CLIMB) {
        if (sprout->isOnWall) {
            // Lost its grip
            sprout->isOnWall = false;
            sprout->pos.x += sprout->wallNormal.x * 26.0f;
            sprout->pos.z += sprout->wallNormal.z * 26.0f;
        }
        Math_StepToF(&sprout->tilt, 0.0f, 0.2f);
        DECR(sprout->climbWait);
    }
    if (sprout->state != SPROUT_LEAP) {
        Math_StepToF(&sprout->hop, 0.0f, 12.0f);
    }
    // The head never keeps still.
    if (DECR(sprout->twitchWait) == 0) {
        sprout->twitchWait = 2 + (s16)(Rand_ZeroOne() * 9.0f);
        sprout->rollTo = (s16)Rand_CenteredFloat(0x3400);
    }
    DECR(sprout->sated);
    Math_ScaledStepToS(&sprout->roll, IsAlive(sprout) ? sprout->rollTo : 0, 0x900);
    if ((DECR(sprout->drool) > 0) && ((sprout->drool % 5) == 0) && (sprout->drawnFrame + 2 >= play->gameplayFrames)) {
        Blood_SpawnDroplets(play, &sprout->mouth, 1, 1.0f, 1.0f);
    }
    if (IsAlive(sprout) && (sprout->state != SPROUT_EMERGE) && (DECR(sprout->voiceWait) == 0)) {
        if (Rand_ZeroOne() < 0.2f) {
            Scream(sprout);
        } else {
            Mutter(sprout);
        }
    }
    if ((sprout->state != SPROUT_BITE) && (sprout->state != SPROUT_SLASH) && (sprout->snap == 0)) {
        Math_StepToF(&sprout->lunge, 0.0f, 0.15f);
        Math_StepToF(&sprout->slash, 0.0f, 0.15f);
        Math_StepToF(&sprout->open, 0.18f + (0.12f * Math_SinS(play->gameplayFrames * 0x500)), 0.12f);
    }

    switch (sprout->state) {
        case SPROUT_EMERGE: {
            f32 out = Ease(frame / (f32)EMERGE_FRAMES);
            f32 dist = 52.0f * out;
            Vec3f ahead = sprout->start;

            ahead.x += Math_SinS(sprout->yaw) * (dist + 22.0f);
            ahead.z += Math_CosS(sprout->yaw) * (dist + 22.0f);
            if ((frame <= EMERGE_FRAMES) && !IsWallBetween(play, &sprout->start, &ahead, 30.0f)) {
                sprout->pos.x = ahead.x - (Math_SinS(sprout->yaw) * 22.0f);
                sprout->pos.z = ahead.z - (Math_CosS(sprout->yaw) * 22.0f);
            }
            if (frame <= EMERGE_FRAMES) {
                f32 floorY = GetFloor(play, sprout->pos.x, sprout->start.y + 50.0f, sprout->pos.z);

                sprout->scale = 0.2f + (0.8f * out);
                floorY = (fabsf(floorY - sprout->start.y) < 60.0f) ? floorY : sprout->start.y;
                sprout->pos.y = floorY + (34.0f * (1.0f - out)) + (Math_SinS((s16)(out * 0x7FFF)) * 18.0f);
                if ((frame & 1) == 0) {
                    Splatter_Spray(&sprout->actor.focus.pos, 4, 6.0f, 6.0f, 8.0f);
                }
            } else {
                Move(play, sprout);
            }
            rear = 1.0f;
            Math_StepToF(&sprout->open, 1.0f, 0.12f);
            if (frame == (EMERGE_FRAMES + 4)) {
                Scream(sprout);
                Reactions_Scare(play, player, &sprout->pos);
            }
            if (frame >= ROAR_END) {
                sprout->scale = 1.0f;
                StartState(sprout, SPROUT_HUNT);
            }
            break;
        }
        case SPROUT_HUNT:
            Hunt(play, player, sprout);
            break;

        case SPROUT_BITE:
        case SPROUT_SLASH:
            Attack(play, player, sprout);
            break;

        case SPROUT_LEAP:
            Leap(play, player, sprout);
            rear = 0.6f;
            break;

        case SPROUT_CLIMB:
            Climb(play, sprout);
            break;

        case SPROUT_GRAB:
            if ((sprout->grab == GRAB_EAT) && (frame > 5)) {
                rear = 1.0f;
            }
            UpdateGrab(play, player, sprout);
            break;

        case SPROUT_FEED:
            Feed(play, player, sprout);
            break;

        case SPROUT_HURT:
            Math_StepToF(&sprout->speed, 0.0f, 2.0f);
            Move(play, sprout);
            rear = 0.5f;
            if (frame > 4) {
                StartState(sprout, SPROUT_HUNT);
            }
            break;

        case SPROUT_WILT:
            sprout->speed = 0.0f;
            Move(play, sprout);
            Math_StepToF(&sprout->sink, 1.0f, 0.045f);
            Math_StepToF(&sprout->open, 0.5f, 0.05f);
            if (frame == 20) {
                Actor_PlaySfx(&sprout->actor, NA_SE_EV_LOG_BOUND);
            }
            if (frame > (WILT_FRAMES - 40)) {
                sprout->scale = MAX((WILT_FRAMES - frame) / 40.0f, 0.02f);
            }
            if (frame >= WILT_FRAMES) {
                sprout->actor.update = NULL;
                sprout->state = SPROUT_NONE;
                return;
            }
            break;

        default:
            break;
    }
    if ((sprout->state != SPROUT_HUNT) && (sprout->state != SPROUT_FEED)) {
        Math_ScaledStepToS(&sprout->headYaw, 0, 0x500);
    }
    Math_StepToF(&sprout->rear, rear, 0.22f);
    UpdateFeet(play, sprout);
    SetActorPos(play, sprout);
    if (IsAlive(sprout) && (sprout->state != SPROUT_EMERGE)) {
        SetColliders(play, sprout);
    }
}

// One that lives in the other game. It can be hit here, but does nothing by itself.
static void UpdateTheirs(PlayState* play, Sprout* sprout) {
    UpdateHits(play, sprout);
    SetActorPos(play, sprout);
    if (IsAlive(sprout) && (sprout->state != SPROUT_EMERGE)) {
        SetColliders(play, sprout);
    }
}

void Sprout_Update(PlayState* play) {

    Player* player = GET_PLAYER(play);
    s32 isPaused;
    s32 i;

    if ((player == NULL) || (player->actor.init != NULL)) {
        return;
    }
    isPaused = !IsSafeToAttack(play, player) && !Sprout_IsFeeding();
    for (i = 0; i < MAX_HOSTS; i++) {
        if ((sHosts[i].state != HOST_NONE) && !(isPaused && (sHosts[i].state != HOST_WAITING))) {
            UpdateHost(play, player, &sHosts[i]);
        }
    }
    for (i = 0; i < MAX_SPROUTS; i++) {
        if (sSprouts[i].state != SPROUT_NONE) {
            UpdateSprout(play, player, &sSprouts[i], isPaused);
        }
    }
    for (i = MAX_SPROUTS; i < ALL_SPROUTS; i++) {
        if (sSprouts[i].state != SPROUT_NONE) {
            UpdateTheirs(play, &sSprouts[i]);
        }
    }
}

// Something for Z-targeting. Returns NULL if none of them can be seen.
Actor* Sprout_FindTarget(PlayState* play, Player* player, f32* distSq) {
    Actor* best = NULL;
    s32 i;

    for (i = 0; i < ALL_SPROUTS; i++) {
        Actor* actor = &sSprouts[i].actor;
        s16 diff;

        if (!IsAlive(&sSprouts[i]) || (sSprouts[i].state == SPROUT_EMERGE) || (actor == player->focusActor)) {
            continue;
        }
        diff = actor->yawTowardsPlayer - 0x8000 - player->actor.shape.rot.y;
        if (((player->focusActor == NULL) && (ABS_ALT(diff) > 0x2AAA)) || (actor->xyzDistToPlayerSq > SQ(700.0f)) ||
            ((best != NULL) && (actor->xyzDistToPlayerSq >= *distSq)) || !Attention_ActorOnScreen(play, actor) ||
            IsWallBetween(play, &player->actor.world.pos, &actor->world.pos, 40.0f)) {
            continue;
        }
        best = actor;
        *distSq = actor->xyzDistToPlayerSq;
    }
    return best;
}

// Drawing

static void DrawPart(GraphicsContext* gfxCtx, Gfx* part) {
    Matrix_Push();
    Vehicle_DrawModel(gfxCtx, part);
    Matrix_Pop();
}

// From one joint to the next
static void DrawBone(GraphicsContext* gfxCtx, Gfx* part, Vec3f* from, Vec3f* to) {
    f32 x = to->x - from->x;
    f32 y = to->y - from->y;
    f32 z = to->z - from->z;

    Matrix_Push();
    Matrix_Translate(from->x, from->y, from->z, MTXMODE_APPLY);
    Matrix_RotateYS(Math_Atan2S(x, z), MTXMODE_APPLY);
    Matrix_RotateXS(Math_Atan2S(-y, sqrtf(SQ(x) + SQ(z))), MTXMODE_APPLY);
    Vehicle_DrawModel(gfxCtx, part);
    Matrix_Pop();
}

static void DrawLeg(GraphicsContext* gfxCtx, Sprout* sprout, s32 index, f32 height, s16 pitch) {
    f32 sideX = (index & 1) ? 1.0f : -1.0f;
    f32 sideZ = (index & 2) ? 1.0f : -1.0f;
    f32 sin = Math_SinS(sprout->yaw);
    f32 cos = Math_CosS(sprout->yaw);
    f32 x = (sprout->feet[index].pos.x - sprout->pos.x) / sprout->scale;
    f32 z = (sprout->feet[index].pos.z - sprout->pos.z) / sprout->scale;
    f32 length;
    f32 along;
    f32 out;
    f32 dot;
    Vec3f hip;
    Vec3f foot;
    Vec3f knee;
    Vec3f dir;
    Vec3f bend;

    hip.x = sideX * 9.2f;
    hip.y = height - 0.4f - (sideZ * 6.6f * Math_SinS(pitch));
    hip.z = sideZ * 6.6f;
    foot.x = (x * cos) - (z * sin);
    foot.y = (sprout->feet[index].pos.y - sprout->pos.y - sprout->hop) / sprout->scale;
    foot.z = (x * sin) + (z * cos);
    if (sprout->tilt > 0.0f) {
        s16 tilt = (s16)(-0x4000 * sprout->tilt);
        f32 up = foot.y;

        foot.y = (up * Math_CosS(tilt)) + (foot.z * Math_SinS(tilt));
        foot.z = (foot.z * Math_CosS(tilt)) - (up * Math_SinS(tilt));
    }
    // Sprawls when it dies
    foot.x += sideX * 13.0f * sprout->sink;
    foot.z += sideZ * 9.0f * sprout->sink;

    dir.x = foot.x - hip.x;
    dir.y = foot.y - hip.y;
    dir.z = foot.z - hip.z;
    length = MAX(sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z)), 1.0f);
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    length = CLAMP(length, (SHIN - THIGH) + 1.0f, (THIGH + SHIN) - 0.3f);
    foot.x = hip.x + (dir.x * length);
    foot.y = hip.y + (dir.y * length);
    foot.z = hip.z + (dir.z * length);

    // The knee points up and out.
    bend.x = sideX * 0.35f;
    bend.y = 1.0f - (0.75f * sprout->sink);
    bend.z = sideZ * 0.2f;
    dot = (bend.x * dir.x) + (bend.y * dir.y) + (bend.z * dir.z);
    bend.x -= dir.x * dot;
    bend.y -= dir.y * dot;
    bend.z -= dir.z * dot;
    dot = MAX(sqrtf(SQ(bend.x) + SQ(bend.y) + SQ(bend.z)), 0.01f);
    along = (SQ(THIGH) + SQ(length) - SQ(SHIN)) / (2.0f * length);
    out = sqrtf(MAX(SQ(THIGH) - SQ(along), 0.0f)) / dot;
    knee.x = hip.x + (dir.x * along) + (bend.x * out);
    knee.y = hip.y + (dir.y * along) + (bend.y * out);
    knee.z = hip.z + (dir.z * along) + (bend.z * out);
    DrawBone(gfxCtx, thigh_sprout_dl, &hip, &knee);
    DrawBone(gfxCtx, shin_sprout_dl, &knee, &foot);
}

static void DrawArm(GraphicsContext* gfxCtx, Sprout* sprout, s32 side, u32 time) {
    f32 rear = sprout->rear;
    f32 slash = (side == sprout->side) ? sprout->slash : (sprout->slash * 0.25f);
    f32 raised = MAX(-slash, 0.0f);
    f32 swung = MAX(slash, 0.0f);
    f32 sway = Math_SinS((s16)(time * 0x4C0) + (side * 0x2000));
    f32 hold = Ease(sprout->hold);
    f32 yaw = side * (0.9f - (rear * 0.2f) + (raised * 0.5f) - (swung * 1.5f));
    f32 pitch = -0.7f - (rear * 0.7f) - (raised * 0.7f) + (swung * 0.55f) + (sway * 0.08f) + (sprout->sink * 0.9f);
    f32 bendYaw = side * (-0.35f + (raised * 0.3f) + (swung * 0.2f));
    Vec3f tip = { 0.0f, 0.0f, 0.0f };
    s32 i;

    // Around someone in front of it, and then apart again
    yaw += ((side * (0.8f + (sprout->tear * 0.55f))) - yaw) * hold;
    pitch += ((0.05f - (sprout->lift * 0.95f)) - pitch) * hold;
    bendYaw += ((side * (-0.46f + (sprout->tear * 0.12f))) - bendYaw) * hold;

    Matrix_Push();
    Matrix_Translate(side * 10.8f, 16.0f, 2.6f, MTXMODE_APPLY);
    Matrix_RotateXS(RAD(pitch * hold), MTXMODE_APPLY); // Both are level with each other while they hold someone.
    Matrix_RotateYS(RAD(yaw), MTXMODE_APPLY);
    Matrix_RotateXS(RAD(pitch * (1.0f - hold)), MTXMODE_APPLY);
    for (i = 0; i < 4; i++) {
        f32 bend;

        DrawPart(gfxCtx, (i < 3) ? arm_sprout_dl : claw_sprout_dl);
        if (i == 3) {
            tip.z = 6.0f;
            Matrix_MultVec3f(&tip, &sprout->claws[(side > 0) ? 1 : 0]);
        }
        Matrix_Translate(0.0f, 0.0f, 17.5f, MTXMODE_APPLY);
        Matrix_RotateYS(RAD(bendYaw), MTXMODE_APPLY);
        bend = 0.5f - (rear * 0.15f) - (raised * 0.25f) - (swung * 0.3f) - (sprout->sink * 0.45f) +
               (0.09f * Math_SinS((s16)(time * 0x700) + (i * 0x2800) + (side * 0x1800)));
        Matrix_RotateXS(RAD(bend * (1.0f - hold)), MTXMODE_APPLY);
    }
    Matrix_Pop();
}

static void DrawPlant(PlayState* play, Sprout* sprout) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    u32 time = play->gameplayFrames;
    f32 walk = CLAMP(sprout->speed / WALK_SPEED, 0.0f, 1.0f);
    f32 fast = CLAMP((sprout->speed - 12.0f) / (DASH_SPEED - 12.0f), 0.0f, 1.0f) * (1.0f - sprout->rear); // Low to the ground
    f32 rear = sprout->rear;
    f32 sink = Ease(sprout->sink);
    f32 lunge = sprout->lunge;
    f32 height = HIP_HEIGHT + (Math_SinS(time * 0x500) * 0.7f) + (Math_SinS(time * 0x5000) * 2.6f * walk) - (8.0f * fast) - (22.0f * sink);
    s16 pitch = RAD(0.12f - (rear * 0.3f) + (walk * 0.1f) + (fast * 0.42f) + (lunge * 0.28f) + (sink * 0.35f));
    Vec3f jaws = { 0.0f, 0.0f, 9.0f };
    s32 i;

    sprout->drawnFrame = play->gameplayFrames;
    Matrix_SetTranslateRotateYXZ(sprout->pos.x, sprout->pos.y + sprout->hop, sprout->pos.z, &sprout->actor.shape.rot);
    Matrix_Scale(sprout->scale, sprout->scale, sprout->scale, MTXMODE_APPLY);
    for (i = 0; i < FEET; i++) {
        DrawLeg(gfxCtx, sprout, i, height, pitch);
    }
    Matrix_Translate(0.0f, height, 0.0f, MTXMODE_APPLY);
    Matrix_RotateXS(pitch, MTXMODE_APPLY);
    Matrix_RotateZS((s16)(Math_SinS(time * 0x3400) * 0x480 * walk) + (s16)(0x900 * sink), MTXMODE_APPLY);
    DrawPart(gfxCtx, body_sprout_dl);
    DrawArm(gfxCtx, sprout, -1, time);
    DrawArm(gfxCtx, sprout, 1, time);
    for (i = -2; i <= 2; i++) {
        Matrix_Push();
        Matrix_Translate(0.0f, 21.5f - (ABS_ALT(i) * 1.4f), 1.0f, MTXMODE_APPLY);
        Matrix_RotateYS(0x8000 + RAD(i * 0.55f), MTXMODE_APPLY);
        Matrix_RotateXS(RAD(-0.95f + (ABS_ALT(i) * 0.12f) + (sink * 0.8f)) + (s16)(Math_SinS((s16)(time * 0x600) + (i * 0x1800)) * 0x280),
                        MTXMODE_APPLY);
        DrawPart(gfxCtx, leaf_sprout_dl);
        Matrix_Pop();
    }

    Matrix_Translate(0.0f, 26.2f, 4.2f, MTXMODE_APPLY);
    Matrix_RotateXS(RAD(-1.25f - (fast * 0.3f) + (rear * 0.1f) + (lunge * 0.55f) + (sink * 0.5f)), MTXMODE_APPLY);
    for (i = 0; i < 2; i++) {
        DrawPart(gfxCtx, neck_sprout_dl);
        Matrix_Translate(0.0f, 0.0f, 8.4f, MTXMODE_APPLY);
        Matrix_RotateYS(sprout->headYaw / 3, MTXMODE_APPLY);
        Matrix_RotateXS(RAD(0.55f - (rear * 0.2f) - (lunge * 0.12f) + (sink * 0.25f) + (0.05f * Math_SinS((s16)(time * 0x580) + (i * 0x2000)))),
                        MTXMODE_APPLY);
    }
    Matrix_Translate(0.0f, 0.0f, 4.0f, MTXMODE_APPLY);
    Matrix_RotateZS((s16)(Math_SinS(time * 0x3A0) * 0x500) + sprout->roll, MTXMODE_APPLY);
    Matrix_MultVec3f(&jaws, &sprout->mouth);
    DrawPart(gfxCtx, head_sprout_dl);
    if (sprout->state != SPROUT_WILT) {
        DrawPart(gfxCtx, glow_sprout_dl);
    }
    for (i = 0; i < 4; i++) {
        Matrix_Push();
        Matrix_RotateZS(0x2000 + (i * 0x4000), MTXMODE_APPLY);
        Matrix_Translate(0.0f, 4.4f, 1.2f, MTXMODE_APPLY);
        Matrix_RotateXS(-RAD(MAX(sprout->open, 0.0f) * 1.05f), MTXMODE_APPLY);
        Matrix_Translate(0.0f, -4.4f, 0.0f, MTXMODE_APPLY);
        DrawPart(gfxCtx, petal_sprout_dl);
        Matrix_Pop();
    }
}

static void DrawShadow(PlayState* play, Sprout* sprout) {
    CollisionPoly* poly = NULL;
    Vec3f from = sprout->pos;
    f32 floorY;
    MtxF mtx;

    from.y += 30.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    if (sprout->isOnWall || (floorY <= BGCHECK_Y_MIN) || (poly == NULL)) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    POLY_OPA_DISP = Gfx_SetupDL(POLY_OPA_DISP, SETUPDL_44);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, 150);
    func_800C0094(poly, sprout->pos.x, floorY, sprout->pos.z, &mtx);
    Matrix_Put(&mtx);
    Matrix_Scale(0.42f * sprout->scale, 1.0f, 0.42f * sprout->scale, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, gCircleShadowDL);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawFlames(PlayState* play, Sprout* sprout) {
    static Vec3f sFlames[8];
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sFlames); i++) {
        s16 yaw = sprout->yaw + (i * 0x2C00);

        sFlames[i].x = sprout->pos.x + (Math_SinS(yaw) * 13.0f * sprout->scale);
        sFlames[i].y = sprout->pos.y + ((14.0f + (i * 7.5f)) * (1.0f - (0.7f * sprout->sink)) * sprout->scale);
        sFlames[i].z = sprout->pos.z + (Math_CosS(yaw) * 13.0f * sprout->scale);
    }
    Actor_DrawDamageEffects(play, &sprout->actor, sFlames, ARRAY_COUNT(sFlames), 0.9f, 0.0f,
                            CLAMP(sprout->burn / 20.0f, 0.0f, 1.0f), ACTOR_DRAW_DMGEFF_FIRE);
}

static void DrawBean(PlayState* play, Host* host) {
    Player* player = GET_PLAYER(play);
    Vec3f from = player->bodyPartsPos[PLAYER_BODYPART_RIGHT_HAND];
    Vec3f to = host->actor->focus.pos;
    f32 k = CLAMP((host->frame - BEAN_THROWN) / (f32)(BEAN_EATEN - BEAN_THROWN), 0.0f, 1.0f);
    Vec3f pos;

    to.y -= 4.0f;
    pos.x = from.x + ((to.x - from.x) * k);
    pos.y = from.y + ((to.y - from.y) * k) + (Math_SinS((s16)(k * 0x7FFF)) * 12.0f) + 3.0f;
    pos.z = from.z + ((to.z - from.z) * k);
    Vehicle_SetupModels(play, &pos);
    Matrix_Translate(pos.x, pos.y, pos.z, MTXMODE_NEW);
    Matrix_RotateYS(host->frame * 0x900, MTXMODE_APPLY);
    Matrix_RotateXS(host->frame * 0xC00, MTXMODE_APPLY);
    Matrix_Scale(1.3f, 1.3f, 1.3f, MTXMODE_APPLY);
    DrawPart(play->state.gfxCtx, bean_sprout_dl);
}

// Something moves below the skin and pushes against it.
void Sprout_DrawBelly(PlayState* play, Actor* actor, const Vec3f* pos, const Swell* swell, f32 size) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* model = (Flesh_GetType(actor) == FLESH_WOOD) ? belly_wood_sprout_dl : belly_skin_sprout_dl;
    f32 radius = size * (0.25f + (0.75f * swell->grown));
    s32 i;

    Matrix_Push();
    Vehicle_SetupModels(play, (Vec3f*)pos);
    Matrix_Translate(pos->x, pos->y, pos->z, MTXMODE_NEW);
    Matrix_RotateYS(swell->yaw, MTXMODE_APPLY);
    Matrix_Scale(radius, radius, radius, MTXMODE_APPLY);
    Matrix_Push();
    Matrix_Translate(0.0f, 0.0f, 3.2f * swell->grown, MTXMODE_APPLY);
    Matrix_Scale(1.0f + (swell->side * 0.2f), 0.96f + swell->up, 1.0f + (0.08f * swell->force), MTXMODE_APPLY);
    DrawPart(gfxCtx, model);
    Matrix_Pop();
    for (i = 0; i < 2; i++) {
        s16 aside = (s16)(Math_SinS((s16)(swell->time * (0x0A80 + (i * 0x500))) + (i * 0x5000)) * 0x2600);
        s16 above = (s16)(Math_SinS((s16)(swell->time * (0x0E00 - (i * 0x480))) + (i * 0x3000)) * 0x1C00);

        Matrix_Push();
        Matrix_Translate(0.0f, 0.0f, 3.2f * swell->grown, MTXMODE_APPLY);
        Matrix_RotateYS(aside, MTXMODE_APPLY);
        Matrix_RotateXS(above, MTXMODE_APPLY);
        Matrix_Translate(0.0f, 0.0f, 5.0f + (3.2f * swell->force * (0.6f + (0.4f * Math_SinS(swell->time * 0x1900 + (i * 0x7000))))),
                         MTXMODE_APPLY);
        Matrix_Scale(0.5f, 0.42f, 0.5f, MTXMODE_APPLY);
        DrawPart(gfxCtx, model);
        Matrix_Pop();
    }
    OPEN_DISPS(gfxCtx);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(gfxCtx);
    Matrix_Pop();
}

// Broken ribs around the hole that one came out of
void Sprout_DrawRibs(PlayState* play, const Vec3f* pos, const Vec3f* dir, const Vec3f* up, f32 size) {
    MtxF mtx;
    Vec3f right;
    s32 i;

    Matrix_Push();
    right.x = (up->y * dir->z) - (up->z * dir->y);
    right.y = (up->z * dir->x) - (up->x * dir->z);
    right.z = (up->x * dir->y) - (up->y * dir->x);
    bzero(&mtx, sizeof(mtx));
    mtx.xx = right.x;
    mtx.yx = right.y;
    mtx.zx = right.z;
    mtx.xy = up->x;
    mtx.yy = up->y;
    mtx.zy = up->z;
    mtx.xz = dir->x;
    mtx.yz = dir->y;
    mtx.zz = dir->z;
    mtx.xw = pos->x;
    mtx.yw = pos->y;
    mtx.zw = pos->z;
    mtx.ww = 1.0f;
    Vehicle_SetupModels(play, (Vec3f*)pos);
    for (i = 0; i < 6; i++) {
        f32 side = (i & 1) ? 1.0f : -1.0f;

        Matrix_Put(&mtx);
        Matrix_Scale(size, size, size, MTXMODE_APPLY);
        Matrix_Translate(side * 4.6f, ((i >> 1) - 1) * 4.2f, -1.0f, MTXMODE_APPLY);
        Matrix_RotateZS((side < 0.0f) ? 0x8000 : 0, MTXMODE_APPLY);
        Matrix_RotateYS(0x700 + (i * 0x260), MTXMODE_APPLY);
        DrawPart(play->state.gfxCtx, rib_sprout_dl);
    }
    OPEN_DISPS(play->state.gfxCtx);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(play->state.gfxCtx);
    Matrix_Pop();
}

void Sprout_Draw(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    s32 isAnyone = (sFeed.host != NULL) && (sFeed.host->state == HOST_EATING);
    s32 i;

    for (i = 0; i < ALL_SPROUTS; i++) {
        isAnyone |= sSprouts[i].state != SPROUT_NONE;
    }
    if (!isAnyone) {
        return;
    }
    Matrix_Push();
    if ((sFeed.host != NULL) && (sFeed.host->state == HOST_EATING) && (sFeed.host->frame < BEAN_EATEN) &&
        (sFeed.host->actor->update != NULL)) {
        DrawBean(play, sFeed.host);
    }
    for (i = 0; i < ALL_SPROUTS; i++) {
        Sprout* sprout = &sSprouts[i];
        s32 isDark = (sprout->state == SPROUT_WILT);

        if ((sprout->state == SPROUT_NONE) || !Camera_CanSee(play, &sprout->actor.focus.pos, 90.0f, 6000.0f)) {
            continue;
        }
        DrawShadow(play, sprout);
        Vehicle_SetupModels(play, &sprout->actor.focus.pos);
        if ((sprout->flash > 0) || isDark || (sprout->charred > 0.0f)) {
            // The closer the end of the fog is to 1000, the stronger the colour.
            s32 end = (sprout->flash > 0) ? 1500
                      : isDark            ? MIN(4600 - (s32)(sprout->sink * 3000.0f), 4600 - (s32)(sprout->charred * 2900.0f))
                                          : 6200 - (s32)(sprout->charred * 4500.0f);

            OPEN_DISPS(gfxCtx);
            gDPPipeSync(POLY_OPA_DISP++);
            if (sprout->flash > 0) {
                gDPSetFogColor(POLY_OPA_DISP++, 200, 20, 20, 255);
            } else {
                gDPSetFogColor(POLY_OPA_DISP++, 30, 22, 10, 255);
            }
            gSPFogPosition(POLY_OPA_DISP++, 0, end);
            CLOSE_DISPS(gfxCtx);
        }
        DrawPlant(play, sprout);
        if ((sprout->flash > 0) || isDark || (sprout->charred > 0.0f)) {
            func_800AE5A0(play);
        }
        if (sprout->burn > 0) {
            DrawFlames(play, sprout);
        }
    }
    OPEN_DISPS(gfxCtx);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(gfxCtx);
    Matrix_Pop();
}

// ---- Playing together ----

typedef struct {
    u32 key;
    s16 frame;
    u8 state;
    Vec3f pos;
    Vec3f scale;
} SeenHost;

void Sprout_Describe(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_HOSTS; i++) {
        Host* host = &sHosts[i];

        if ((host->state == HOST_SWELLING) && (host->actor != NULL)) {
            static SeenHost sSeen;

            sSeen.key = Link_GetKey(host->actor);
            sSeen.frame = host->frame;
            sSeen.state = host->state;
            sSeen.pos = host->pos;
            sSeen.scale = host->scale;
            Link_AddShow(SHOW_HOST, i, &sSeen, sizeof(sSeen));
        }
    }
    for (i = 0; i < MAX_SPROUTS; i++) {
        if (sSprouts[i].state != SPROUT_NONE) {
            Link_AddShow(SHOW_SPROUT, i, &sSprouts[i], offsetof(Sprout, actor));
        }
    }
}

void Sprout_Unsee(void) {
    s32 i;

    for (i = FIRST_SPROUT; i < (FIRST_SPROUT + MAX_SPROUTS); i++) {
        sIsSeen[i] = false;
    }
    for (i = FIRST_HOST; i < (FIRST_HOST + MAX_HOSTS); i++) {
        sHosts[i].state = HOST_NONE;
    }
}

// Whatever wasn't in what was shown last is gone.
void Sprout_Settle(void) {
    s32 i;

    for (i = FIRST_SPROUT; i < (FIRST_SPROUT + MAX_SPROUTS); i++) {
        if (!sIsSeen[i] && (sSprouts[i].state != SPROUT_NONE)) {
            sSprouts[i].state = SPROUT_NONE;
            sSprouts[i].actor.flags = 0;
            sSprouts[i].actor.update = NULL;
        }
    }
}

void Sprout_See(PlayState* play, LinkShow kind, s32 index, u32* words, s32 size) {
    if (kind == SHOW_HOST) {
        static SeenHost sSeen;
        Host* host = &sHosts[FIRST_HOST + index];

        if ((index < MAX_HOSTS) && (size == ((s32)sizeof(SeenHost) / 4))) {
            Link_Copy(&sSeen, words, size);
            host->actor = Link_FindActor(play, sSeen.key);
            host->state = (host->actor != NULL) ? HOST_SWELLING : HOST_NONE;
            host->frame = sSeen.frame;
            host->pos = sSeen.pos;
            host->scale = sSeen.scale;
        }
    } else if ((index < MAX_SPROUTS) && (size == ((s32)offsetof(Sprout, actor) / 4)) && ((words[0] >> 24) <= SPROUT_WILT)) {
        Sprout* sprout = &sSprouts[FIRST_SPROUT + index];
        s32 isNew = sprout->state == SPROUT_NONE;
        s16 flash = sprout->flash;
        s16 hitWait = sprout->hitWait;
        u32 drawnFrame = sprout->drawnFrame;

        if (isNew) {
            bzero(sprout, sizeof(*sprout));
        }
        Link_Copy(sprout, words, size);
        sprout->target = sprout->skipped = sprout->prey = sprout->meal = NULL;
        sprout->flash = MAX(flash, sprout->flash);
        sprout->hitWait = hitWait;
        sprout->drawnFrame = drawnFrame;
        if (isNew) {
            InitActor(play, sprout);
        }
        if ((sprout->state == SPROUT_WILT) && (sprout->actor.flags != 0)) {
            Player* player = GET_PLAYER(play);

            if (player->focusActor == &sprout->actor) {
                Player_ReleaseLockOn(player);
            }
            sprout->actor.flags = 0;
        }
        sIsSeen[FIRST_SPROUT + index] = true;
        SetActorPos(play, sprout);
    }
}

void Sprout_OnHit(PlayState* play, u32* words) {
    Sprout* sprout;

    if ((words[0] >= MAX_SPROUTS) || (sSprouts[words[0]].state == SPROUT_NONE)) {
        return;
    }
    sprout = &sSprouts[words[0]];
    if (words[1] == HIT_FIRE) {
        sprout->burn = 110;
    } else {
        Damage(play, sprout, CLAMP((s32)words[2], 0, 30), words[1] == HIT_BLAST);
    }
}

void Sprout_OnSound(u32* words) {
    u32 kind = words[1] >> 16;

    if ((words[0] >= MAX_SPROUTS) || (sSprouts[FIRST_SPROUT + words[0]].state == SPROUT_NONE)) {
        return;
    }
    if (kind == 0) {
        if ((words[1] & 0xFFFF) < GUN_SOUND_MAX) {
            Voice(&sSprouts[FIRST_SPROUT + words[0]], words[1] & 0xFFFF, Link_Float(words[2]));
        }
    } else if (kind <= ARRAY_COUNT(sScreamPitch)) {
        PlaySound(&sSprouts[FIRST_SPROUT + words[0]], words[1] & 0xFFFF, kind - 1);
    }
}
