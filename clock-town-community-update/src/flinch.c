#include "base.h"
#include "link.h"
#include "vehicle_body.h"

// What small bullets do to a player: a cry, and his back and head jerk away from where it came from. It's only how he looks:
// he can go on with whatever he was doing.

void Player_AnimSfx_PlayVoice(Player* player, u16 sfxId);

#define VOICE_WAIT 8
#define LEAN 0.34f
#define TWIST 0.2f

typedef struct {
    f32 strength;
    s16 yaw;  // Where the bullet went
    s16 side; // He turns to the other side with every hit
    u32 frame;
    u32 voiceFrame;
} Flinch;

static Flinch sFlinches[LINK_PEERS + 1]; // The last one is our own.
static Vec3s sSavedUpper;
static Vec3s sSavedHead;
static s32 sIsPosed;

static void Rotate(Vec3f* v, const Vec3f* axis, f32 sin, f32 cos) {
    Vec3f old = *v;
    f32 along = ((old.x * axis->x) + (old.y * axis->y) + (old.z * axis->z)) * (1.0f - cos);

    v->x = (old.x * cos) + (((axis->y * old.z) - (axis->z * old.y)) * sin) + (axis->x * along);
    v->y = (old.y * cos) + (((axis->z * old.x) - (axis->x * old.z)) * sin) + (axis->y * along);
    v->z = (old.z * cos) + (((axis->x * old.y) - (axis->y * old.x)) * sin) + (axis->z * along);
}

static void RotateFrame(Frame* frame, const Vec3f* axis, f32 angle) {
    f32 sin = Math_SinF(angle);
    f32 cos = Math_CosF(angle);

    Rotate(&frame->x, axis, sin, cos);
    Rotate(&frame->y, axis, sin, cos);
    Rotate(&frame->z, axis, sin, cos);
}

// The number of one of the others, or -1 for our own Link
void Flinch_Hit(PlayState* play, Player* player, s32 peer, s16 yaw) {
    Flinch* flinch = &sFlinches[(peer < 0) ? LINK_PEERS : peer];

    flinch->strength = 1.0f;
    flinch->yaw = yaw;
    flinch->side = (flinch->side > 0) ? -1 : 1;
    flinch->frame = play->gameplayFrames;
    if ((u32)(play->gameplayFrames - flinch->voiceFrame) >= VOICE_WAIT) {
        flinch->voiceFrame = play->gameplayFrames;
        Player_AnimSfx_PlayVoice(player, NA_SE_VO_LI_DAMAGE_S);
    }
}

void Flinch_BeforePlayerDraw(PlayState* play, Player* player, s32 peer) {
    static const Frame sWorld = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    static const Vec3f sUp = { 0.0f, 1.0f, 0.0f };
    Flinch* flinch = &sFlinches[(peer < 0) ? LINK_PEERS : peer];
    Vec3s* joints = player->skelAnime.jointTable;
    Frame root;
    Frame upper;
    Frame head;
    Vec3f axis;
    s16 yaw;

    // Once for every update, because a paused game keeps drawing
    if (flinch->frame != play->gameplayFrames) {
        flinch->frame = play->gameplayFrames;
        flinch->strength *= 0.68f;
    }
    if ((flinch->strength < 0.03f) || (joints == NULL) || ((peer < 0) && Vehicle_IsDriving())) {
        return;
    }
    sIsPosed = true;
    sSavedUpper = joints[JOINT_UPPER];
    sSavedHead = joints[JOINT_HEAD];
    GetJointFrame(&sWorld, &joints[JOINT_ROOT], &root);
    GetJointFrame(&root, &joints[JOINT_UPPER], &upper);
    GetJointFrame(&upper, &joints[JOINT_HEAD], &head);
    yaw = flinch->yaw - player->actor.shape.rot.y;
    axis.x = Math_CosS(yaw);
    axis.y = 0.0f;
    axis.z = -Math_SinS(yaw);
    RotateFrame(&upper, &axis, flinch->strength * LEAN);
    RotateFrame(&upper, &sUp, flinch->strength * flinch->side * TWIST);
    // The head stays behind a little, and that's more than his back turned.
    RotateFrame(&head, &axis, flinch->strength * LEAN * 1.5f);
    SetJoint(&joints[JOINT_UPPER], &root, &upper);
    SetJoint(&joints[JOINT_HEAD], &upper, &head);
}

void Flinch_AfterPlayerDraw(Player* player) {
    if (sIsPosed) {
        sIsPosed = false;
        player->skelAnime.jointTable[JOINT_UPPER] = sSavedUpper;
        player->skelAnime.jointTable[JOINT_HEAD] = sSavedHead;
    }
}
