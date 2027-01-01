#include "base.h"
#include "guns.h"
#include "recompconfig.h"
#define Z_EN_DOOR_H // Includes files that only exist after extracting the game
typedef struct EnDoor EnDoor;
#include "z_en_hy_code.h"

// More people in Clock Town: the market crowd of Ocarina of Time. Their models are still on the cartridge of Majora's Mask,
// but nobody uses them there (or only one person does). They walk along the streets, stop now and then, look at the
// player and have something to say.
//
// They use the actor of an unused woman from the market, which only stands around, with a new behavior.

#define TOWN_ACTOR ACTOR_EN_CNE_01
#define TOWN_PARAMS 0x7E00 // No path of the area itself
#define TALK_TEXT_ID 0x10B9 // The one that the unused woman has. It doesn't exist, so nothing in the game reacts to it.
#define PLACE_TRIES 40
#define LOOK_AHEAD 36.0f
#define HIP_SHIFT 170.0f // How far their hips go to the side when they stand on one leg

typedef struct {
    s16 objectId;
    u8 isMan;
    u16 skeleton; // Offsets into the object
    u16 head;
    u16 eyes[3]; // Zero if they are part of the head
    f32 yOffset;
    f32 speed;
} Look;

typedef enum {
    LOOK_BROWN_HAIR,
    LOOK_ORANGE_HAIR,
    LOOK_BIG_HAIR,
    LOOK_BEARD,
    LOOK_BALDING,
    LOOK_CAP,
    LOOK_LONG_NOSE,
    LOOK_RED_BEARD,
} LookId;

static Look sLooks[] = {
    { OBJECT_CNE, false, 0xF0, 0x1300, { 0 }, 0.0f, 1.0f },
    { OBJECT_CNE, false, 0xF0, 0x2860, { 0 }, 0.0f, 1.1f },
    { OBJECT_BOB, false, 0xF0, 0x3B78, { 0x7C8, 0xFC8, 0x17C8 }, -229.0f, 0.9f },
    { OBJECT_AHG, true, 0x5998, 0x2FF0, { 0x480, 0x580, 0x680 }, 0.0f, 1.5f },
    { OBJECT_AHG, true, 0x5998, 0x5408, { 0 }, 0.0f, 1.5f },
    { OBJECT_AHG, true, 0x5998, 0x5628, { 0 }, 0.0f, 1.5f },
    { OBJECT_BOJ, true, 0xC240, 0xB3E8, { 0 }, 0.0f, 1.5f },
    { OBJECT_BOJ, true, 0xC240, 0xB660, { 0 }, 0.0f, 1.5f },
};

#define MAX_POSES 6

typedef struct {
    u16 animation; // 0 when there are no more
    u8 swing;      // Of the arms while walking, in percent
    u8 speed;      // In percent, or 0 for the normal one
} Pose;

// Most of these don't move at all, so they are only what the real movement is added to: see Townsfolk_OverrideLimb.
typedef struct {
    s16 objectId;
    Pose walk[MAX_POSES];
    Pose idle[MAX_POSES];
    Pose talk[MAX_POSES];
    Pose scared;
} Moves;

static Moves sMoves[] = {
    // Women: arms folded, hands together, at their sides. When they talk: waving their hands, whispering behind one of them
    { OBJECT_OS_ANIME,
      { { 0x17D8, 15 }, { 0x7D0, 15 }, { 0xB4, 100 }, { 0xB4, 100 } },
      { { 0x1D44, 0 }, { 0x7D0, 0 }, { 0x25E4, 0 }, { 0x170, 0 }, { 0xB4, 0 }, { 0x1EE0, 0 } },
      { { 0x718, 0 }, { 0x1458, 0, 60 }, { 0x1C9C, 0 }, { 0x228, 0 } },
      { 0x2C80, 0 } },
    // Men (0x1C38 is a dance): hands on their hips, at their sides, on their chest, looking at the moon with a hand over their eyes
    { OBJECT_BOJ,
      { { 0xFC1C, 25 } },
      { { 0x5D9C, 0 }, { 0x41C, 0 }, { 0x5D9C, 0 }, { 0x139C, 0 } },
      { { 0x5D9C, 0 }, { 0x139C, 0 } },
      { 0x0BDC, 0 } },
};

typedef enum {
    POSES_WALK,
    POSES_IDLE,
    POSES_TALK,
    POSES_SCARED,
} PoseGroup;

typedef struct {
    Vec3s* points;
    s16 count;
    u8 isLoop; // Or else back and forth
} Route;

typedef enum {
    ROUTE_S0,
    ROUTE_S1,
    ROUTE_S2,
    ROUTE_E0,
    ROUTE_E1,
    ROUTE_E2,
    ROUTE_N0,
    ROUTE_N1,
    ROUTE_W0,
    ROUTE_W1,
} RouteId;

static Vec3s sS0[] = {
    { -277, 0, 384 }, { -497, 0, 388 }, { -543, 0, 9 }, { -540, 0, -335 }, { -545, 0, -690 }, { -430, 0, -705 },
    { -282, 0, -692 }, { -288, 0, -29 }, { -82, 0, -29 }, { -80, 0, 388 },
};
static Vec3s sS1[] = {
    { 871, 100, -26 }, { 807, 100, 60 }, { 718, 100, 215 }, { 530, 49, 262 }, { 394, 12, 272 }, { 238, 0, 286 },
    { 105, 0, 324 }, { -49, 0, 385 }, { -236, 0, 463 }, { -440, 0, 440 }, { -535, 0, 251 }, { -670, 0, 96 }, { -711,
    33, 265 }, { -738, 98, 480 }, { -780, 100, 535 }, { -820, 100, 552 }, { -1000, 100, 555 },
};
static Vec3s sS2[] = {
    { 298, 100, -765 }, { 120, 100, -758 }, { -42, 100, -719 }, { -218, 0, -700 }, { -430, 0, -705 }, { -540, 0,
    -760 }, { -580, 53, -900 }, { -599, 100, -1010 }, { -729, 100, -1066 }, { -915, 100, -1073 }, { -1099, 150,
    -1084 }, { -1303, 200, -1112 }, { -1464, 200, -1180 },
};
static Vec3s sE0[] = {
    { 250, 100, -780 }, { 350, 100, -778 }, { 535, 100, -735 }, { 565, 100, -564 }, { 575, 100, -460 }, { 650, 100,
    -370 }, { 813, 100, -263 }, { 870, 100, -60 },
};
static Vec3s sE1[] = {
    { 1028, 200, -1500 }, { 976, 200, -1454 }, { 930, 200, -1390 }, { 890, 200, -1280 }, { 886, 169, -1165 }, { 886,
    132, -1030 }, { 895, 100, -911 }, { 930, 100, -797 }, { 1049, 100, -654 }, { 1161, 100, -500 }, { 1214, 100,
    -313 }, { 1235, 100, -140 },
};
static Vec3s sE2[] = {
    { 1640, 60, -740 }, { 1468, 60, -745 }, { 1384, 65, -745 }, { 1149, 100, -711 }, { 914, 100, -717 }, { 770, 100,
    -733 }, { 533, 100, -758 }, { 348, 100, -780 },
};
static Vec3s sN0[] = {
    { 455, 232, -2200 }, { 452, 232, -2048 }, { 365, 200, -1872 }, { 255, 193, -1832 }, { 137, 190, -1815 }, { -12,
    191, -1819 }, { -153, 197, -1885 }, { -349, 191, -2029 }, { -423, 190, -2225 }, { -423, 191, -2424 }, { -424,
    200, -2600 },
};
static Vec3s sN1[] = {
    { 137, 189, -1820 }, { -112, 192, -1793 }, { -263, 192, -1845 }, { -373, 192, -1808 }, { -528, 192, -1779 },
    { -651, 189, -1735 }, { -700, 189, -1811 }, { -708, 189, -1905 }, { -607, 189, -1959 }, { -478, 189, -1974 },
    { -349, 191, -2027 }, { -153, 197, -1885 },
};
static Vec3s sW0[] = {
    { -910, 0, -96 }, { -999, 0, -96 }, { -1049, 0, -141 }, { -1111, 0, -186 }, { -1180, 14, -180 }, { -1255, 14,
    -190 }, { -1348, 42, -222 }, { -1434, 66, -281 }, { -1579, 106, -376 }, { -1639, 105, -449 }, { -1690, 148,
    -549 }, { -1726, 168, -635 }, { -1774, 195, -746 }, { -1785, 200, -852 }, { -1781, 200, -955 }, { -1754, 200,
    -1050 }, { -1683, 200, -1225 }, { -1610, 200, -1330 },
};
static Vec3s sW1[] = {
    { -1124, 0, -110 }, { -1180, 14, -206 }, { -1449, 60, -271 }, { -1560, 102, -336 }, { -1620, 105, -392 },
    { -1661, 105, -435 }, { -1698, 142, -529 }, { -1754, 176, -659 }, { -1791, 195, -748 }, { -1894, 198, -921 },
    { -2034, 200, -1036 }, { -2200, 200, -1050 },
};

static Route sRoutes[] = {
    { sS0, ARRAY_COUNT(sS0), true },
    { sS1, ARRAY_COUNT(sS1), false },
    { sS2, ARRAY_COUNT(sS2), false },
    { sE0, ARRAY_COUNT(sE0), false },
    { sE1, ARRAY_COUNT(sE1), false },
    { sE2, ARRAY_COUNT(sE2), false },
    { sN0, ARRAY_COUNT(sN0), false },
    { sN1, ARRAY_COUNT(sN1), true },
    { sW0, ARRAY_COUNT(sW0), false },
    { sW1, ARRAY_COUNT(sW1), false },
};

typedef struct {
    s16 sceneId;
    u8 look;
    u8 route;
    u8 isOutAtNight;
    Color_RGB8 colors[2];
    char* lines[2];
} Townsperson;

// clang-format off
#define NAMED_PEOPLE 11
#define EXTRA_PER_AREA 15
#define PEOPLE (NAMED_PEOPLE + (4 * EXTRA_PER_AREA))

// The rest are put together in MakeCrowd.
static Townsperson sPeople[PEOPLE] = {
    // South
    { SCENE_CLOCKTOWER, LOOK_ORANGE_HAIR, ROUTE_S0, false, { { 110, 190, 120 }, { 80, 160, 95 } },
      { "Oh, hello! Isn't the carnival\ntower lovely?\nI could walk around it all day.",
        "It's getting taller every day.\nThe tower, I mean. The moon is\njust getting closer." } },
    { SCENE_CLOCKTOWER, LOOK_CAP, ROUTE_S1, true, { { 190, 90, 70 }, { 110, 80, 60 } },
      { "I'm not from around here.\nWhere I come from, the market\nhas a drawbridge.",
        "I came for the carnival.\nNobody told me about that thing\nup there!" } },
    { SCENE_CLOCKTOWER, LOOK_BIG_HAIR, ROUTE_S2, false, { { 255, 255, 255 }, { 255, 255, 255 } },
      { "Watch where you're going, dear!\nThis hairdo took me all morning.",
        "Do you know what a dress like this\ncosts? No running near me, please!" } },
    // East
    { SCENE_TOWN, LOOK_LONG_NOSE, ROUTE_E0, true, { { 90, 130, 200 }, { 90, 80, 70 } },
      { "Treasure chests, archery, honey\nand darling... All my rupees are\ngone and it's not even evening!",
        "One more game. Just one more.\nThen I'll go home." } },
    { SCENE_TOWN, LOOK_BROWN_HAIR, ROUTE_E1, false, { { 160, 180, 255 }, { 130, 150, 235 } },
      { "They say the inn is fully booked.\nWith that moon outside? Really?",
        "I had the strangest dream about a\nboy in green and a princess." } },
    { SCENE_TOWN, LOOK_BIG_HAIR, ROUTE_E2, false, { { 255, 255, 255 }, { 255, 255, 255 } },
      { "Have you seen my little dog?\nWhite, fluffy, bites everyone?",
        "Everybody stares at me today.\nIt must be the hair." } },
    // North
    { SCENE_BACKTOWN, LOOK_BROWN_HAIR, ROUTE_N0, false, { { 230, 130, 150 }, { 200, 105, 130 } },
      { "It's so quiet here in the park.\nYou can almost forget about\nthe moon.",
        "A grown man in green tights was\njust floating over there!" } },
    { SCENE_BACKTOWN, LOOK_BEARD, ROUTE_N1, true, { { 235, 235, 225 }, { 90, 110, 130 } },
      { "Hm? The beard? Seven years.\nIt feels like I just closed my\neyes and there it was.",
        "Walking keeps you young.\nThat's lap number forty." } },
    // West
    { SCENE_ICHIBA, LOOK_BALDING, ROUTE_W0, true, { { 120, 150, 90 }, { 100, 70, 50 } },
      { "The bank, the bomb shop, the\ntrading post... My wife's list\nnever ends.",
        "Bombs are cheaper back home.\nYou can just pull them out of\nthe ground there!" } },
    { SCENE_ICHIBA, LOOK_ORANGE_HAIR, ROUTE_W0, false, { { 190, 150, 220 }, { 165, 120, 200 } },
      { "I'm only looking.\nThat's what I told my purse, too.",
        "The Rosa Sisters practice around\nhere. I wish I could dance." } },
    { SCENE_ICHIBA, LOOK_RED_BEARD, ROUTE_W1, true, { { 185, 80, 60 }, { 70, 80, 120 } },
      { "I signed up at the Swordsman's\nSchool. First lesson: don't stand\nin front of the log.",
        "Nice sword, kid.\nYou'd better be careful with it." } },
};
// clang-format on

typedef struct {
    s16 sceneId;
    u8 firstRoute;
    u8 routeCount;
} Area;

static const Area sAreas[] = {
    { SCENE_CLOCKTOWER, ROUTE_S0, 3 },
    { SCENE_TOWN, ROUTE_E0, 3 },
    { SCENE_BACKTOWN, ROUTE_N0, 2 },
    { SCENE_ICHIBA, ROUTE_W0, 2 },
};

// Of a dress or a shirt, and what goes with it
static const Color_RGB8 sColors[][2] = {
    { { 200, 70, 70 }, { 160, 50, 55 } },    { { 80, 120, 190 }, { 60, 90, 150 } },   { { 225, 190, 90 }, { 180, 140, 60 } },
    { { 90, 150, 90 }, { 65, 110, 70 } },    { { 240, 235, 215 }, { 170, 150, 120 } }, { { 150, 95, 170 }, { 115, 70, 140 } },
    { { 225, 135, 70 }, { 170, 95, 50 } },   { { 95, 170, 175 }, { 65, 130, 140 } },  { { 130, 95, 70 }, { 95, 70, 50 } },
    { { 235, 160, 180 }, { 195, 120, 145 } }, { { 105, 105, 125 }, { 75, 75, 95 } },   { { 170, 200, 110 }, { 125, 150, 80 } },
    { { 70, 80, 130 }, { 50, 55, 95 } },
};

static char* const sCrowdLines[][2] = {
    { "Excuse me, coming through!", "Have you ever seen this many\npeople in one street?" },
    { "Fresh bread, fresh bread...\nOh, I'm not selling. I'm just\nhungry.", "Is it lunchtime yet?" },
    { "Which way was the bank again?", "I've passed that same door three\ntimes now." },
    { "I only came to buy a mask.\nThey were out of cows.", "A cow mask. Is that too much\nto ask?" },
    { "Mind your sword, please.\nThere are children here.", "Swinging that thing around...\nWhere are your parents?" },
    { "Lovely weather.\nApart from the big face.", "Don't look up. If you don't look\nup, it's a lovely day." },
    { "My feet hurt.", "New shoes. Never again." },
    { "I'm meeting someone here.\nThey're late. Two hours late.", "Maybe I had the wrong street." },
    { "Did you hear that? It sounded\nlike an engine.\nWhatever an engine is.", "Something red raced past me this\nmorning. It nearly took my hat!" },
    { "I dropped a green rupee around\nhere somewhere.", "Never mind. It was in my other\npocket." },
    { "The bombers ran off with my\nshopping list!", "Kids these days hide everywhere." },
    { "We always come for the carnival.\nEvery single year.", "It was less crowded last year.\nAnd the moon was smaller." },
    { "Shh! I'm hiding from my\nbrother-in-law.", "Is he gone?" },
    { "Nice hat. Very... pointy.", "Green suits you. Not everyone can\nwear green." },
    { "Three rupees for an apple!\nThree!", "I'll just grow my own." },
    { "They told me there'd be\nfireworks.", "I brought my own chair and\neverything." },
    { "I saw a man at night, over there.\nTall, with a hat.", "He didn't move. Then I blinked,\nand he was gone." },
};

static char* sScaredLines[] = {
    "Please don't hurt me!\nGuards! Guards!",
    "I didn't see anything!\nI wasn't even here!",
};

typedef enum {
    MOVE_WALK,
    MOVE_WAIT,
    MOVE_TALK,
    MOVE_CHAT, // With each other
} MoveState;

typedef struct {
    EnHy hy;
    u8 index;
    u8 state;
    u8 isWalking; // Which animation is playing
    u8 isTurning;
    u8 isLost; // Away from the route
    s8 direction;
    u8 line;
    s16 target;
    s16 wait;
    s16 stuck;
    Vec3f lastPos; // The game's own prevPos is already the current one when they walk.
    s16 talkTime;
    f32 sway;
    f32 step; // Both feet are 1
    f32 calm; // Whether they are doing all this, instead of running from the player
    f32 talking;
    u16 pose;
    u8 group;
    u8 lane; // How far to the right they walk
    f32 speed;
    u8 swing;
    s16 poseTime;
    s16 time;
    s16 glanceTime;
    s16 glanceX;
    s16 glanceY;
    f32 panic; // How much they move like someone in danger
    f32 pain;
    f32 shock;
    f32 shift; // Which leg they stand on, from -1 to 1
    u8 poseSpeed;
    u32 drawTime;
} TownsActor;

_Static_assert(sizeof(TownsActor) <= 0x61C, "Has to fit in the memory of the original actor");

static u8 sWasPlaced[PEOPLE];
static u8 sTries[PEOPLE];
static s32 sVisitTime;

// Always the same people, or else their bodies would turn into someone else
static u32 GetTrait(s32 index, s32 what, u32 count) {
    u32 value = ((index * 7919) + (what * 104729) + 12345) * 2654435761u;

    value ^= value >> 15;
    value *= 2246822519u;
    value ^= value >> 13;
    return value % count;
}

static void MakeCrowd(void) {
    s32 area;
    s32 i;

    if (sPeople[NAMED_PEOPLE].lines[0] != NULL) {
        return;
    }
    for (area = 0; area < ARRAY_COUNT(sAreas); area++) {
        for (i = 0; i < EXTRA_PER_AREA; i++) {
            s32 index = NAMED_PEOPLE + (area * EXTRA_PER_AREA) + i;
            Townsperson* person = &sPeople[index];
            // Neighbors never wear the same.
            const Color_RGB8* colors = sColors[((i * 5) + (area * 3)) % ARRAY_COUNT(sColors)];
            // Hers stands out too much for more than one of them.
            static const u8 sLookIds[] = { LOOK_BROWN_HAIR, LOOK_BEARD, LOOK_ORANGE_HAIR, LOOK_RED_BEARD, LOOK_BROWN_HAIR,
                                           LOOK_CAP, LOOK_ORANGE_HAIR, LOOK_LONG_NOSE, LOOK_BALDING };

            person->sceneId = sAreas[area].sceneId;
            person->look = sLookIds[(i + (area * 4)) % ARRAY_COUNT(sLookIds)];
            person->route = sAreas[area].firstRoute + (i % sAreas[area].routeCount);
            person->isOutAtNight = (i % 5) < 2;
            person->colors[0] = colors[0];
            person->colors[1] = colors[1];
            person->lines[0] = sCrowdLines[(i + (area * 4)) % ARRAY_COUNT(sCrowdLines)][0];
            person->lines[1] = sCrowdLines[(i + (area * 4)) % ARRAY_COUNT(sCrowdLines)][1];
        }
    }
}

// How many of those that the area has are there
static s32 IsInCrowd(s32 index) {
    static const u8 sCounts[] = { EXTRA_PER_AREA, 7, 0 };

    return (index < NAMED_PEOPLE) ||
           (((index - NAMED_PEOPLE) % EXTRA_PER_AREA) < sCounts[CLAMP(GET_SETTING(u32, "townsfolk_count"), 0, 2)]);
}

// Those who stop for a chat: the fourth and fifth of every six
static s32 GetPartner(s32 index) {
    s32 place = (index - NAMED_PEOPLE) % EXTRA_PER_AREA;

    if (index < NAMED_PEOPLE) {
        return -1;
    }
    return ((place % 6) == 3) ? (index + 1) : ((place % 6) == 4) ? (index - 1) : -1;
}

static s32 IsTownsfolkEnabled(void) {
    return GET_SETTING(u32, "townsfolk") == 0;
}

static Townsperson* GetPerson(Actor* actor) {
    return &sPeople[CLAMP(actor->params & 0xFF, 0, ARRAY_COUNT(sPeople) - 1)];
}

static s32 IsTownsActor(Actor* actor) {
    return (actor->id == TOWN_ACTOR) && ((actor->params & ~0xFF) == TOWN_PARAMS);
}

s32 Townsfolk_IsMan(Actor* actor) {
    return IsTownsActor(actor) && sLooks[GetPerson(actor)->look].isMan;
}

static u8* GetObject(PlayState* play, s16 objectId) {
    s32 slot = Object_GetSlot(&play->objectCtx, objectId);

    return ((slot > OBJECT_SLOT_NONE) && Object_IsLoaded(&play->objectCtx, slot)) ? play->objectCtx.slots[slot].segment : NULL;
}

static void SetPose(PlayState* play, TownsActor* this, s32 group, Pose* pose, f32 morphFrames) {
    s32 isMan = sLooks[sPeople[this->index].look].isMan;
    u8* object = GetObject(play, sMoves[isMan].objectId);
    uintptr_t savedSegment = gSegments[0x06];
    // Some of those of the men are at the end of a large object.
    AnimationHeader* animation =
        (AnimationHeader*)(0x06000000 | (pose->animation + ((isMan && (pose->animation >= 0x0BDC) &&
                                                             (pose->animation <= 0x1C38)) ? 0x10000 : 0)));

    if (object == NULL) {
        return;
    }
    this->group = group;
    this->swing = pose->swing;
    this->poseSpeed = (pose->speed != 0) ? pose->speed : 100;
    this->poseTime = 60 + (s32)(Rand_ZeroOne() * 110.0f);
    if ((this->pose == pose->animation) && (morphFrames != 0.0f)) {
        return;
    }
    this->pose = pose->animation;
    gSegments[0x06] = OS_K0_TO_PHYSICAL(object);
    Animation_Change(&this->hy.skelAnime, animation, 1.0f, 0.0f, Animation_GetLastFrame(&animation->common), ANIMMODE_LOOP_INTERP,
                     morphFrames);
    gSegments[0x06] = savedSegment;
}

static void ChoosePose(PlayState* play, TownsActor* this, s32 group, f32 morphFrames) {
    Moves* moves = &sMoves[sLooks[sPeople[this->index].look].isMan];
    Pose* poses = (group == POSES_WALK) ? moves->walk : (group == POSES_IDLE) ? moves->idle : moves->talk;
    s32 count = 0;

    if (group == POSES_SCARED) {
        SetPose(play, this, group, &moves->scared, morphFrames);
        return;
    }
    while ((count < MAX_POSES) && (poses[count].animation != 0)) {
        count++;
    }
    SetPose(play, this, group, &poses[CLAMP((s32)(Rand_ZeroOne() * count), 0, count - 1)], morphFrames);
}

static void Animate(PlayState* play, TownsActor* this) {
    u8* object = GetObject(play, sMoves[sLooks[sPeople[this->index].look].isMan].objectId);
    uintptr_t savedSegment = gSegments[0x06];

    if (object != NULL) {
        gSegments[0x06] = OS_K0_TO_PHYSICAL(object);
        SkelAnime_Update(&this->hy.skelAnime);
        gSegments[0x06] = savedSegment;
    }
}

// The mod is about to make them run or fall, which looks better from a walk than with their hands on their hips.
void Townsfolk_OnTakeOver(PlayState* play, Actor* actor) {
    TownsActor* this = (TownsActor*)actor;

    if (!IsTownsActor(actor)) {
        return;
    }
    // With their arms at their sides, see AddPanic
    SetPose(play, this, POSES_WALK, &sMoves[sLooks[sPeople[this->index].look].isMan].walk[sLooks[sPeople[this->index].look].isMan ? 0 : 2],
            0.0f);
    this->panic = this->pain = this->shock = 0.0f;
    this->isWalking = true;
    this->calm = 0.0f;
    this->hy.skelAnime.playSpeed = 1.0f;
    this->hy.actor.shape.yOffset = sLooks[sPeople[this->index].look].yOffset;
    this->state = MOVE_WALK;
    this->isLost = true;
    this->stuck = 0;
}

static s32 IsOnRoute(Route* route, s32 point) {
    return route->isLoop || ((point >= 0) && (point < route->count));
}

static void GetPoint(Route* route, s32 point, Vec3f* pos) {
    Math_Vec3s_ToVec3f(pos, &route->points[(point + route->count) % route->count]);
}

// The point before the target is always on the route too.
static void ChooseNextPoint(TownsActor* this) {
    Route* route = &sRoutes[sPeople[this->index].route];

    if (!IsOnRoute(route, this->target + this->direction)) {
        this->direction = -this->direction;
    }
    this->target += this->direction;
    if (route->isLoop) {
        this->target = (this->target + route->count) % route->count;
    }
}

static void TurnRound(TownsActor* this) {
    this->direction = -this->direction;
    ChooseNextPoint(this);
    this->stuck = 0;
}

// After having run away
static void ReturnToRoute(TownsActor* this) {
    Route* route = &sRoutes[sPeople[this->index].route];
    f32 minDist = 1000000.0f;
    s32 i;

    for (i = 0; i < route->count; i++) {
        Vec3f pos;
        f32 dist;

        GetPoint(route, i, &pos);
        dist = Math_Vec3f_DistXZ(&pos, &this->hy.actor.world.pos) + (fabsf(pos.y - this->hy.actor.world.pos.y) * 4.0f);
        if (dist < minDist) {
            minDist = dist;
            this->target = i;
        }
    }
    if (!IsOnRoute(route, this->target - this->direction)) {
        ChooseNextPoint(this);
    }
}

static void Wait(TownsActor* this, s32 frames) {
    this->state = MOVE_WAIT;
    this->wait = frames;
}

// Direction and length of a part of the route
static f32 GetSegment(Vec3f* from, Vec3f* to, f32* dirX, f32* dirZ) {
    f32 length = MAX(Math_Vec3f_DistXZ(from, to), 1.0f);

    *dirX = (to->x - from->x) / length;
    *dirZ = (to->z - from->z) / length;
    return length;
}

// They walk towards a point that stays a bit ahead of them on the route, which makes them take the corners in a curve.
// Everyone keeps to the right, so that people can pass each other. Returns whether they have reached the end.
static s32 FollowRoute(TownsActor* this, Vec3f* pos) {
    Route* route = &sRoutes[sPeople[this->index].route];
    Vec3f* actorPos = &this->hy.actor.world.pos;
    s32 next = this->target + this->direction;
    Vec3f from;
    Vec3f to;
    f32 dirX;
    f32 dirZ;
    f32 length;
    f32 along;
    f32 ahead;

    GetPoint(route, this->target - this->direction, &from);
    GetPoint(route, this->target, &to);
    length = GetSegment(&from, &to, &dirX, &dirZ);
    along = MAX(((actorPos->x - from.x) * dirX) + ((actorPos->z - from.z) * dirZ), 0.0f);
    ahead = along + LOOK_AHEAD;

    if (ahead <= length) {
        pos->x = from.x + (dirX * ahead);
        pos->z = from.z + (dirZ * ahead);
    } else if (IsOnRoute(route, next)) {
        Vec3f after;

        GetPoint(route, next, &after);
        GetSegment(&to, &after, &dirX, &dirZ);
        ahead -= length;
        pos->x = to.x + (dirX * ahead);
        pos->z = to.z + (dirZ * ahead);
        if ((along >= length) || ((((actorPos->x - to.x) * dirX) + ((actorPos->z - to.z) * dirZ)) > 0.0f)) {
            ChooseNextPoint(this);
            if (Rand_ZeroOne() < 0.1f) {
                Wait(this, 50 + (s32)(Rand_ZeroOne() * 120.0f));
            }
        }
    } else {
        pos->x = to.x;
        pos->z = to.z;
        if ((length - along) < 14.0f) {
            return true;
        }
    }
    pos->x -= dirZ * this->lane;
    pos->z += dirX * this->lane;
    pos->y = actorPos->y;
    return false;
}

static s32 IsInTheWay(Actor* actor, Actor* other, f32 dist) {
    s16 angle = Math_Vec3f_Yaw(&actor->world.pos, &other->world.pos) - actor->shape.rot.y;

    return (Math_Vec3f_DistXZ(&actor->world.pos, &other->world.pos) < dist) &&
           (fabsf(actor->world.pos.y - other->world.pos.y) < 50.0f) && (ABS_ALT(angle) < 0x2000);
}

// Behind someone slower, or face to face with someone
static f32 GetFreeSpeed(PlayState* play, TownsActor* this, f32 speed) {
    Actor* actor = &this->hy.actor;
    Actor* other;

    for (other = play->actorCtx.actorLists[ACTORCAT_NPC].first; other != NULL; other = other->next) {
        s16 turn = other->shape.rot.y - actor->shape.rot.y;

        if ((other == actor) || !IsTownsActor(other) || !IsInTheWay(actor, other, 58.0f)) {
            continue;
        }
        if (ABS_ALT(turn) < 0x3000) {
            speed = MIN(speed, MAX(other->speed * 0.85f, 0.45f));
        } else if (other->speed < 0.2f) {
            // Around them, on the side that is free
            s16 side = Math_Vec3f_Yaw(&actor->world.pos, &other->world.pos) - actor->shape.rot.y;

            actor->shape.rot.y += (side > 0) ? -0x240 : 0x240;
        }
    }
    return speed;
}

static void Walk(PlayState* play, TownsActor* this) {
    Actor* actor = &this->hy.actor;
    f32 speed = GetFreeSpeed(play, this, this->speed);
    Vec3f pos;
    s16 yaw;
    s16 turn;

    if (this->isLost) {
        this->isLost = false;
        ReturnToRoute(this);
    }
    if (FollowRoute(this, &pos)) {
        // The end of the street. Has a look around before going back.
        TurnRound(this);
        Wait(this, 40 + (s32)(Rand_ZeroOne() * 80.0f));
        return;
    }
    if (IsInTheWay(actor, &GET_PLAYER(play)->actor, 52.0f)) {
        Wait(this, 12);
        return;
    }

    yaw = Math_Vec3f_Yaw(&actor->world.pos, &pos);
    turn = yaw - actor->shape.rot.y;
    if (ABS_ALT(turn) > 0x3800) {
        this->isTurning = true;
    } else if (ABS_ALT(turn) < 0xC00) {
        this->isTurning = false;
    }
    if (this->isTurning) {
        // On the spot, with small steps
        Math_StepToF(&actor->speed, 0.0f, 0.2f);
        Math_SmoothStepToS(&actor->shape.rot.y, yaw, 6, 0x580, 0x80);
    } else {
        f32 curve = MIN(ABS_ALT(turn), 0x2000) / (f32)0x2000;

        Math_StepToF(&actor->speed, speed * (1.0f - (curve * 0.4f)), 0.12f);
        Math_SmoothStepToS(&actor->shape.rot.y, yaw, 6, 0x380, 0x10);
    }
    actor->world.rot.y = actor->shape.rot.y;

    // Something is standing here today.
    if ((actor->speed > (speed * 0.5f)) &&
        (Math_Vec3f_DistXZ(&actor->world.pos, &this->lastPos) < (actor->speed * 0.4f))) {
        this->stuck++;
        if (this->stuck > 40) {
            TurnRound(this);
        }
    } else if (this->stuck > 0) {
        this->stuck--;
    }
    this->lastPos = actor->world.pos;
}

// Replaces the text of the box that is about to open.
void Townsfolk_Say(PlayState* play, Actor* actor, char* text) {
    static u8 sHeader[] = { 0x00, 0x00, 0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    u8* buffer;
    s32 length = 0;
    s32 i;

    Message_StartTextbox(play, TALK_TEXT_ID, actor);
    buffer = (u8*)play->msgCtx.font.msgBuf.schar;
    for (i = 0; i < ARRAY_COUNT(sHeader); i++) {
        buffer[length++] = sHeader[i];
    }
    while ((*text != '\0') && (length < 400)) {
        buffer[length++] = (*text == '\n') ? 0x11 : *text;
        text++;
    }
    buffer[length++] = 0xBF; // The end
    play->msgCtx.msgLength = length;
    play->msgCtx.unk11F18 = 0;
    play->msgCtx.textBoxType = 0;
    play->msgCtx.textBoxPos = 0;
    play->msgCtx.unk11F0C = 0;
    play->msgCtx.textUnskippable = false;
    play->msgCtx.textColorAlpha = 0xFF;
}

static void StartTalking(PlayState* play, TownsActor* this) {
    this->state = MOVE_TALK;
    this->talkTime = 0;
    if (Wanted_IsEnabled() && (Wanted_GetStars() > 0)) {
        Townsfolk_Say(play, &this->hy.actor, sScaredLines[this->line]);
    } else {
        Townsfolk_Say(play, &this->hy.actor, sPeople[this->index].lines[this->line]);
    }
    this->line ^= 1;
}

// The feet move as fast as the ground.
static void UpdateAnimation(PlayState* play, TownsActor* this) {
    s32 isWalking = (this->state == MOVE_WALK) || (this->hy.actor.speed > 0.1f);
    f32 rate = this->hy.actor.speed / sLooks[sPeople[this->index].look].speed;
    s32 group;

    if (isWalking) {
        group = POSES_WALK;
    } else if ((this->state == MOVE_CHAT) && (((this->time + (this->index * 90)) % 180) < 90)) {
        group = POSES_TALK; // Taking turns
    } else if (this->state != MOVE_TALK) {
        group = POSES_IDLE;
    } else {
        group = (Wanted_IsEnabled() && (Wanted_GetStars() > 0)) ? POSES_SCARED : POSES_TALK;
    }
    this->isWalking = isWalking;
    if (this->group != group) {
        ChoosePose(play, this, group, -9.0f);
    } else if (!isWalking && (DECR(this->poseTime) == 0)) {
        ChoosePose(play, this, group, -14.0f);
    }
    this->time++;
    Math_StepToF(&this->calm, 1.0f, 0.05f);
    Math_StepToF(&this->talking, ((this->state == MOVE_TALK) || (group == POSES_TALK)) ? 1.0f : 0.0f, 0.1f);
    if (!isWalking) {
        rate = this->poseSpeed * 0.01f;
    } else if (this->isTurning && (this->state == MOVE_WALK)) {
        rate = MAX(rate, 0.6f);
    }
    this->hy.skelAnime.playSpeed = rate;
    this->step += rate / 20.0f;
    if (this->step >= 1.0f) {
        this->step -= 1.0f;
    }
    if (isWalking && sLooks[sPeople[this->index].look].isMan) {
        this->step = this->hy.skelAnime.curFrame / 20.0f; // Their legs do move.
    }
    Math_StepToF(&this->sway, isWalking ? rate : 0.0f, 0.1f);
    // Stands on one leg for a while, then on the other
    Math_SmoothStepToF(&this->shift, isWalking ? 0.0f : (((this->time + (this->index * 53)) % 260) < 130) ? 1.0f : -1.0f, 0.12f, 0.09f,
                       0.001f);
    Animate(play, this);
}

static void LookAround(PlayState* play, TownsActor* this) {
    static TrackOptionsSet sTrackOptions = {
        { 0xFA0, 4, 1, 3 },
        { 0x1770, 4, 1, 6 },
        { 0xFA0, 4, 1, 3 },
        { 0x1770, 4, 1, 6 },
    };
    Player* player = GET_PLAYER(play);
    EnHy* hy = &this->hy;
    s16 angle = hy->actor.yawTowardsPlayer - hy->actor.shape.rot.y;

    if ((hy->actor.xzDistToPlayer < 160.0f) && (ABS_ALT(angle) < 0x3800)) {
        Vec3f point = player->actor.world.pos;

        point.y = player->bodyPartsPos[PLAYER_BODYPART_HEAD].y + 3.0f;
        if (this->state == MOVE_WALK) {
            // Only the head, or else the whole upper body walks in another direction.
            Vec3s torsoRot;

            Math_SmoothStepToS(&hy->torsoRot.x, 0, 4, 0x3E8, 1);
            Math_SmoothStepToS(&hy->torsoRot.y, 0, 4, 0x3E8, 1);
            torsoRot = hy->torsoRot;
            SubS_TrackPoint(&point, &hy->actor.focus.pos, &hy->actor.shape.rot, &hy->trackTarget, &hy->headRot, &torsoRot,
                            &sTrackOptions);
        } else {
            SubS_TrackPoint(&point, &hy->actor.focus.pos, &hy->actor.shape.rot, &hy->trackTarget, &hy->headRot,
                            &hy->torsoRot, &sTrackOptions);
        }
    } else {
        // At this and that, and now and then at the moon
        if (DECR(this->glanceTime) == 0) {
            f32 range = (this->state == MOVE_WALK) ? 0x1400 : 0x3000;

            this->glanceTime = 25 + (s32)(Rand_ZeroOne() * 70.0f);
            this->glanceY = (Rand_ZeroOne() < 0.35f) ? 0 : (s16)Rand_CenteredFloat(range);
            this->glanceX = (s16)Rand_CenteredFloat(0x500);
            if ((this->state != MOVE_WALK) && (Rand_ZeroOne() < 0.2f)) {
                this->glanceX = -0xC00;
                this->glanceY /= 2;
            }
        }
        Math_SmoothStepToS(&hy->trackTarget.x, 0, 4, 0x3E8, 1);
        Math_SmoothStepToS(&hy->trackTarget.y, 0, 4, 0x3E8, 1);
        Math_SmoothStepToS(&hy->headRot.x, this->glanceX, 5, 0x300, 1);
        Math_SmoothStepToS(&hy->headRot.y, this->glanceY, 5, 0x480, 1);
        Math_SmoothStepToS(&hy->torsoRot.x, 0, 4, 0x3E8, 1);
        Math_SmoothStepToS(&hy->torsoRot.y, (this->state == MOVE_WALK) ? 0 : (this->glanceY / 4), 7, 0x200, 1);
    }
}

static Actor* FindActor(PlayState* play, s32 index);
static void Townsfolk_ActorUpdate(Actor* thisx, PlayState* play);

static s32 IsListening(Actor* actor) {
    u8 state = ((TownsActor*)actor)->state;

    return (actor->update == Townsfolk_ActorUpdate) && ((state == MOVE_CHAT) || (state == MOVE_TALK));
}

static void Chat(PlayState* play, TownsActor* this) {
    Actor* actor = &this->hy.actor;
    s32 partner = GetPartner(this->index);
    Actor* other = (partner >= 0) ? FindActor(play, partner) : NULL;

    Math_StepToF(&actor->speed, 0.0f, 0.15f);
    // The other one may take a moment to get here, but not if something has happened to them.
    if ((DECR(this->wait) == 0) || ((other == NULL) ? (++this->talkTime > 60) : !IsListening(other))) {
        this->state = MOVE_WALK;
        this->isLost = true;
        return;
    }
    if (other != NULL) {
        Math_SmoothStepToS(&actor->shape.rot.y, Math_Vec3f_Yaw(&actor->world.pos, &other->world.pos), 5, 0x400, 0x20);
        actor->world.rot.y = actor->shape.rot.y;
    }
}

static void Townsfolk_ActorUpdate(Actor* thisx, PlayState* play) {
    TownsActor* this = (TownsActor*)thisx;
    EnHy* hy = &this->hy;

    if (Actor_TalkOfferAccepted(thisx, &play->state)) {
        StartTalking(play, this);
    }
    switch (this->state) {
        case MOVE_WALK:
            Walk(play, this);
            break;

        case MOVE_WAIT:
            Math_StepToF(&thisx->speed, 0.0f, 0.15f);
            if (IsInTheWay(thisx, &GET_PLAYER(play)->actor, 64.0f)) {
                this->wait = MAX(this->wait, 10);
            }
            if (DECR(this->wait) == 0) {
                this->state = MOVE_WALK;
            }
            break;

        case MOVE_CHAT:
            Chat(play, this);
            break;

        case MOVE_TALK:
            Math_StepToF(&thisx->speed, 0.0f, 0.3f);
            this->talkTime++;
            Math_SmoothStepToS(&thisx->shape.rot.y, thisx->yawTowardsPlayer, 4, 0xC00, 0x40);
            thisx->world.rot.y = thisx->shape.rot.y;
            if (Actor_TextboxIsClosing(thisx, play) ||
                ((this->talkTime > 10) && (Message_GetState(&play->msgCtx) == TEXT_STATE_NONE))) {
                if (this->wait > 60) {
                    this->state = MOVE_CHAT; // Where were we?
                } else {
                    Wait(this, 30);
                }
            }
            break;
    }
    Actor_MoveWithGravity(thisx);
    Actor_UpdateBgCheckInfo(play, thisx, 26.0f, 14.0f, 0.0f, UPDBGCHECKINFO_FLAG_1 | UPDBGCHECKINFO_FLAG_4);
    UpdateAnimation(play, this);
    LookAround(play, this);
    SubS_UpdateFidgetTables(play, hy->fidgetTableY, hy->fidgetTableZ, ENHY_LIMB_MAX);
    EnHy_Blink(hy, 3);
    Actor_SetFocus(thisx, 58.0f);

    // Only for keeping others at a distance. The mod adds the part that can be hit.
    hy->collider.dim.pos.x = thisx->world.pos.x;
    hy->collider.dim.pos.y = thisx->world.pos.y;
    hy->collider.dim.pos.z = thisx->world.pos.z;
    CollisionCheck_SetOC(play, &play->colChkCtx, &hy->collider.base);

    if ((this->state != MOVE_TALK) && !Vehicle_IsDriving() && !Guns_AreOut()) {
        Actor_OfferTalk(thisx, play, 70.0f);
    }
}

// Breathing, swinging arms, shifting their weight and everything else that their animations don't have
static void AddMovement(TownsActor* this, s32 limbIndex, Vec3s* rot) {
    s32 isMan = sLooks[sPeople[this->index].look].isMan;
    s16 step = (s32)(this->step * 0x10000);
    s16 time = this->time + (this->index * 37);
    f32 walk = this->sway * this->calm;
    f32 idle = (1.0f - this->sway) * this->calm;
    f32 talk = this->talking * this->calm;
    f32 twist = Math_CosS(step) * walk * (isMan ? 0x200 : 0x380);
    f32 lean = (Math_SinS(step) * walk * 0x160) + (Math_SinS(time * 0x120) * idle * 0x1C0);
    f32 breath = Math_SinS(time * (s32)(0x380 + (walk * 0x280))) * this->calm;
    f32 hip = (isMan ? 0.0f : this->shift) * this->calm;
    f32 swing = Math_CosS(step) * walk * (this->swing * 0.01f) * 0xC00;

    switch (limbIndex) {
        case ENHY_LIMB_TORSO:
            rot->x += (s16)twist;
            rot->y += (s16)(lean + (hip * 0x2C0));
            rot->z += (s16)((breath * 0x90) + (Math_SinS(time * 0x700) * talk * 0xA0));
            break;
        case ENHY_LIMB_HEAD:
            // Stays level
            rot->x -= (s16)twist;
            rot->y -= (s16)((lean * 0.8f) + (hip * 0x380));
            rot->z -= (s16)((breath * 0x60) + (MAX(Math_SinS(time * 0x900), 0.0f) * talk * 0x300));
            break;
        case ENHY_LIMB_LEFT_UPPER_ARM:
            rot->y += (s16)(breath * 0x80);
            rot->z += (s16)(swing + (Math_SinS(time * 0x500) * talk * 0x180));
            break;
        case ENHY_LIMB_RIGHT_UPPER_ARM:
            rot->y -= (s16)(breath * 0x80);
            rot->z += (s16)(-swing + (Math_SinS((time * 0x500) + 0x5000) * talk * 0x180));
            break;
        case ENHY_LIMB_LEFT_FOREARM:
            rot->z += (s16)((MIN(swing, 0.0f) * 0.6f) + (Math_SinS((time * 0x780) + 0x2000) * talk * 0x500));
            break;
        case ENHY_LIMB_RIGHT_FOREARM:
            rot->z += (s16)((MIN(-swing, 0.0f) * 0.6f) + (Math_SinS(time * 0x780) * talk * 0x500));
            break;
        default:
            break;
    }
}

// Once a frame, no matter how many parts of them are drawn
static void UpdatePanic(PlayState* play, TownsActor* this, NpcData* data) {
    s32 isRunning = (data->state == NPC_STATE_PANIC) || (data->state == NPC_STATE_RETURNING);
    s32 isShocked = (data->state == NPC_STATE_PANIC) && (data->startle > 0);

    if (this->drawTime == play->gameplayFrames) {
        return;
    }
    this->drawTime = play->gameplayFrames;
    this->time++;
    Math_StepToF(&this->shock, isShocked ? 1.0f : 0.0f, 0.25f);
    Math_StepToF(&this->panic,
                 (!isRunning || isShocked) ? 0.0f : (data->state == NPC_STATE_PANIC) ? 1.0f : 0.45f, 0.15f);
    Math_StepToF(&this->pain, (data->state == NPC_STATE_DOWNED) ? 1.0f : 0.0f, 0.12f);
}

// Their own animations are too calm for this: running with their arms in the air, looking back, holding their wounds.
static void AddPanic(TownsActor* this, NpcData* data, s32 limbIndex, Vec3s* rot) {
    s16 step = data->hopPhase;
    s16 time = (this->time + (this->index * 37));
    f32 swing = Math_CosS(step) * this->panic;
    f32 back = CLAMP((Math_SinS(time * 0x380) - 0.55f) * 4.0f, 0.0f, 1.0f) * this->panic; // Looking over their shoulder
    f32 breath = Math_SinS(time * 0x900) * this->pain;
    f32 tremble = Math_SinS(time * 0x4A00) * (this->pain + this->shock);
    f32 up = this->panic * this->panic; // Not as high on the way back
    s32 side = 1;

    switch (limbIndex) {
        case ENHY_LIMB_TORSO:
            rot->x += (s16)((swing * 0x900) + (back * 0x700));
            rot->y += (s16)((Math_SinS(step) * this->panic * -0x400) + (Math_SinS(time * 0x2C0) * this->pain * 0x300));
            rot->z += (s16)((fabsf(Math_SinS(step)) * this->panic * 0x300) + (this->pain * 0x700) + (breath * 0x280) -
                            (this->shock * 0x500));
            break;
        case ENHY_LIMB_HEAD:
            rot->x += (s16)((swing * -0x700) + (back * 0x2000) + (Math_SinS(time * 0x340) * this->pain * 0x500));
            rot->y += (s16)(Math_SinS(time * 0x2C0) * this->pain * 0x400);
            rot->z += (s16)((this->pain * 0x500) + (breath * -0x200) + (tremble * 0x60) + (this->shock * 0x300));
            break;
        case ENHY_LIMB_RIGHT_UPPER_ARM:
            side = -1;
            // Fallthrough
        case ENHY_LIMB_LEFT_UPPER_ARM:
            // With their arms at their sides, forwards is negative.
            rot->y -= (s16)(side * ((up * 0x1400) + (Math_SinS(time * 0x1700) * up * 0x500)));
            rot->z -= (s16)((this->panic * 0x1000) + (up * 0x1400) + (side * swing * 0x1700) + (this->pain * 0xC00) +
                            (breath * 0x180) + (this->shock * 0x2200) + (tremble * 0xA0));
            break;
        case ENHY_LIMB_RIGHT_FOREARM:
            side = -1;
            // Fallthrough
        case ENHY_LIMB_LEFT_FOREARM:
            rot->z -= (s16)((this->panic * 0x1C00) + (Math_SinS((time * 0x2600) + (side * 0x2000)) * up * 0xE00) +
                            (this->pain * 0x2400) + (this->shock * 0x2C00) + (tremble * 0x100));
            break;
        case ENHY_LIMB_RIGHT_HAND:
            side = -1;
            // Fallthrough
        case ENHY_LIMB_LEFT_HAND:
            rot->z -= (s16)(Math_SinS((time * 0x2600) + (side * 0x2000) - 0x3000) * up * 0x1200);
            break;
        default:
            break;
    }
}

// Only for those who still are in one piece, since the rest of the mod cuts up the original model.
static Gfx* MakeDress(PlayState* play, TownsActor* this, NpcData* data) {
    Look* look = &sLooks[sPeople[this->index].look];
    Actor* actor = &this->hy.actor;
    s32 isRunning = this->calm <= 0.0f;
    u8* object = GetObject(play, look->objectId);

    if (look->isMan || (object == NULL) || data->defeated || data->isRagdoll || data->isHalved || data->isEaten ||
        (data->pieceCount != 0) || (data->severRequest != 0) || (data->state == NPC_STATE_DOWNED) || (actor->projectedPos.z < 0.0f) ||
        (actor->projectedPos.z > 1200.0f)) {
        return NULL;
    }
    return FolkDress_Make(play, look->objectId, object, this->index, isRunning ? data->hopPhase : (s16)(s32)(this->step * 0x10000),
                          isRunning ? (this->panic * 1500.0f) : (this->sway * look->speed * 900.0f),
                          isRunning ? 0.0f : (this->shift * HIP_SHIFT));
}

static s32 Townsfolk_OverrideLimb(PlayState* play, s32 limbIndex, Gfx** dList, Vec3f* pos, Vec3s* rot, Actor* thisx) {
    TownsActor* this = (TownsActor*)thisx;
    EnHy* hy = &this->hy;

    if ((limbIndex == ENHY_LIMB_PELVIS) && (*dList != NULL)) {
        Gfx* dress = MakeDress(play, this, GetNpcData(thisx));

        if (dress != NULL) {
            *dList = dress;
        }
    }
    if (limbIndex == ENHY_LIMB_HEAD) {
        *dList = (Gfx*)(0x06000000 | sLooks[sPeople[this->index].look].head);
        rot->x += hy->headRot.y;
        rot->z -= hy->headRot.x + ((sLooks[sPeople[this->index].look].objectId == OBJECT_CNE) ? 0x600 : 0); // They look at the ground.
    }
    if (limbIndex == ENHY_LIMB_TORSO) {
        rot->x -= hy->torsoRot.y;
        rot->z -= hy->torsoRot.x;
    }
    if (!this->isWalking && ((limbIndex == ENHY_LIMB_TORSO) || (limbIndex == ENHY_LIMB_LEFT_UPPER_ARM) ||
                             (limbIndex == ENHY_LIMB_RIGHT_UPPER_ARM))) {
        rot->y += (s16)(Math_SinS(hy->fidgetTableY[limbIndex]) * 200.0f);
        rot->z += (s16)(Math_CosS(hy->fidgetTableZ[limbIndex]) * 200.0f);
    }
    if (this->calm > 0.0f) {
        AddMovement(this, limbIndex, rot);
    }
    if ((this->panic > 0.0f) || (this->pain > 0.0f) || (this->shock > 0.0f)) {
        AddPanic(this, GetNpcData(thisx), limbIndex, rot);
    }
    return false;
}

static void Townsfolk_TransformLimb(PlayState* play, s32 limbIndex, Actor* thisx) {
}

static void Townsfolk_ActorDraw(Actor* thisx, PlayState* play) {
    TownsActor* this = (TownsActor*)thisx;
    Townsperson* person = &sPeople[this->index];
    Look* look = &sLooks[person->look];
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    u8* object = GetObject(play, look->objectId);

    if (object == NULL) {
        return;
    }
    FolkTextures_Apply(look->objectId, object);

    OPEN_DISPS(gfxCtx);

    Gfx_SetupDL25_Opa(gfxCtx);
    gSPSegment(POLY_OPA_DISP++, 0x08, Gfx_EnvColor(gfxCtx, person->colors[0].r, person->colors[0].g, person->colors[0].b, 0));
    gSPSegment(POLY_OPA_DISP++, 0x09, Gfx_EnvColor(gfxCtx, person->colors[1].r, person->colors[1].g, person->colors[1].b, 0));
    if (look->eyes[0] != 0) {
        u16 offset = look->eyes[CLAMP(this->hy.eyeTexIndex, 0, 2)];
        void* eyes = FolkTextures_GetEyes(look->objectId, offset);

        gSPSegment(POLY_OPA_DISP++, 0x0A, (eyes != NULL) ? eyes : (object + offset));
    } else {
        // The sleeves
        gSPSegment(POLY_OPA_DISP++, 0x0A,
                   Gfx_EnvColor(gfxCtx, person->colors[0].r, person->colors[0].g, person->colors[0].b, 0));
    }
    gDPPipeSync(POLY_OPA_DISP++);
    UpdatePanic(play, this, GetNpcData(thisx));
    if (this->calm <= 0.0f) {
        // The rest of the mod moves them now.
    } else if (look->isMan) {
        // Lowest when both feet are on the ground
        s16 step = (s32)(this->step * 0x10000);

        Matrix_Translate(0.0f, (1.0f + Math_CosS(step * 2)) * 45.0f * this->sway, 0.0f, MTXMODE_APPLY);
        Matrix_RotateZS(Math_SinS(step) * 0x120 * this->sway, MTXMODE_APPLY);
    } else {
        // Their own animation hardly moves, so they would float along. This lets them walk under their dresses.
        s16 step = (s32)(this->step * 0x10000);

        Matrix_Translate(this->shift * HIP_SHIFT, fabsf(this->shift) * -25.0f, 0.0f, MTXMODE_APPLY);
        Matrix_Translate(0.0f, (1.0f - Math_CosS(step * 2)) * 60.0f * this->sway, 0.0f, MTXMODE_APPLY);
        Matrix_RotateZS(Math_SinS(step) * 0x200 * this->sway, MTXMODE_APPLY);
        Matrix_RotateYS(Math_CosS(step) * 0x300 * this->sway, MTXMODE_APPLY);
    }
    SkelAnime_DrawTransformFlexOpa(play, this->hy.skelAnime.skeleton, this->hy.skelAnime.jointTable,
                                   this->hy.skelAnime.dListCount, Townsfolk_OverrideLimb, NULL, Townsfolk_TransformLimb, thisx);

    CLOSE_DISPS(gfxCtx);
}

static s32 IsOutNow(Townsperson* person) {
    if ((gSaveContext.save.day == 3) && gSaveContext.save.isNight) {
        return false; // Everyone who can has left the town.
    }
    return person->isOutAtNight || !gSaveContext.save.isNight;
}

static Actor* FindActor(PlayState* play, s32 index) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        if (IsTownsActor(actor) && ((actor->params & 0xFF) == index)) {
            return actor;
        }
    }
    return NULL;
}

static s32 IsOutOfSight(PlayState* play, Vec3f* pos) {
    Vec3f projected;
    f32 invW;
    Player* player = GET_PLAYER(play);
    f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, pos);

    if (dist < 350.0f) {
        return false;
    }
    Actor_GetProjectedPos(play, pos, &projected, &invW);
    return (projected.z < 0.0f) || (fabsf(projected.x * invW) > 1.25f) || (dist > 1800.0f);
}

// Somewhere along the way. While the area is still appearing it can be anywhere that isn't right next to the player.
static s32 FindStart(PlayState* play, Route* route, s32 isArriving, Vec3f* pos, s32* target) {
    Player* player = GET_PLAYER(play);
    CollisionPoly* poly;
    s32 last = route->isLoop ? route->count : (route->count - 1);
    s32 i = CLAMP((s32)(Rand_ZeroOne() * last), 0, last - 1);
    Vec3f from;
    Vec3f to;
    f32 t = Rand_ZeroOne();

    Math_Vec3s_ToVec3f(&from, &route->points[i]);
    Math_Vec3s_ToVec3f(&to, &route->points[(i + 1) % route->count]);
    pos->x = LERPIMP(from.x, to.x, t);
    pos->y = MAX(from.y, to.y) + 30.0f;
    pos->z = LERPIMP(from.z, to.z, t);
    if (isArriving ? (Math_Vec3f_DistXZ(&player->actor.world.pos, pos) < 150.0f) : !IsOutOfSight(play, pos)) {
        return false;
    }
    pos->y = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, pos);
    *target = (i + 1) % route->count;
    return pos->y > (MIN(from.y, to.y) - 40.0f);
}

// Next to the street instead of in the middle of it, or in front of the one who is already there
static s32 FindChatPlace(PlayState* play, s32 index, s32 isArriving, Vec3f* pos, s16* yaw) {
    Player* player = GET_PLAYER(play);
    Actor* other = FindActor(play, GetPartner(index));
    CollisionPoly* poly;
    s32 bgId;
    Vec3f middle = *pos;
    Vec3f hit;
    s32 i;

    if ((other != NULL) && ((other->update != Townsfolk_ActorUpdate) || (((TownsActor*)other)->state != MOVE_CHAT))) {
        return false;
    }
    if (other != NULL) {
        middle = other->world.pos;
    }
    for (i = 0; i < 6; i++) {
        s16 angle = (other != NULL) ? (other->shape.rot.y + (((i & 1) ? -0x800 : 0x800) * i)) : (s16)(Rand_ZeroOne() * 65535.0f);
        f32 dist = (other != NULL) ? 46.0f : (45.0f + (Rand_ZeroOne() * 50.0f));
        Vec3f from = middle;
        f32 floorY;

        pos->x = middle.x + (Math_SinS(angle) * dist);
        pos->z = middle.z + (Math_CosS(angle) * dist);
        pos->y = middle.y + 30.0f;
        from.y += 30.0f;
        if (BgCheck_EntityLineTest1(&play->colCtx, &from, pos, &hit, &poly, true, false, false, true, &bgId)) {
            continue;
        }
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, pos);
        if (fabsf(floorY - middle.y) > 12.0f) {
            continue;
        }
        pos->y = floorY;
        if (isArriving ? (Math_Vec3f_DistXZ(&player->actor.world.pos, pos) < 120.0f) : !IsOutOfSight(play, pos)) {
            continue;
        }
        *yaw = (other != NULL) ? (angle + 0x8000) : angle;
        return true;
    }
    return false;
}

static s32 IsCrowded(PlayState* play, Vec3f* pos) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_NPC].first; actor != NULL; actor = actor->next) {
        if (Math_Vec3f_DistXYZ(&actor->world.pos, pos) < 75.0f) {
            return true;
        }
    }
    return false;
}

static s32 LoadModels(PlayState* play, Look* look) {
    // One after another, so that the area doesn't stop for long
    return LoadObject(play, OBJECT_OS_ANIME) && LoadObject(play, look->objectId) &&
           LoadObject(play, sMoves[look->isMan].objectId);
}

static s32 Place(PlayState* play, s32 index, s32 isArriving) {
    Townsperson* person = &sPeople[index];
    Look* look = &sLooks[person->look];
    Route* route = &sRoutes[person->route];
    Vec3f home;
    Vec3f pos;
    s32 target;
    s32 isChatting = false;
    s16 chatYaw = 0;
    TownsActor* this;
    Actor* actor;
    uintptr_t savedSegment;

    // The unused woman's own model has to be there too, or else the actor removes itself.
    // Leaves enough room for the guards.
    if (((index >= NAMED_PEOPLE) && Wanted_IsEnabled() && !Wanted_LoadGuardModel(play)) || !LoadModels(play, look) ||
        !LoadObject(play, OBJECT_CNE)) {
        sTries[index]++;
        return false;
    }
    if (!FindStart(play, route, isArriving, &pos, &target)) {
        return false;
    }
    if (GetPartner(index) >= 0) {
        // Only at first. Later on, they walk like the others.
        isChatting = isArriving && FindChatPlace(play, index, isArriving, &pos, &chatYaw);
    }
    if (!isChatting && IsCrowded(play, &pos)) {
        return false;
    }
    actor = Actor_Spawn(&play->actorCtx, play, TOWN_ACTOR, pos.x, pos.y, pos.z, 0, 0, 0, TOWN_PARAMS | index);
    if ((actor == NULL) || (actor->update == NULL) || (actor->init != NULL)) {
        sTries[index]++;
        return false;
    }

    // The place where they are remembered, see respawn.c
    Math_Vec3s_ToVec3f(&home, &route->points[0]);
    home.x += index; // Two of them can have the same route.
    actor->home.pos = home;

    this = (TownsActor*)actor;
    this->index = index;
    this->lane = (index < NAMED_PEOPLE) ? 11 : (8 + GetTrait(index, 0, 16));
    this->speed = look->speed * ((index < NAMED_PEOPLE) ? 1.0f : (0.85f + (GetTrait(index, 1, 31) * 0.01f)));
    this->direction = 1;
    this->target = target;
    this->line = Rand_ZeroOne() < 0.5f;
    if (Rand_ZeroOne() < 0.5f) {
        this->direction = -1;
        ChooseNextPoint(this);
    }
    actor->objectSlot = Object_GetSlot(&play->objectCtx, look->objectId);
    ActorShape_Init(&actor->shape, look->yOffset, ActorShadow_DrawCircle, look->isMan ? 18.0f : 22.0f);
    // Not all equally tall
    Actor_SetScale(actor, (index < NAMED_PEOPLE) ? 0.01f : (0.0095f + (GetTrait(index, 2, 11) * 0.0001f)));
    savedSegment = gSegments[0x06];
    gSegments[0x06] = OS_K0_TO_PHYSICAL(play->objectCtx.slots[actor->objectSlot].segment);
    SkelAnime_InitFlex(play, &this->hy.skelAnime, (FlexSkeletonHeader*)(0x06000000 | look->skeleton), NULL,
                       this->hy.jointTable, this->hy.morphTable, ENHY_LIMB_MAX);
    gSegments[0x06] = savedSegment;
    this->isWalking = true;
    this->calm = 1.0f;
    this->time = (s16)(Rand_ZeroOne() * 1000.0f);
    ChoosePose(play, this, POSES_WALK, 0.0f);
    this->hy.skelAnime.curFrame = Rand_ZeroOne() * this->hy.skelAnime.endFrame;
    FollowRoute(this, &pos);
    this->state = MOVE_WALK;
    actor->shape.rot.y = actor->world.rot.y = Math_Vec3f_Yaw(&actor->world.pos, &pos);
    actor->speed = this->speed;
    if (isChatting) {
        this->state = MOVE_CHAT;
        this->wait = 1200 + (s16)(Rand_ZeroOne() * 5000.0f); // One to five minutes
        this->sway = 0.0f;
        actor->speed = 0.0f;
        actor->shape.rot.y = actor->world.rot.y = chatYaw;
    }
    actor->gravity = -1.0f;
    actor->terminalVelocity = -10.0f;
    actor->flags |= ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_FRIENDLY;
    actor->update = Townsfolk_ActorUpdate;
    actor->draw = Townsfolk_ActorDraw;
    Actor_SetFocus(actor, 58.0f);
    return true;
}

// Has to come before Respawn_Check, which lets those who died before lie down again.
void Townsfolk_PostUpdate(PlayState* play) {
    s32 i;

    if ((GET_PLAYER(play) == NULL) || (gSaveContext.gameMode != GAMEMODE_NORMAL) || !IsTownsfolkEnabled()) {
        return;
    }
    if ((play->csCtx.state != CS_STATE_IDLE) || (play->roomCtx.status != 0) || (sVisitTime++ < 1)) {
        return;
    }
    MakeCrowd();
    for (i = 0; i < ARRAY_COUNT(sPeople); i++) {
        Townsperson* person = &sPeople[i];
        s32 hasBody;
        s32 isArriving;
        Actor* actor;

        if ((person->sceneId != play->sceneId) || !IsInCrowd(i)) {
            continue;
        }
        isArriving = sVisitTime < 25;
        // Later on, one of them at a time is enough.
        if (!isArriving && (((sVisitTime + (i * 7)) % 40) != 0)) {
            continue;
        }
        actor = FindActor(play, i);
        if (actor != NULL) {
            // Goes home at nightfall, when nobody is looking
            if (!IsOutNow(person) && (actor->update == Townsfolk_ActorUpdate) && (((TownsActor*)actor)->state != MOVE_TALK) &&
                IsOutOfSight(play, &actor->world.pos)) {
                Actor_Kill(actor);
                actor->draw = NULL;
                sWasPlaced[i] = false;
            }
            continue;
        }
        if (sWasPlaced[i] || (sTries[i] > PLACE_TRIES) || (play->actorCtx.totalLoadedActors > 200)) {
            continue; // Dead, or there is no room
        }
        {
            Vec3f home;

            Math_Vec3s_ToVec3f(&home, &sRoutes[person->route].points[0]);
            home.x += i;
            hasBody = Respawn_HasBody(play, TOWN_ACTOR, TOWN_PARAMS | i, &home);
        }
        // Other versions of the area are for cutscenes and the last night.
        if (!hasBody && ((gSaveContext.sceneLayer != 0) || !IsOutNow(person))) {
            continue;
        }
        if (Place(play, i, isArriving || hasBody)) {
            sWasPlaced[i] = true;
        }
    }
}

void Townsfolk_Reset(void) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sPeople); i++) {
        sWasPlaced[i] = false;
        sTries[i] = 0;
    }
    sVisitTime = 0;
}
