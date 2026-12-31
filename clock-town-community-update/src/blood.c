#include "base.h"
#include "link.h"
#include "gore.h"
#include "recompconfig.h"

#define BLOOD_COOLDOWN_FRAMES 6

s32 Blood_IsEnabled(void) {
    return GET_SETTING(u32, "blood") == 0;
}

void Blood_SpawnDroplets(PlayState* play, Vec3f* pos, s32 count, f32 speedXZ, f32 speedY) {
    if (!Blood_IsEnabled()) {
        return;
    }

    Splatter_Spray(pos, 1 + (count / 2), speedXZ * 1.8f, speedY, 5.0f);
    Splatter_Fine(pos, count + 1, speedXZ, speedY);
}

// A burst of blood, with a red mist around it
void Blood_SpawnHit(PlayState* play, Vec3f* pos) {
    s32 i;

    if (!Blood_IsEnabled()) {
        return;
    }

    for (i = 0; i < 2; i++) {
        Gore_Mist(pos, 7.0f + (Rand_ZeroOne() * 5.0f), 3.0f, NULL);
    }
    Splatter_Fine(pos, 14, 6.0f, 7.0f);
    Blood_SpawnDroplets(play, pos, 6, 3.0f, 6.0f);
    // Fast drops reach the walls, slow ones the floor around the victim.
    Splatter_Spray(pos, 10, 14.0f, 7.0f, 7.0f);
    Splatter_Spray(pos, 8, 5.0f, 5.0f, 9.0f);
}

// Whoever stands close enough gets some of it too.
void Blood_SplashPlayer(PlayState* play, Vec3f* pos, f32 reach, s32 count, f32 size) {
    Player* player = GET_PLAYER(play);
    Vec3f center = player->actor.world.pos;

    center.y += 30.0f;
    if (Math_Vec3f_DistXYZ(&center, pos) < reach) {
        Bloody_Splash(pos, count, size);
    }
}

// NPCs are handled separately, because they only bleed when a hit counts.
static s32 CanBleed(Actor* actor) {
    if ((actor->category != ACTORCAT_PLAYER) && (actor->category != ACTORCAT_ENEMY) &&
        (actor->category != ACTORCAT_BOSS)) {
        return false;
    }

    switch (actor->id) {
        // Skeletons
        case ACTOR_EN_SKB:
        case ACTOR_EN_RAIL_SKB:
        case ACTOR_EN_BB:
        case ACTOR_EN_BBFALL:
        case ACTOR_EN_DEATH:
        case ACTOR_EN_KNIGHT:
        // Ghosts
        case ACTOR_EN_POH:
        case ACTOR_EN_PO_SISTERS:
        case ACTOR_EN_BIGPO:
        // Statues, armor, machines, ice, rock and jelly
        case ACTOR_EN_AM:
        case ACTOR_EN_FAMOS:
        case ACTOR_EN_EGOL:
        case ACTOR_EN_VM:
        case ACTOR_EN_IK:
        case ACTOR_EN_RAT:
        case ACTOR_BOSS_HAKUGIN:
        case ACTOR_EN_FZ:
        case ACTOR_EN_BAGUO:
        case ACTOR_EN_SLIME:
        case ACTOR_EN_BIGSLIME:
        case ACTOR_EN_MINISLIME:
        // Not creatures
        case ACTOR_BOSS_06:
        case ACTOR_EN_BUBBLE:
        case ACTOR_EN_TANRON2:
        case ACTOR_EN_TANRON5:
        case ACTOR_EN_WATER_EFFECT:
        case ACTOR_EN_WIZ_FIRE:
        case ACTOR_ITEM_B_HEART:
            return false;
        default:
            return true;
    }
}

void Blood_ProcessHits(PlayState* play, CollisionCheckContext* colChkCtx) {
    s32 i;

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        ColliderElement* elem;
        NpcData* data;
        Vec3f pos;

        // AC_HARD colliders are shields and armor.
        if ((col == NULL) || (col->actor == NULL) || (col->actor->update == NULL) || (col->acFlags & AC_HARD) ||
            Link_IsFriend(col->actor) || !CanBleed(col->actor)) {
            continue;
        }

        elem = GetHitElement(col);
        if ((elem == NULL) || (elem->acHitElem->atDmgInfo.damage == 0)) {
            continue;
        }

        data = GetNpcData(col->actor);
        if ((data == NULL) || (data->hasBled && ((play->gameplayFrames - data->lastBloodFrame) < BLOOD_COOLDOWN_FRAMES))) {
            continue;
        }
        data->hasBled = true;
        data->lastBloodFrame = play->gameplayFrames;

        Math_Vec3s_ToVec3f(&pos, &elem->acDmgInfo.hitPos);
        Blood_SpawnHit(play, &pos);
        if (col->actor->category != ACTORCAT_PLAYER) {
            Blood_SplashPlayer(play, &pos, 80.0f, 1, 0.8f);
        }
    }
}
