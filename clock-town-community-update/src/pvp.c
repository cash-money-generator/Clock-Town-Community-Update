#include "gun_executions.h"
#include "link.h"
#include "guns.h"
#include "flames.h"
#include "brawl.h"

// Players who can hurt each other, if whoever hosts the game wants that. Whoever attacks decides what is hit, because
// that's what he sees. The other game only hears about it, and does the damage to its own player.

typedef enum { HIT_BULLET, HIT_BLADE, HIT_BLAST, HIT_BURN, HIT_CAR, HIT_LAUNCH, HIT_SLAM } PvpHit;

void Player_Action_21(Player* this, PlayState* play);

#define HEART 16
#define SLAM_TIME 45
#define SHIELD_ANGLE 0x3400

static ColliderCylinderInit sFriendInit = {
    {
        COL_MATERIAL_HIT3,
        AT_NONE,
        AC_ON | AC_TYPE_PLAYER,
        OC1_NONE,
        OC2_NONE,
        COLSHAPE_CYLINDER,
    },
    {
        ELEM_MATERIAL_UNK0,
        { 0x00000000, 0x00, 0x00 },
        { 0xF7CFFFFF, 0x00, 0x00 },
        ATELEM_NONE,
        ACELEM_ON | ACELEM_NO_DAMAGE,
        OCELEM_NONE,
    },
    { 14, 50, 0, { 0, 0, 0 } },
};

static const s16 sHeights[PLAYER_FORM_MAX] = { 124, 82, 80, 36, 50 };

static ColliderCylinder sBodies[LINK_PEERS];
static u8 sIsSet[LINK_PEERS];
static s16 sWait[LINK_PEERS];     // An explosion or a blade touches someone for several updates in a row.
static s16 sBurnWait[LINK_PEERS];

// After a kick down to the ground he bounces, and for that long he can be hit up again.
static s32 sSlamTime;
static s32 sBounces;

static s32 FindFriend(Actor* actor) {
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_GetFriend(i);

        if ((friend != NULL) && (actor == &friend->actor)) {
            return i;
        }
    }
    return -1;
}

static s32 CanHit(s32 peer) {
    return Link_IsPvp() && (Link_GetFriend(peer) != NULL) && !Vehicle_IsTogether(peer) &&
           !Vest_IsFriendBlownUp(peer) && !Vest_IsFriendDead(peer);
}

static void Send(s32 peer, PvpHit kind, f32 damage, s32 push, s16 yaw) {
    u32 words[2];

    words[0] = ((u32)kind << 16) | CLAMP((s32)(damage + 0.5f), 1, 5 * HEART);
    words[1] = LINK_PACK(push, yaw);
    Link_SendTo(peer, LINK_PVP, words, 2);
}

static void Bleed(PlayState* play, Vec3f* pos, s32 much) {
    Blood_SpawnHit(play, pos);
    Splatter_Spray(pos, much, 7.0f, 5.0f, 7.0f);
}

// ---- Attacking ----

// Everyone else gets something that attacks can hit, like the townspeople do.
void Pvp_AddColliders(PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 i;

    if (DECR(sSlamTime) == 0) {
        sBounces = 0;
    }
    for (i = 0; i < LINK_PEERS; i++) {
        Player* friend = Link_GetFriend(i);
        ColliderCylinder* body = &sBodies[i];

        sIsSet[i] = false;
        sWait[i] = MAX(sWait[i] - 1, 0);
        sBurnWait[i] = MAX(sBurnWait[i] - 1, 0);
        if ((player == NULL) || !CanHit(i) || !IsSafeToAttack(play, player)) {
            continue;
        }
        Collider_InitAndSetCylinder(play, body, &friend->actor, &sFriendInit);
        body->dim.pos.x = friend->actor.world.pos.x;
        body->dim.pos.y = friend->actor.world.pos.y;
        body->dim.pos.z = friend->actor.world.pos.z;
        if (friend->transformation < PLAYER_FORM_MAX) {
            body->dim.height = sHeights[friend->transformation];
        }
        if (friend->transformation == PLAYER_FORM_GORON) {
            body->dim.radius = 24;
        }
        if (sWait[i] > 0) {
            body->elem.acElemFlags |= ACELEM_NO_HITMARK;
        }
        sIsSet[i] = CollisionCheck_SetAC(play, &play->colChkCtx, &body->base) >= 0;
    }
}

// Swords, fists, arrows, bombs and vehicles
void Pvp_ProcessHits(PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 i;

    for (i = 0; i < LINK_PEERS; i++) {
        ColliderElement* elem = sIsSet[i] ? GetHitElement(&sBodies[i].base) : NULL;
        Actor* attacker;
        Vec3f pos;
        f32 damage;
        s16 yaw;

        sIsSet[i] = false;
        if ((elem == NULL) || !CanHit(i) || (sWait[i] > 0) || (elem->acHitElem->atDmgInfo.damage == 0)) {
            continue;
        }
        attacker = elem->acHit->actor;
        if (Sprout_IsSprout(attacker) || Army_IsBlast(play, attacker)) {
            continue; // They do that by themselves, also without this setting.
        }
        Math_Vec3s_ToVec3f(&pos, &elem->acDmgInfo.hitPos);
        damage = elem->acHitElem->atDmgInfo.damage;
        if (Vehicle_IsAttack(elem->acHit)) {
            Send(i, HIT_CAR, damage * 5.0f, CLAMP(4 + (s32)damage, 5, 11), Vehicle_GetMoveYaw());
            Bleed(play, &pos, 14);
            sWait[i] = 20;
            continue;
        }
        yaw = Math_Vec3f_Yaw((attacker != NULL) ? &attacker->world.pos : &player->actor.world.pos, &sBodies[i].base.actor->world.pos);
        if (elem->acHitElem->atDmgInfo.dmgFlags & DMG_EXPLOSIVES) {
            Send(i, HIT_BLAST, CLAMP(damage * 10.0f, 1.0f * HEART, 3.0f * HEART), 8, yaw);
            Bleed(play, &pos, 16);
            sWait[i] = 20;
        } else {
            s32 push = 4;
            s32 wait = 7;
            BrawlPvp blow = Brawl_GetPvp(player, elem->acHit, sBodies[i].base.actor, &damage, &push, &yaw, &wait);

            if (blow == BRAWL_NONE) {
                damage = MIN(damage * 8.0f, 2.5f * HEART);
            }
            Send(i, (blow == BRAWL_SMASH) ? HIT_CAR : (blow == BRAWL_LAUNCH) ? HIT_LAUNCH : (blow == BRAWL_SLAM) ? HIT_SLAM : HIT_BLADE,
                 damage, push, yaw);
            Bleed(play, &pos, 8);
            sWait[i] = wait;
        }
    }
}

// Returns whether it was a player that this hit.
s32 Pvp_Shoot(PlayState* play, GunHit* hit) {
    s32 peer = FindFriend(hit->actor);
    f32 damage = hit->isShotgun ? (hit->count * 3.0f) : hit->damage;

    if (peer < 0) {
        return false;
    }
    if (CanHit(peer)) {
        Send(peer, HIT_BULLET, damage * (hit->isHead ? 1.6f : 1.0f), (damage >= HEART) ? 6 : 0,
             Math_Atan2S_XY(hit->dir.z, hit->dir.x));
        Bleed(play, &hit->pos, (damage >= HEART) ? 14 : 6);
        if (damage < HEART) {
            Flinch_Hit(play, Link_GetFriend(peer), peer, Math_Atan2S_XY(hit->dir.z, hit->dir.x));
        }
    }
    return true;
}

// Another attack begins, so there is no need to wait until the last one is over.
void Pvp_HitAgain(Actor* actor) {
    s32 peer = FindFriend(actor);

    if (peer >= 0) {
        sWait[peer] = 0;
    }
}

s32 Pvp_Burn(Actor* actor) {
    s32 peer = FindFriend(actor);

    if (peer < 0) {
        return false;
    }
    if (CanHit(peer) && (sBurnWait[peer] == 0)) {
        Send(peer, HIT_BURN, 1, 0, 0);
        sBurnWait[peer] = 10;
    }
    return true;
}

// ---- Being attacked ----

// Falling over
RECOMP_HOOK("Player_Action_21") void Pvp_BeforeFall(Player* this, PlayState* play) {
    if ((this->actor.id != ACTOR_PLAYER) || (sBounces == 0) || !(this->actor.bgCheckFlags & BGCHECKFLAG_GROUND) ||
        (this->actor.velocity.y > 0.0f)) {
        return;
    }
    this->actor.velocity.y = (sBounces == 2) ? 8.0f : 4.0f;
    this->actor.bgCheckFlags &= ~(BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
    Actor_PlaySfx(&this->actor, NA_SE_PL_BODY_HIT);
    if (sBounces == 2) {
        Actor_SpawnFloorDustRing(play, &this->actor, &this->actor.world.pos, 30.0f, 10, 7.0f, 350, 60, true);
        Actor_RequestQuakeAndRumble(&this->actor, play, 6, 8);
    }
    sBounces--;
}

void Pvp_OnHit(PlayState* play, Player* player, u32* words) {
    PvpHit kind = words[0] >> 16;
    s32 damage = CLAMP((s32)(words[0] & 0xFFFF), 1, 5 * HEART);
    s32 push = CLAMP(LINK_HIGH(words[1]), 0, 12);
    s16 yaw = LINK_LOW(words[1]);
    s32 health = gSaveContext.save.saveInfo.playerData.health;
    s32 isInFront = ABS_ALT((s16)(yaw + 0x8000 - player->actor.shape.rot.y)) < SHIELD_ANGLE;
    s32 isAgain = false;

    if (!Link_IsPvp() || !IsSafeToAttack(play, player) || (health <= 0) || (player->stateFlags1 & PLAYER_STATE1_DEAD) ||
        Vest_IsActive()) {
        return;
    }
    if (kind == HIT_BURN) {
        Flames_BurnPlayer(player);
        return;
    }
    if (((kind == HIT_BULLET) || (kind == HIT_BLADE)) && (player->stateFlags1 & PLAYER_STATE1_400000) && isInFront) {
        Actor_PlaySfx(&player->actor, NA_SE_IT_SHIELD_BOUND);
        Rumble_Request(0.0f, 160, 8, 60);
        return;
    }
    if (kind != HIT_BULLET) {
        // Whoever is in the air already can be hit up again.
        if ((kind == HIT_LAUNCH) && (sSlamTime > 0)) {
            isAgain = true;
        } else if ((player->invincibilityTimer < 0) || ((player->invincibilityTimer > 0) && (((kind != HIT_LAUNCH) && (kind != HIT_CAR) && (kind != HIT_SLAM)) || (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND)))) {
            return;
        }
    } else if (player->invincibilityTimer < 0) {
        return; // The game protects him.
    }
    // Something else moves him right now, so there is no falling over.
    if (Vehicle_IsDriving() || Feral_IsActive() || Grab_IsActive() || Izuna_IsActive() || GunExec_IsActive() || Burrow_IsActive() ||
        ((kind == HIT_BULLET) && (push == 0) && (damage < health))) {
        Health_ChangeBy(play, -damage);
        Player_PlaySfx(player, NA_SE_PL_DAMAGE);
        Rumble_Request(0.0f, 180, 6, 80);
        if ((push > 0) && (kind != HIT_BLADE) && (damage < health) && Vehicle_KnockOff(yaw, push)) {
            return;
        }
        if (kind == HIT_BULLET) {
            Flinch_Hit(play, player, -1, yaw);
        }
        return;
    }
    player->invincibilityTimer = 0; // Or a bullet couldn't finish it
    if ((kind == HIT_BLADE) && (damage < health)) {
        func_800B8D10(play, NULL, push, yaw, 0.0f, 1, damage);
    } else {
        f32 up = (kind == HIT_SLAM) ? -14.0f : (kind != HIT_LAUNCH) ? 5.0f : (isAgain || (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) ? 12.0f : 6.0f;

        sSlamTime = (kind == HIT_SLAM) ? SLAM_TIME : 0;
        sBounces = (kind == HIT_SLAM) ? 2 : 0;

        func_800B8D50(play, NULL, MAX(push, 4), yaw, up, damage);
        Actor_RequestQuakeAndRumble(&player->actor, play, 6, 8);
    }
}
