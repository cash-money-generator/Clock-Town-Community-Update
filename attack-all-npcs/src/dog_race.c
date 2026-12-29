#include "attack_all_npcs.h"
#include "stddef.h"

// The Doggy Racetrack, for when some of the dogs are dead.
//
// Before a race, the dogs walk around freely. The area is then loaded again for the race itself, with other actors that
// run. Dogs who died before the race don't take part in it.

// Only the parts of these that are needed here
typedef struct {
    Actor actor;
    u8 unk_144[0x144];
    s16 selectedDogIndex;
} DogAtTrack;

typedef struct {
    Actor actor;
    u8 unk_144[0xA4];
    s32 currentPoint;
    u8 unk_1EC[0xA4];
    s16 index;
    s16 selectedDogIndex;
    u8 unk_294[0x8];
    s16 raceStatus;
} DogInRace;

typedef struct {
    Actor actor;
    u8 unk_144[0x2FC];
    s16 forceRaceEndTimer;
} TrackOwner;

_Static_assert(offsetof(DogAtTrack, selectedDogIndex) == 0x288, "DogAtTrack");
_Static_assert(offsetof(DogInRace, currentPoint) == 0x1E8, "DogInRace");
_Static_assert(offsetof(DogInRace, index) == 0x290, "DogInRace");
_Static_assert(offsetof(DogInRace, raceStatus) == 0x29C, "DogInRace");
_Static_assert(offsetof(TrackOwner, forceRaceEndTimer) == 0x440, "TrackOwner");

#define RACEDOG_COUNT 14
#define DOG_GET_INDEX(actor) (((actor)->params & 0x3E0) >> 5)
#define STATUS_FINISHED 3
#define ALL_DOGS ((1 << RACEDOG_COUNT) - 1)
#define NOBODY (-2)              // Any dog but the one that's carried. -1 would mean that none of them is.
#define RACE_END_WAIT 500        // From EnAob01_Init
#define MAX_OVERTIME (20 * 90)

static u32 sRunners = ALL_DOGS; // One bit for each dog that was alive when it was last seen
static s32 sOvertime;

// The owner asks each dog in turn which one is being carried, and stops at the first one who says that none is. Dogs only
// keep track of that while they behave normally, so those who died or run away in panic would keep saying it forever.
static void CheckDogs(PlayState* play) {
    u32 runners = 0;
    s32 count = 0;
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_ENEMY].first; actor != NULL; actor = actor->next) {
        NpcData* data;

        if ((actor->id != ACTOR_EN_DG) || (actor->init != NULL)) {
            continue;
        }
        count++;
        data = GetNpcData(actor);
        if ((actor->update == NULL) || data->defeated || (data->state != NPC_STATE_NORMAL)) {
            ((DogAtTrack*)actor)->selectedDogIndex = NOBODY;
        }
        if ((actor->update != NULL) && !data->defeated && (DOG_GET_INDEX(actor) < RACEDOG_COUNT)) {
            runners |= 1 << DOG_GET_INDEX(actor);
        }
    }
    if (count > 0) {
        sRunners = runners;
        sOvertime = 0;
    }
}

// The race only ends when all of them have finished, so those who aren't there count as finished. No camera waits for them.
static void CheckRace(PlayState* play) {
    TrackOwner* owner = NULL;
    s32 isWaiting = false;
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        DogInRace* dog = (DogInRace*)actor;

        if ((actor->init != NULL) || (actor->update == NULL)) {
            continue;
        }
        if (actor->id == ACTOR_EN_AOB_01) {
            owner = (TrackOwner*)actor;
        }
        if (actor->id != ACTOR_EN_RACEDOG) {
            continue;
        }
        if (dog->index == dog->selectedDogIndex) {
            isWaiting = dog->raceStatus != STATUS_FINISHED;
        } else if (!(sRunners & (1 << dog->index)) && !GetNpcData(actor)->defeated) {
            GetNpcData(actor)->defeated = true;
            dog->raceStatus = STATUS_FINISHED;
            dog->currentPoint = -1;
            HideNpc(play, GET_PLAYER(play), actor);
        }
    }
    // The game gives up on the slowest dogs soon after ten have finished. With enough of them missing, that would be right
    // away, before the player's own dog is there.
    if ((owner != NULL) && isWaiting && (sRunners != ALL_DOGS) && (sOvertime < MAX_OVERTIME)) {
        if (owner->forceRaceEndTimer < RACE_END_WAIT) {
            sOvertime++;
        }
        owner->forceRaceEndTimer = RACE_END_WAIT;
    }
}

// Before anyone moves, so that a missing dog is never seen
void DogRace_PreUpdate(PlayState* play) {
    if ((play->sceneId != SCENE_F01_B) || (GET_PLAYER(play) == NULL)) {
        return;
    }
    CheckDogs(play);
    if (GET_EVENTINF_DOG_RACE_STATE == EVENTINF_DOG_RACE_STATE_STARTED) {
        CheckRace(play);
    }
}
