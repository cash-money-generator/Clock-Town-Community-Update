#include "attack_all_npcs.h"
#include "guns.h"

// Z-targeting for everyone who can be attacked. Many characters can't be targeted in the original game, or only from very
// close by, like the guards. The helicopters of the army aren't real actors, so the game would never find them by itself.

static PlayState* sPlay;
static Player* sPlayer;
static Actor** sResult;

// Called every frame for everyone who is present. dim is the space that they take up.
void Targeting_Enable(Actor* actor, NpcData* data, Cylinder16* dim) {
    f32 height = dim->yShift + (dim->height * 0.8f);
    f32 dy = actor->focus.pos.y - dim->pos.y;
    s32 range = (data->state == NPC_STATE_FIGHT) ? ATTENTION_RANGE_4 : ATTENTION_RANGE_3;

    // Without this he fades in as a ghost that nobody can touch.
    if ((actor->id == ACTOR_EN_YB) && !(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
        return;
    }
    if (!(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
        actor->flags |= ACTOR_FLAG_ATTENTION_ENABLED;
        if (actor->hintId == 0) {
            actor->hintId = TATL_HINT_ID_NONE;
        }
    }
    actor->flags &= ~ACTOR_FLAG_LOCK_ON_DISABLED;
    if (gAttentionRanges[actor->attentionRangeType].attentionRangeSq < gAttentionRanges[range].attentionRangeSq) {
        actor->attentionRangeType = range;
    }
    // Look at the character, and not at where they were before running away.
    if ((data->state != NPC_STATE_NORMAL) || (dy < -20.0f) || (dy > (dim->yShift + dim->height + 60.0f)) ||
        (Math_Vec3f_DistXZ(&actor->focus.pos, &actor->world.pos) > (dim->radius + 40.0f))) {
        actor->focus.pos.x = dim->pos.x;
        actor->focus.pos.y = dim->pos.y + height;
        actor->focus.pos.z = dim->pos.z;
    }
}

static s32 IsDangerous(Actor* actor) {
    return (actor->category == ACTORCAT_BOSS) || (actor->category == ACTORCAT_ENEMY) ||
           ((actor->category == ACTORCAT_NPC) && (GetNpcData(actor)->state == NPC_STATE_FIGHT));
}

RECOMP_HOOK("Attention_FindActor") void Targeting_BeforeFind(PlayState* play, ActorContext* actorCtx, Actor** attention,
                                                            Actor** cameraDrift, Player* player) {
    sPlay = play;
    sPlayer = player;
    sResult = attention;
}

// The game looks for the enemies first, and for other characters only if there are none. The army counts as enemies.
RECOMP_HOOK_RETURN("Attention_FindActor") void Targeting_AfterFind(void) {
    Actor* found = *sResult;
    Actor* target;
    f32 distSq = 0.0f;

    // With a gun in his hands the player aims by himself.
    if (Vehicle_IsDriving() || Guns_AreOut()) {
        *sResult = NULL;
        return;
    }
    target = Army_FindTarget(sPlay, sPlayer, &distSq);
    if ((target != NULL) && ((found == NULL) || !IsDangerous(found) || (distSq < found->xyzDistToPlayerSq))) {
        *sResult = target;
        found = target;
    }
    target = Sprout_FindTarget(sPlay, sPlayer, &distSq);
    if ((target != NULL) && ((found == NULL) || !IsDangerous(found) || (distSq < found->xyzDistToPlayerSq))) {
        *sResult = target;
    }
}
