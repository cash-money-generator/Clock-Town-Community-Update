#include "attack_all_npcs.h"
#include "tracks.h"
#include "texture_noise.h"
#include "vehicle_body.h"
#include "vehicle_physics.h"

// Bloody footprints of Link and tracks of tires and tanks. Whoever goes through a puddle takes some of it along, and every
// print after that has a bit less. The pictures are made here, one for each kind of foot or tire and how worn out it is.

#define SIZE 64
#define WEAR 3
#define FEET 2
#define STEPS 11 // Of each foot, until it's clean

typedef struct {
    f32 halfWidth;
    f32 halfLength;
    f32 forward; // From the ankle to the middle of the foot
} FootSpec;

typedef struct {
    f32 halfWidth;
    f32 length; // Of one picture
    f32 range;  // How far the blood lasts
} RollSpec;

typedef struct {
    f32 blood; // 1 right after a puddle
    f32 low;
    s32 isDown;
    Vec3f last;
} Foot;

typedef struct {
    f32 blood;
    u32 frame;
    Vec3f last;
} Roller;

static u8 sPictures[TRACK_MAX * WEAR][SIZE * SIZE] __attribute__((aligned(8)));
static Gfx sPictureDL[TRACK_MAX * WEAR][10];
static u8 sIsMade[TRACK_MAX * WEAR];
static Foot sFeet[FEET];
static s32 sForm = -1;
static Roller sRollers[ROLLER_MAX];

// How far a point is inside of an oval
static f32 Oval(f32 x, f32 y, f32 cx, f32 cy, f32 rx, f32 ry) {
    f32 dx = (x - cx) / rx;
    f32 dy = (y - cy) / ry;

    return (1.0f - sqrtf(SQ(dx) + SQ(dy))) * MIN(rx, ry);
}

static f32 Repeat(f32 x) {
    return x - (s32)x;
}

// The left one of each pair of feet: X to the inside, Y forwards. All from -1 to 1.
static f32 GetInside(s32 kind, f32 x, f32 y) {
    f32 inside = -1.0f;
    f32 t = (y + 1.0f) * 0.5f;
    s32 i;

    switch (kind) {
        case TRACK_BOOT:
            // Sole, heel and a narrow part between them, with some grooves
            inside = MAX(Oval(x, y, 0.06f, 0.36f, 0.74f, 0.58f), Oval(x, y, 0.0f, -0.62f, 0.56f, 0.33f));
            inside = MAX(inside, MIN(0.36f - fabsf(x - 0.08f), 0.3f - fabsf(y + 0.2f)));
            if ((y > -0.1f) && (y < 0.75f)) {
                inside = MIN(inside, fabsf(Repeat((y + 0.1f) * 4.2f) - 0.5f) - 0.1f);
            }
            return (fabsf(y + 0.3f) < 0.045f) ? -0.1f : inside;
        case TRACK_GORON:
            // Broad and flat, with big toes
            inside = MAX(Oval(x, y, 0.0f, 0.02f, 0.78f, 0.52f), Oval(x, y, 0.0f, -0.42f, 0.6f, 0.52f));
            for (i = 0; i < 4; i++) {
                inside = MAX(inside, Oval(x, y, 0.62f - (i * 0.42f), 0.74f - (i * 0.05f), 0.2f, 0.22f - (i * 0.015f)));
            }
            return inside;
        case TRACK_ZORA:
            // Webbed: three long toes that spread out from the heel
            inside = Oval(x, y, 0.0f, -0.6f, 0.36f, 0.36f);
            for (i = -1; i <= 1; i++) {
                f32 middle = i * (0.1f + (t * 0.55f));
                f32 end = 0.92f - (ABS_ALT(i) * 0.14f);

                inside = MAX(inside, MIN(0.05f + (0.17f * (1.0f - fabsf((t * 2.0f) - 1.15f))) - fabsf(x - middle), end - y));
            }
            if (y > -0.5f) { // The skin between them
                inside = MAX(inside, MIN(MIN((0.1f + (t * 0.5f)) - fabsf(x), 0.5f - (fabsf(x) * 0.5f) - y), 0.03f));
            }
            return inside;
        case TRACK_DEKU:
            // The end of a round piece of wood, with a ring in it
            inside = Oval(x, y, 0.0f, 0.0f, 0.84f, 0.84f);
            return MIN(inside, fabsf(inside - 0.36f) - 0.06f);
        case TRACK_CAR:
            // Two grooves all around, and slanted ones between the blocks
            inside = MIN(0.94f - fabsf(x), fabsf(fabsf(x) - 0.34f) - 0.07f);
            return MIN(inside, fabsf(Repeat((t * 6.0f) + (fabsf(x) * 0.9f)) - 0.5f) - ((fabsf(x) < 0.34f) ? 0.0f : 0.09f));
        case TRACK_BIKE:
            // Round, so only the middle: arrows
            inside = 0.82f - fabsf(x);
            return MIN(inside, fabsf(Repeat((t * 5.0f) + 1.0f - (fabsf(x) * 0.8f)) - 0.5f) - 0.12f);
        default:
            // Two links of a tank, each with a bar and two teeth
            t = Repeat(t * 2.0f);
            inside = MIN(0.97f - fabsf(x), 0.3f - fabsf(t - 0.5f));
            if (t > 0.5f) {
                inside = MAX(inside, MIN(0.12f - fabsf(fabsf(x) - 0.45f), 0.47f - fabsf(t - 0.5f)));
            }
            return (fabsf(fabsf(x) - 0.2f) < 0.04f) ? -0.1f : inside;
    }
}

Gfx* Tracks_GetPicture(s32 index) {
    s32 kind = index / WEAR;
    s32 wear = index % WEAR;
    s32 isFoot = kind < TRACK_CAR;
    s32 x;
    s32 y;
    Gfx* gfx;

    if (sIsMade[index]) {
        return sPictureDL[index];
    }
    for (y = 0; y < SIZE; y++) {
        for (x = 0; x < SIZE; x++) {
            f32 inside = GetInside(kind, (((x + 0.5f) / SIZE) - 0.5f) * 2.0f, (((y + 0.5f) / SIZE) - 0.5f) * 2.0f);
            f32 rough = Texture_Noise(x / 4.0f, y / 4.0f, 16, 16, kind + 51);
            f32 patches = (Texture_Noise(x / 8.0f, y / 8.0f, 8, 8, kind + 61) * 0.6f) + (rough * 0.4f);
            f32 alpha = CLAMP(((inside + ((rough - 0.5f) * 0.09f)) / 0.09f) + 0.4f, 0.0f, 1.0f);
            f32 bright = 0.46f + (CLAMP(inside / 0.2f, 0.0f, 1.0f) * 0.2f) + ((rough - 0.5f) * 0.2f);

            // Less and less of it touches the ground.
            alpha *= CLAMP((patches - ((wear == 0) ? 0.1f : ((wear == 1) ? 0.3f : 0.43f))) * 7.0f, 0.0f, 1.0f);
            alpha *= (wear == 0) ? 1.0f : ((wear == 1) ? 0.9f : 0.75f);
            if ((x == 0) || (x == (SIZE - 1)) || (isFoot && ((y == 0) || (y == (SIZE - 1))))) {
                alpha = 0.0f;
            }
            sPictures[index][(y * SIZE) + x] = ((u8)(CLAMP(bright, 0.0f, 1.0f) * 15.49f) << 4) | (u8)(alpha * 15.49f);
        }
    }
    gfx = sPictureDL[index];
    gDPPipeSync(gfx++);
    gDPLoadTextureBlock(gfx++, sPictures[index], G_IM_FMT_IA, G_IM_SIZ_8b, SIZE, SIZE, 0, G_TX_CLAMP, G_TX_CLAMP, G_TX_NOMASK,
                        G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSPEndDisplayList(gfx++);
    sIsMade[index] = true;
    return sPictureDL[index];
}

static s32 GetPictureIndex(s32 kind, f32 blood) {
    return (kind * WEAR) + ((blood > 0.62f) ? 0 : ((blood > 0.3f) ? 1 : 2));
}

void Tracks_Reset(void) {
    bzero(sFeet, sizeof(sFeet));
    bzero(sRollers, sizeof(sRollers));
}

// Called every frame for something that rolls. The puddles can be at other places than where the track comes out.
void Tracks_Roll(PlayState* play, s32 id, s32 kind, Vec3f* pos, Vec3f* touching, s32 count, s32 isLaid) {
    static const RollSpec sSpecs[] = {
        { 4.4f, 22.0f, 750.0f },
        { 2.1f, 15.0f, 600.0f },
        { 7.7f, 15.0f, 1000.0f },
    };
    const RollSpec* spec = &sSpecs[kind - TRACK_CAR];
    Roller* roller = &sRollers[id];
    f32 dist;
    s32 i;

    if (roller->frame != (play->gameplayFrames - 1)) {
        roller->last = *pos;
        roller->blood = 0.0f;
    }
    roller->frame = play->gameplayFrames;
    for (i = 0; i < count; i++) {
        if (Splatter_IsOnBlood(play, &touching[i])) {
            roller->blood = 1.0f;
            break;
        }
    }
    dist = Math_Vec3f_DistXZ(&roller->last, pos);
    if ((roller->blood <= 0.0f) || !isLaid || (dist > (spec->length * 6.0f))) {
        roller->last = *pos;
        return;
    }
    while (dist >= spec->length) {
        f32 part = spec->length / dist;
        s16 yaw = Math_Vec3f_Yaw(&roller->last, pos);
        Vec3f next;
        Vec3f middle;

        next.x = roller->last.x + ((pos->x - roller->last.x) * part);
        next.y = roller->last.y + ((pos->y - roller->last.y) * part);
        next.z = roller->last.z + ((pos->z - roller->last.z) * part);
        middle.x = (roller->last.x + next.x) * 0.5f;
        middle.y = (roller->last.y + next.y) * 0.5f;
        middle.z = (roller->last.z + next.z) * 0.5f;
        if (!Splatter_IsOnBlood(play, &middle)) {
            Splatter_AddPrint(play, &middle, yaw, spec->halfWidth, spec->length * 0.5f, GetPictureIndex(kind, roller->blood), false);
            roller->blood -= spec->length / spec->range;
        }
        roller->last = next;
        dist -= spec->length;
        if (roller->blood <= 0.0f) {
            roller->last = *pos;
            return;
        }
    }
}

static void UpdateFeet(PlayState* play, Player* player) {
    static const FootSpec sSpecs[PLAYER_FORM_MAX] = {
        { 3.4f, 7.6f, 3.6f }, { 6.4f, 8.6f, 3.5f }, { 3.6f, 7.4f, 4.0f }, { 2.3f, 2.3f, 0.5f }, { 2.4f, 4.9f, 2.2f },
    };
    static const u8 sKinds[PLAYER_FORM_MAX] = { TRACK_BOOT, TRACK_GORON, TRACK_ZORA, TRACK_DEKU, TRACK_BOOT };
    static const u8 sParts[FEET] = { PLAYER_BODYPART_LEFT_FOOT, PLAYER_BODYPART_RIGHT_FOOT };
    const FootSpec* spec = &sSpecs[CLAMP(player->transformation, 0, PLAYER_FORM_MAX - 1)];
    s16 yaw = player->actor.shape.rot.y;
    s32 i;

    if ((sForm != player->transformation) || (player->actor.depthInWater > 2.0f)) {
        sForm = player->transformation;
        sFeet[0].blood = sFeet[1].blood = 0.0f; // Clean again
    }
    // Not while he's in the air, a rolling Goron or on something
    if (!(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || (player->actor.floorBgId != BGCHECK_SCENE) ||
        (player->stateFlags3 & PLAYER_STATE3_1000) || (player->rideActor != NULL) || (player->actor.draw == NULL) ||
        Vehicle_IsDriving()) {
        sFeet[0].isDown = sFeet[1].isDown = false;
        return;
    }
    for (i = 0; i < FEET; i++) {
        Foot* foot = &sFeet[i];
        Vec3f pos = player->bodyPartsPos[sParts[i]];
        f32 height = pos.y - player->actor.floorHeight;

        // It stands when it's about as low as it ever gets.
        foot->low = MIN(foot->low + 0.05f, height);
        if (height > (foot->low + 2.2f)) {
            foot->isDown = false;
        }
        if (foot->isDown && (foot->blood < 1.0f)) { // It may only just have reached him.
            Vec3f sole = foot->last;

            sole.y = player->actor.floorHeight;
            if (Splatter_IsOnBlood(play, &sole)) {
                foot->blood = 1.0f;
            }
        }
        if (foot->isDown || (height > (foot->low + 1.0f)) || (Math_Vec3f_DistXZ(&pos, &foot->last) < spec->halfLength)) {
            continue;
        }
        foot->isDown = true;
        foot->last = pos;
        pos.x += Math_SinS(yaw) * spec->forward;
        pos.y = player->actor.floorHeight;
        pos.z += Math_CosS(yaw) * spec->forward;
        if (Splatter_IsOnBlood(play, &pos)) {
            foot->blood = 1.0f;
        } else if (foot->blood > 0.0f) {
            // The toes point a bit to the outside.
            Splatter_AddPrint(play, &pos, yaw + ((i == 0) ? 0x480 : -0x480), spec->halfWidth, spec->halfLength,
                              GetPictureIndex(sKinds[CLAMP(player->transformation, 0, PLAYER_FORM_MAX - 1)], foot->blood), i == 0);
            foot->blood -= 1.0f / STEPS;
        }
    }
}

void Tracks_Update(PlayState* play) {
    Player* player = GET_PLAYER(play);
    Vec3f pos;
    s32 isBike;
    s32 isLaid;
    s32 i;

    if ((player == NULL) || !Blood_IsEnabled()) {
        return;
    }
    UpdateFeet(play, player);
    for (i = 0; i < VEHICLE_MAX_WHEELS; i++) {
        if (Vehicle_GetWheel(play, i, &pos, &isBike, &isLaid)) {
            Tracks_Roll(play, ROLLER_WHEELS + i, isBike ? TRACK_BIKE : TRACK_CAR, &pos, &pos, 1, isLaid);
        }
    }
    Army_LeaveTracks(play);
}
