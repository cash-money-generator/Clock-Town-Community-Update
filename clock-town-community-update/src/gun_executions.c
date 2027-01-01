#include "gun_executions.h"
#include "base.h"
#include "corpses.h"
#include "flesh.h"
#include "gun_moves.h"
#include "gun_sound.h"
#include "guns.h"
#include "link.h"
#include "variety.h"

// Executions with a gun: hold B right in front of someone. Which gun he has decides what he can do, see gun_moves.h.
//
// As with the others, the player's own update function is paused, and so is the victim's.

// These two belong to the player's own code.
void func_8082DC38(Player* player);
PlayerAnimationHeader* Player_GetIdleAnim(Player* player);
void func_8085B384(Player* player, PlayState* play);

#define REACH 80.0f
#define FACING 0x2C00
#define MODEL_HEIGHT 64.0f // Of whoever the moves were made with
#define SHOW_AGE 15 // Updates without hearing anything
#define SHOW_WORDS 20
#define FADE 0.14f // How fast the pose goes over into a falling body
#define FLAME_START 5
#define FLAME_END 14
#define BURN_START 8
#define WALK_FROM -34.0f
#define LOB_START 9 // Of the grenade that goes straight up
#define LOB_END 52
#define LOB_HEIGHT 250.0f

typedef struct {
    s16 t;
    s8 eyes;
    s8 mouth;
} FaceKey;

#define NORMAL PLAYER_EYES_OPEN, PLAYER_MOUTH_CLOSED
#define ANGRY PLAYER_EYES_OPEN, PLAYER_MOUTH_ANGRY
#define HAPPY PLAYER_EYES_OPEN, PLAYER_MOUTH_HAPPY
#define SHUT PLAYER_EYES_CLOSED, PLAYER_MOUTH_HAPPY
#define SCARED PLAYER_EYES_CLOSED, PLAYER_MOUTH_TEETH
#define TEETH PLAYER_EYES_OPEN, PLAYER_MOUTH_TEETH
#define SIDE PLAYER_EYES_ROLL_RIGHT, PLAYER_MOUTH_CLOSED
#define HALF PLAYER_EYES_HALF, PLAYER_MOUTH_CLOSED
#define FACES 9

static const FaceKey sFaces[MOVE_MAX][FACES] = {
    { { 0, ANGRY }, { 9, NORMAL }, { 14, SIDE }, { 24, HAPPY }, { 33, SHUT }, { 42, HAPPY } },
    { { 0, HALF }, { 4, ANGRY }, { 17, SCARED }, { 19, NORMAL }, { 24, SIDE }, { 32, NORMAL }, { 49, HAPPY } },
    { { 0, ANGRY }, { 14, HAPPY }, { 24, SCARED }, { 27, TEETH }, { 44, HAPPY } },
    { { 0, ANGRY }, { 16, NORMAL }, { 24, SIDE }, { 33, HAPPY } },
    { { 0, HAPPY }, { 23, ANGRY }, { 37, NORMAL }, { 41, SIDE }, { 53, ANGRY }, { 59, HALF } },
    { { 0, ANGRY }, { 10, HAPPY }, { 41, NORMAL }, { 46, ANGRY }, { 52, HAPPY } },
    { { 0, ANGRY }, { 11, HAPPY }, { 25, HALF }, { 44, SHUT }, { 48, HALF } },
    { { 0, ANGRY }, { 5, HAPPY }, { 17, NORMAL }, { 26, HAPPY }, { 39, SHUT }, { 43, HAPPY }, { 56, NORMAL }, { 61, HALF } },
    { { 0, HAPPY }, { 5, ANGRY }, { 14, NORMAL }, { 25, HAPPY }, { 34, NORMAL }, { 46, SHUT }, { 62, SCARED }, { 69, HALF }, { 73, HAPPY } },
};

typedef struct {
    f32 angle; // Degrees, from where he looks
    f32 dist;
    f32 height;
    f32 ahead; // What it looks at, from the victim
} CameraSpot;

static const CameraSpot sCameras[MOVE_MAX] = {
    { 108.0f, 136.0f, 28.0f, -14.0f }, { 70.0f, 164.0f, 30.0f, -18.0f }, { 68.0f, 172.0f, 40.0f, -10.0f },
    { 74.0f, 172.0f, 30.0f, -8.0f },   { 66.0f, 180.0f, 30.0f, -22.0f }, { 72.0f, 196.0f, 42.0f, -12.0f },
    { 118.0f, 228.0f, 32.0f, -40.0f }, { 112.0f, 188.0f, 28.0f, -24.0f }, { 104.0f, 232.0f, 40.0f, -34.0f },
};
#define CAMERA_PITCH 0.12f

typedef struct {
    f32 room;    // Up to the ceiling
    f32 behind;  // How far from the victim he goes
    f32 around;  // How far the victim goes
    s16 bullets; // Without them he can't do it.
    s16 skip;    // Where it starts for someone who is on their knees already
    s16 release; // From here on the victim is dead, and falls by himself.
} MoveNeeds;

static const MoveNeeds sNeeds[MOVE_MAX] = {
    { 70.0f, 28.0f, 0.0f, 1, 6, 29 },  { 70.0f, 43.0f, 0.0f, 5, 0, 49 }, { 75.0f, 36.0f, 0.0f, 1, 7, 38 },
    { 70.0f, 44.0f, 0.0f, 1, 0, 36 },  { 75.0f, 53.0f, 0.0f, 20, 0, 56 }, { 130.0f, 36.0f, 0.0f, 19, 0, 48 },
    { 75.0f, 60.0f, 0.0f, 1, 0, 45 },  { 75.0f, 57.0f, 24.0f, 5, 0, 60 }, { 200.0f, 75.0f, 0.0f, 1, 0, 61 },
};

static struct {
    Actor* victim;
    Move move;
    ActorFunc playerUpdate;
    s32 frame;
    s32 start;
    s32 hitStop;
    s32 isReleased;
    s16 yaw;
    s16 startYaw;
    s16 cameraSide;
    f32 bodyHeight;
    f32 kneel;
    f32 walk; // How much of the way there is room for
    f32 room; // Up to the ceiling
    Vec3f lobFrom;
    Vec3f fromPos;
    Vec3f startPos;
    Vec3f floorPos; // Below the victim
    Vec3f bodyPos;
    Vec3f bodyUp;
    Vec3f bodyFront;
    s32 nextHit;
    f32 lastPump;
    Vec3s joints[JOINT_TORSO + 1];
    MovePose pose;
    Vec3f at;
    Vec3f eye;
} sExec;

// What there is to see of it, here and in the other games
typedef struct {
    Actor* victim;
    u32 key;
    VictimPose pose;
    f32 fire;
    f32 charred;
    s16 age;
    u8 hasGrenade;
    u8 isLit; // The light on it
    u8 shots;
    u8 hasLob; // The grenade is in the air, or in their hands.
    Vec3f lobPos;
    u8 isFlying;
    Vec3f lobBack; // Where the back of it points to
} Shown;

static Shown sShown[LINK_PEERS + 1]; // The last one is our own.
#define OWN (&sShown[LINK_PEERS])

static Variety sStyles[GUN_MAX];
static s32 sLastMove = -1; // Never twice in a row. Until he has done another one, with any weapon, B only reloads.

static f32 Ease(f32 x) {
    x = CLAMP(x, 0.0f, 1.0f);
    return x * x * (3.0f - (2.0f * x));
}

// Since it began, which isn't always at the first frame of the move
static f32 Since(f32 frames) {
    return Ease((sExec.frame - sExec.start) / frames);
}

static Vec3f Between(const Vec3f* a, const Vec3f* b, f32 k) {
    Vec3f pos = *a;

    AddScaled(&pos, a, -k);
    AddScaled(&pos, b, k);
    return pos;
}

s32 GunExec_IsActive(void) {
    return sExec.victim != NULL;
}

s32 GunExec_IsVictim(Actor* actor) {
    return (sExec.victim == actor) && (actor != NULL);
}

void GunExec_Reset(void) {
    sExec.victim = NULL;
    bzero(sShown, sizeof(sShown));
    Guns_SetScene(NULL);
}

const VictimPose* GunExec_GetPose(Actor* actor, s32* slot) {
    s32 i;

    for (i = LINK_PEERS; i >= 0; i--) {
        if (sShown[i].victim == actor) {
            *slot = i;
            return &sShown[i].pose;
        }
    }
    return NULL;
}

// ---- Places ----

static Vec3f TurnToWorld(const Vec3f* v) {
    f32 sin = Math_SinS(sExec.yaw);
    f32 cos = Math_CosS(sExec.yaw);
    Vec3f result;

    result.x = (v->x * cos) + (v->z * sin);
    result.y = v->y;
    result.z = (v->z * cos) - (v->x * sin);
    return result;
}

static Vec3f FromFloor(const Vec3f* v) {
    Vec3f result = TurnToWorld(v);

    AddScaled(&result, &sExec.floorPos, 1.0f);
    return result;
}

static void FrameToRot(const Frame* frame, s16 extra, Vec3s* rot) {
    Vec3f x = TurnToWorld(&frame->x);
    Vec3f y = TurnToWorld(&frame->y);
    Vec3f z = TurnToWorld(&frame->z);
    MtxF turned;
    MtxF mtx;

    bzero(&mtx, sizeof(mtx));
    mtx.xx = x.x;
    mtx.yx = x.y;
    mtx.zx = x.z;
    mtx.xy = y.x;
    mtx.yy = y.y;
    mtx.zy = y.z;
    mtx.xz = z.x;
    mtx.yz = z.y;
    mtx.zz = z.z;
    mtx.ww = 1.0f;
    Matrix_Push();
    Matrix_RotateYS(extra, MTXMODE_NEW);
    Matrix_Mult(&mtx, MTXMODE_APPLY);
    Matrix_Get(&turned);
    Matrix_MtxFToYXZRot(&turned, rot, false);
    Matrix_Pop();
}

static Vec3f Ahead(const Vec3f* from, s16 yaw, f32 dist, f32 up) {
    Vec3f pos = *from;

    pos.x += Math_SinS(yaw) * dist;
    pos.y += up;
    pos.z += Math_CosS(yaw) * dist;
    return pos;
}

static s32 IsFree(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* hit) {
    CollisionPoly* poly;
    s32 bgId;

    return !BgCheck_EntityLineTest1(&play->colCtx, from, to, hit, &poly, true, true, true, true, &bgId);
}

static f32 GetFloorBelow(PlayState* play, const Vec3f* pos) {
    CollisionPoly* poly;
    Vec3f from = *pos;
    f32 floorY;

    from.y = sExec.floorPos.y + 25.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    return (fabsf(floorY - sExec.floorPos.y) < 22.0f) ? floorY : sExec.floorPos.y;
}

// Whether someone can go this far away from the victim. Zero is where he came from.
static s32 HasRoom(PlayState* play, s16 angle, f32 dist) {
    s16 yaw = sExec.yaw + 0x8000 + angle;
    Vec3f from = Ahead(&sExec.floorPos, 0, 0.0f, 25.0f);
    Vec3f to = Ahead(&sExec.floorPos, yaw, dist + 14.0f, 25.0f);
    CollisionPoly* poly;
    Vec3f hit;

    if (!IsFree(play, &from, &to, &hit)) {
        return false;
    }
    to = Ahead(&sExec.floorPos, yaw, dist, 25.0f);
    return fabsf(BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &to) - sExec.floorPos.y) < 22.0f;
}

static Vec3f GetVictimPoint(f32 up) {
    Vec3f pos = sExec.bodyPos;

    AddScaled(&pos, &sExec.bodyUp, up);
    return pos;
}

// ---- What happens to them ----

static void PlayVoice(Player* player, u16 sfxId) {
    AudioSfx_PlaySfx(sfxId + player->ageProperties->voiceSfxIdOffset, &player->actor.projectedPos, 4,
                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

static void Freeze(PlayState* play, const HitKey* hit) {
    if ((hit->freeze >= 1.0f) && !FreezeFrames_OnStrike(play, sExec.victim, (s32)hit->freeze)) {
        sExec.hitStop = 1;
    }
}

// They are dead, and from now on their body does the rest.
static void Release(PlayState* play, Player* player, DeathType deathType, f32 speed, f32 up) {
    Actor* victim = sExec.victim;

    if (sExec.isReleased) {
        return;
    }
    sExec.isReleased = true;
    Reactions_DieAs(play, player, victim, deathType);
    victim->world.rot.y = sExec.yaw;
    victim->speed = speed;
    victim->velocity.y = up;
    Reactions_AlarmLater(victim);
}

static void Destroy(PlayState* play, Player* player, const HitKey* hit, const Vec3f* middle) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    Vec3f at = *middle;
    Vec3f ground = *middle;
    s32 isGentle = hit->power < 0.2f;

    ground.y = GetFloorBelow(play, &ground);
    if (isGentle) {
        // They just fall apart where they stand.
        OWN->pose.isGentle = true;
        Release(play, player, DEATH_FALL_BACK, 0.0f, 0.0f);
        if (Dismember_IsEnabled()) {
            data->severRequest = SEVER_ALL;
        }
    } else {
        Release(play, player, DEATH_BLOWN_AWAY, 2.0f, 4.0f);
        Corpse_Smash(play, victim);
    }
    if (hit->type == HIT_ASH) {
        static Color_RGBA8 sPrim = { 50, 48, 45, 190 };
        static Color_RGBA8 sEnv = { 15, 14, 13, 190 };
        s32 i;

        data->charred = 1.0f;
        data->burnTimer = 1; // Still counts as burning
        for (i = 0; i < 9; i++) {
            Vec3f pos = at;
            Vec3f velocity;
            Vec3f accel = { 0.0f, 0.12f, 0.0f };

            pos.x += Rand_CenteredFloat(22.0f);
            pos.y += Rand_CenteredFloat(30.0f);
            pos.z += Rand_CenteredFloat(22.0f);
            velocity.x = Rand_CenteredFloat(3.0f);
            velocity.y = Rand_ZeroOne() * 1.5f;
            velocity.z = Rand_CenteredFloat(3.0f);
            func_800B0EB0(play, &pos, &velocity, &accel, &sPrim, &sEnv, 130, 25, 22);
        }
        return;
    }
    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    if (data->canBleed) {
        Blood_SpawnHit(play, &at);
        Splatter_Spray(&at, isGentle ? 26 : 60, isGentle ? 5.0f : 14.0f, isGentle ? 3.0f : 9.0f, 10.0f);
        Splatter_ChunksOf(victim, &at, isGentle ? 5 : 12, isGentle ? 3.0f : 8.0f);
        Splatter_Pool(play, &ground, 32.0f);
        Bloody_Splash(&at, isGentle ? 2 : 5, 1.1f);
    }
}

// Something comes off, and they don't fall yet.
static void TakeOff(PlayState* play, const HitKey* hit, Vec3f* at) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    s32 parts = (s32)hit->parts;
    s32 isHead = parts == PART_HEAD;
    s32 isUp = sExec.move == MOVE_CHIN;

    if (Dismember_IsEnabled()) {
        data->severRequest = isHead                                                 ? SEVER_HEAD_BURST
                             : ((parts == PART_ARM_A) || (parts == PART_ARM_B)) ? SEVER_ARM
                                                                                    : SEVER_HALF;
    }
    Actor_PlaySfx(victim, NA_SE_EN_CUTBODY);
    if (!data->canBleed) {
        return;
    }
    if (isHead) {
        if (data->headFrame != 0) {
            *at = data->headPos;
        }
        Splatter_ChunksOf(victim, at, isUp ? 20 : 14, isUp ? 11.0f : 9.0f);
        Splatter_Spray(at, 26, 12.0f, 9.0f, 9.0f);
        if (isUp) {
            Splatter_Spray(at, 26, 5.0f, 19.0f, 9.0f);
        } else {
            Splatter_Jet(at, sExec.yaw, 14, 15.0f, 4.0f, 10.0f);
        }
        Bloody_Splash(at, 4, 1.1f);
    } else {
        Splatter_Spray(at, 22, 11.0f, 5.0f, 9.0f);
        Splatter_Jet(at, sExec.yaw, 12, 12.0f, 4.0f, 9.0f);
        Bloody_Splash(at, 2, 1.0f);
    }
}

static void MoveLob(Shown* shown, const Vec3f* pos) {
    Vec3f back = shown->lobPos;

    AddScaled(&back, pos, -1.0f);
    shown->isFlying = (Normalize(&back) >= 3.0f) && shown->hasLob;
    if (!shown->isFlying) {
        // Nose down
        back.x = back.z = 0.0f;
        back.y = 1.0f;
    }
    shown->hasLob = true;
    shown->lobPos = *pos;
    shown->lobBack = back;
}

// Up, and down again into their hands
static void UpdateLob(PlayState* play) {
    NpcData* data = GetNpcData(sExec.victim);
    f32 k = CLAMP((sExec.frame - LOB_START) / (f32)(LOB_END - LOB_START), 0.0f, 1.0f);
    f32 height = MIN(LOB_HEIGHT, sExec.room - 90.0f);
    Vec3f pos = GetVictimPoint(sExec.bodyHeight);

    if ((data->headFrame != 0) && ((play->gameplayFrames - data->headFrame) <= 3)) {
        pos = data->headPos;
        AddScaled(&pos, &sExec.bodyUp, sExec.bodyHeight * 0.09f);
    }
    pos = Between(&sExec.lobFrom, &pos, k);
    pos.y += 4.0f * height * k * (1.0f - k);
    MoveLob(OWN, &pos);
}

static void Strike(PlayState* play, Player* player, const HitKey* hit) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    f32 size = sExec.bodyHeight / MODEL_HEIGHT;
    Vec3f middle = GetVictimPoint(sExec.bodyHeight * 0.5f);
    Vec3f at = middle;
    s32 type = (s32)hit->type;
    s32 isAk = sMoves[sExec.move].gun == GUN_AK;

    if (hit->height >= 0.0f) {
        at.y = sExec.bodyPos.y + (hit->height * size);
    }
    if (type == HIT_FLOOR) {
        // Next to their feet
        Vec3f offset = { 0.0f, 0.0f, 0.0f };

        offset.x = hit->height;
        offset.z = Rand_CenteredFloat(7.0f) - 2.0f;
        at = TurnToWorld(&offset);
        AddScaled(&at, &sExec.bodyPos, 1.0f);
        at.y = GetFloorBelow(play, &at);
        Guns_PlayShot(play, player);
        OWN->shots++;
        Guns_HitFloor(play, &at);
        if ((sExec.nextHit % 4) == 1) {
            Reactions_CryHurt(victim);
        }
        return;
    }
    if ((type == HIT_SHOT) || (type == HIT_THUNK) || (type == HIT_LOB)) {
        Guns_PlayShot(play, player);
        OWN->shots++;
    }
    if (type == HIT_LOB) {
        sExec.lobFrom = Guns_GetMuzzle(play);
        MoveLob(OWN, &sExec.lobFrom);
    }
    if (!sExec.isReleased) {
        switch (type) {
            case HIT_CATCH:
                Actor_PlaySfx(victim, NA_SE_PL_CATCH_BOOMERANG);
                break;
            case HIT_KICK:
            case HIT_THUNK: {
                Vec3f near = Ahead(&at, sExec.yaw, -6.0f, 0.0f);

                EffectSsHitmark_SpawnCustomScale(play, 0, 260, &near);
                Actor_PlaySfx(victim, NA_SE_IT_HAMMER_HIT);
                Reactions_CryHurt(victim);
                ModCamera_Shake(play, 5, 3, 150, 8);
                Rumble_Request(0.0f, 200, 10, 100);
                if (data->canBleed) {
                    Blood_SpawnHit(play, &at);
                }
                OWN->hasGrenade |= type == HIT_THUNK;
                break;
            }
            case HIT_SHOT:
                if (hit->parts == 0.0f) {
                    if (data->canBleed) {
                        Vec3f dir = { 0.0f, 0.0f, 1.0f };

                        dir = TurnToWorld(&dir);
                        Blood_SpawnHit(play, &at);
                        Splatter_Jet(&at, sExec.yaw, isAk ? 4 : 8, isAk ? 8.0f : 12.0f, 2.5f, 7.0f);
                        if (!isAk || ((sExec.nextHit % 3) == 0)) {
                            Splatter_Exit(play, &at, &dir, isAk ? 0.5f : 0.9f, Flesh_GetType(victim) == FLESH_WOOD);
                        }
                    }
                    if ((sExec.nextHit % 4) == 1) {
                        Reactions_CryHurt(victim);
                    }
                }
                break;
            case HIT_POKE:
                Actor_PlaySfx(victim, NA_SE_PL_BODY_HIT);
                if (hit->parts == 0.0f) {
                    Release(play, player, DEATH_FALL_BACK, 1.5f, 0.0f);
                }
                break;
            default:
                break;
        }
        if ((s32)hit->parts == PART_ALL) {
            Destroy(play, player, hit, &middle);
        } else if (hit->parts != 0.0f) {
            TakeOff(play, hit, &at);
        }
        if (type == HIT_BOOM) {
            OWN->hasGrenade = OWN->hasLob = false;
            player->invincibilityTimer = -30;
            Guns_Explode(play, player, &middle);
            ModCamera_Shake(play, 16, 9, 500, 24);
            Rumble_Request(0.0f, 255, 24, 120);
        }
    }
    if (sExec.nextHit == 0) {
        Reactions_AlarmLater(victim);
    }
    Freeze(play, hit);
}

static void PlayMoveEffects(PlayState* play, Player* player, const MoveKey* key) {
    Actor* actor = &player->actor;
    s32 frame = sExec.frame;
    u16 step = NA_SE_PL_WALK_GROUND + player->floorSfxOffset;

    if ((key->pump > 0.6f) && (sExec.lastPump <= 0.6f)) {
        Guns_PlayPump(play);
    }
    sExec.lastPump = key->pump;
    if ((key->stride > 2.0f) && ((frame % 3) == 0)) {
        Player_PlaySfx(player, step);
    }
    switch (sExec.move) {
        case MOVE_NO_LOOK:
            if (frame == 4) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            } else if ((frame == 12) || (frame == 15) || (frame == 18) || (frame == 43) || (frame == 46)) {
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING);
            }
            if ((frame > 28) && (frame <= 40)) {
                // It smokes, until he blows that away.
                Guns_PuffSmoke(play, (frame > 36) ? 1.8f : 0.0f);
            }
            break;
        case MOVE_CHIN:
            if (frame == 5) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            }
            break;
        case MOVE_HALVES:
            if (frame == 35) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_N);
            }
            break;
        case MOVE_JUGGLE:
            if (frame == 5) {
                PlayVoice(player, NA_SE_VO_LI_SWORD_L);
                Actor_PlaySfx(actor, NA_SE_IT_SWORD_SWING_HARD);
            }
            break;
        case MOVE_DELIVERY:
            if (OWN->hasGrenade) {
                s32 every = (frame > 30) ? 2 : 5;

                OWN->isLit = (frame % every) < ((every + 1) / 2);
                if ((frame % every) == 0) {
                    Audio_PlaySfx(NA_SE_SY_WARNING_COUNT_N);
                }
                if (frame == 27) {
                    Reactions_CryHurt(sExec.victim);
                }
            }
            break;
        case MOVE_CANDLE:
            if ((frame >= FLAME_START) && (frame <= FLAME_END)) {
                Guns_PlayFlame(play, frame - FLAME_START);
            }
            if (frame == BURN_START) {
                Actor_PlaySfx(sExec.victim, NA_SE_EV_FLAME_IGNITION);
            }
            if (!sExec.isReleased && (frame >= BURN_START) && (((frame - BURN_START) % 15) == 1)) {
                Reactions_CryHurt(sExec.victim);
            }
            break;
        case MOVE_SKY:
            if (!OWN->hasLob) {
                break;
            }
            UpdateLob(play);
            if (frame > LOB_END) {
                OWN->isLit = frame & 1;
                if (OWN->isLit) {
                    Audio_PlaySfx(NA_SE_SY_WARNING_COUNT_N);
                }
            }
            break;
        default:
            break;
    }
}

// ---- Every update ----

static void Tell(const GunScene* scene) {
    Shown* own = OWN;
    VictimPose* pose = &own->pose;
    u32 words[SHOW_WORDS];

    if (!Link_CanSend()) {
        return;
    }
    if (scene == NULL) {
        bzero(words, sizeof(words));
        words[0] = 0xFF;
    } else {
        words[0] = scene->gun | (scene->isLeftClosed ? 0x100 : 0) | (scene->isRightClosed ? 0x200 : 0) |
                   (own->hasGrenade ? 0x400 : 0) | (own->isLit ? 0x800 : 0) | (pose->isGentle ? 0x1000 : 0) |
                   (own->hasLob ? 0x2000 : 0) |
                   ((u32)own->shots << 16);
        words[1] = Link_Word(scene->pos.x);
        words[2] = Link_Word(scene->pos.y);
        words[3] = Link_Word(scene->pos.z);
        words[4] = LINK_PACK((s16)(scene->x.x * 30000.0f), (s16)(scene->x.y * 30000.0f));
        words[5] = LINK_PACK((s16)(scene->x.z * 30000.0f), (s16)(scene->z.x * 30000.0f));
        words[6] = LINK_PACK((s16)(scene->z.y * 30000.0f), (s16)(scene->z.z * 30000.0f));
        words[7] = LINK_PACK((s16)(scene->scale * 8000.0f), (s16)(scene->pump * 8000.0f));
    }
    words[8] = own->key;
    words[9] = LINK_PACK((s16)(pose->stand * 8000.0f), (s16)(pose->limp * 8000.0f));
    words[10] = LINK_PACK((s16)(pose->struggle * 8000.0f), (s16)(pose->hands * 8000.0f));
    words[11] = LINK_PACK((s16)(pose->bend * 8000.0f), (s16)(pose->nod * 8000.0f));
    words[12] = LINK_PACK((s16)(pose->dance * 8000.0f), (s16)(pose->kneel * 8000.0f));
    words[13] = Link_Word(pose->dancePhase);
    words[14] = LINK_PACK((s16)(pose->fade * 8000.0f), (s16)(pose->hang.x * 8000.0f));
    words[15] = LINK_PACK((s16)(pose->hang.y * 8000.0f), (s16)(pose->hang.z * 8000.0f));
    words[16] = LINK_PACK((s16)(own->fire * 8000.0f), (s16)(own->charred * 8000.0f));
    words[17] = Link_Word(own->lobPos.x);
    words[18] = Link_Word(own->lobPos.y);
    words[19] = Link_Word(own->lobPos.z);
    Link_Send(LINK_GUN_MOVE, words, SHOW_WORDS);
}

static f32 Unpack(s16 value) {
    return value / 8000.0f;
}

void GunExec_OnLink(PlayState* play, s32 peer, u32* words, s32 size) {
    Player* friend = Link_GetFriend(peer);
    Shown* shown = &sShown[peer];
    GunScene scene;
    s32 isShot;
    u8 shots = words[0] >> 16;

    if ((size != SHOW_WORDS) || (friend == NULL)) {
        return;
    }
    if ((words[0] & 0xFF) >= GUN_MAX) {
        Guns_SeeScene(play, peer, NULL, NULL, false);
        shown->victim = NULL;
        shown->age = SHOW_AGE;
        return;
    }
    if ((shown->key != words[8]) || (shown->victim == NULL) || (shown->victim->update == NULL)) {
        bzero(shown, sizeof(*shown));
        shown->shots = shots;
        shown->key = words[8];
        shown->victim = Link_FindActor(play, words[8]);
        Dismember_ForgetPose(peer);
    }
    isShot = shots != shown->shots;
    shown->shots = shots;
    shown->age = 0;
    shown->hasGrenade = (words[0] & 0x400) != 0;
    shown->isLit = (words[0] & 0x800) != 0;
    shown->pose.isGentle = (words[0] & 0x1000) != 0;
    if (words[0] & 0x2000) {
        Vec3f* near = &friend->actor.world.pos;
        Vec3f pos;

        pos.x = CLAMP(Link_Float(words[17]), near->x - 400.0f, near->x + 400.0f);
        pos.y = CLAMP(Link_Float(words[18]), near->y - 400.0f, near->y + 400.0f);
        pos.z = CLAMP(Link_Float(words[19]), near->z - 400.0f, near->z + 400.0f);
        MoveLob(shown, &pos);
    } else {
        shown->hasLob = false;
    }

    bzero(&scene, sizeof(scene));
    scene.gun = words[0] & 0xFF;
    scene.isLeftClosed = (words[0] & 0x100) != 0;
    scene.isRightClosed = (words[0] & 0x200) != 0;
    scene.pos.x = CLAMP(Link_Float(words[1]), -200.0f, 200.0f);
    scene.pos.y = CLAMP(Link_Float(words[2]), -200.0f, 200.0f);
    scene.pos.z = CLAMP(Link_Float(words[3]), -200.0f, 200.0f);
    scene.x.x = LINK_HIGH(words[4]);
    scene.x.y = LINK_LOW(words[4]);
    scene.x.z = LINK_HIGH(words[5]);
    scene.z.x = LINK_LOW(words[5]);
    scene.z.y = LINK_HIGH(words[6]);
    scene.z.z = LINK_LOW(words[6]);
    Normalize(&scene.z);
    MakeSquare(&scene.x, &scene.z);
    scene.scale = CLAMP(Unpack(LINK_HIGH(words[7])), 0.1f, 3.0f);
    scene.pump = CLAMP(Unpack(LINK_LOW(words[7])), 0.0f, 1.0f);
    scene.mix = 1.0f;
    Guns_SeeScene(play, peer, &scene, &friend->actor.world.pos, isShot);

    shown->pose.stand = Unpack(LINK_HIGH(words[9]));
    shown->pose.limp = Unpack(LINK_LOW(words[9]));
    shown->pose.struggle = Unpack(LINK_HIGH(words[10]));
    shown->pose.hands = Unpack(LINK_LOW(words[10]));
    shown->pose.bend = Unpack(LINK_HIGH(words[11]));
    shown->pose.nod = Unpack(LINK_LOW(words[11]));
    shown->pose.dance = Unpack(LINK_HIGH(words[12]));
    shown->pose.kneel = Unpack(LINK_LOW(words[12]));
    shown->pose.dancePhase = CLAMP(Link_Float(words[13]), -100.0f, 100.0f);
    shown->pose.fade = Unpack(LINK_HIGH(words[14]));
    shown->pose.hang.x = Unpack(LINK_LOW(words[14]));
    shown->pose.hang.y = Unpack(LINK_HIGH(words[15]));
    shown->pose.hang.z = Unpack(LINK_LOW(words[15]));
    shown->fire = Unpack(LINK_HIGH(words[16]));
    shown->charred = Unpack(LINK_LOW(words[16]));
    if ((shown->victim != NULL) && (shown->fire > 0.0f) && (GetNpcData(shown->victim)->skelAnime != NULL)) {
        NpcData* data = GetNpcData(shown->victim);

        data->fire = shown->fire;
        data->charred = MAX(data->charred, shown->charred);
    }
}

static void UpdateVictim(PlayState* play) {
    Actor* victim = sExec.victim;
    NpcData* data = GetNpcData(victim);
    VictimPose* pose = &OWN->pose;
    Vec3f last = sExec.bodyPos;
    Vec3f pos;
    Vec3f move;
    BodyKey key;
    Frame turn;
    f32 blend = Since(6.0f);

    if (sExec.isReleased) {
        Math_StepToF(&pose->fade, 0.0f, FADE);
        OWN->fire = OWN->charred = 0.0f;
        return;
    }
    MixKeys((const f32*)sMoves[sExec.move].body, KEY_VALUES(BodyKey), sExec.frame, (f32*)&key);
    PoseVictim(&key, sExec.bodyHeight, &pos, &turn);
    data->tilt = data->sway = 0;
    data->lift = 0.0f;
    data->kneel = key.kneel + ((sExec.kneel - key.kneel) * (1.0f - blend));
    sExec.bodyPos = FromFloor(&pos);
    if (key.up < 10.0f) {
        sExec.bodyPos.y += GetFloorBelow(play, &sExec.bodyPos) - sExec.floorPos.y;
    }
    sExec.bodyUp = TurnToWorld(&turn.y);
    sExec.bodyFront = TurnToWorld(&turn.z);
    victim->world.pos = sExec.bodyPos;
    // From the way they were turned to where he wants them
    FrameToRot(&turn, (s16)((s16)(sExec.startYaw - (s16)(sExec.yaw + 0x8000)) * (1.0f - Since(4.0f))), &victim->shape.rot);
    victim->shape.yOffset = data->saved.yOffset;
    if (victim->scale.y > 0.0001f) {
        victim->shape.yOffset -= (sExec.bodyHeight * KNEEL_DEPTH * data->kneel) / victim->scale.y;
    }

    pose->stand = Since(5.0f) * 0.9f;
    pose->limp = key.limp;
    pose->struggle = key.struggle;
    pose->hands = key.hands;
    pose->bend = key.bend;
    pose->nod = key.nod;
    pose->dance = key.dance;
    pose->dancePhase = key.dancePhase;
    pose->kneel = data->kneel;
    pose->fade = 1.0f;
    // Limbs trail behind.
    pose->hang.x = pose->hang.z = 0.0f;
    pose->hang.y = -1.0f;
    if ((sExec.frame - sExec.start) > 1) {
        f32 speed;

        move = sExec.bodyPos;
        AddScaled(&move, &last, -1.0f);
        speed = Normalize(&move);
        AddScaled(&pose->hang, &move, -MIN(speed / 11.0f, 1.6f));
        Normalize(&pose->hang);
    }
    if ((sExec.move == MOVE_CANDLE) && (sExec.frame >= BURN_START)) {
        OWN->fire = data->fire = 1.0f;
        OWN->charred = data->charred = MAX(data->charred, CLAMP((sExec.frame - BURN_START) / 40.0f, 0.0f, 0.95f));
    }
}

static void UpdateLink(PlayState* play, Player* player, MoveKey* key, GunScene* scene) {
    const MoveData* move = &sMoves[sExec.move];
    Actor* actor = &player->actor;
    Vec3f pos;

    MixKeys((const f32*)move->keys, KEY_VALUES(MoveKey), sExec.frame, (f32*)key);
    if ((sExec.move == MOVE_DELIVERY) && (key->ahead < WALK_FROM)) {
        key->ahead = WALK_FROM + ((key->ahead - WALK_FROM) * sExec.walk);
        key->steps *= sExec.walk;
        key->stride *= MAX(sExec.walk, 0.6f);
    }
    Lib_MemCpy(sExec.joints, player->skelAnime.jointTable, sizeof(sExec.joints));
    PoseMove(move, sExec.frame, key, sExec.joints, &sExec.pose);
    pos = FromFloor(&sExec.pose.pos);
    pos.y += GetFloorBelow(play, &pos) - sExec.floorPos.y; // The floor isn't always flat.
    if ((sExec.frame - sExec.start) <= 1) {
        sExec.startPos = sExec.fromPos;
        AddScaled(&sExec.startPos, &pos, -1.0f);
    }
    AddScaled(&pos, &sExec.startPos, 1.0f - Since(5.0f));
    actor->world.pos = pos;
    FrameToRot(&sExec.pose.turn, 0, &actor->shape.rot);
    actor->world.rot.y = player->yaw = sExec.yaw;
    Actor_SetFocus(actor, 40.0f);

    bzero(scene, sizeof(*scene));
    scene->gun = move->gun;
    scene->pos = TurnOnly(&sExec.pose.turn, &sExec.pose.gun);
    scene->pos = TurnToWorld(&scene->pos);
    scene->x = TurnOnly(&sExec.pose.turn, &sExec.pose.gunTurn.x);
    scene->x = TurnToWorld(&scene->x);
    scene->z = TurnOnly(&sExec.pose.turn, &sExec.pose.gunTurn.z);
    scene->z = TurnToWorld(&scene->z);
    scene->scale = sExec.pose.scale;
    scene->pump = (move->gun == GUN_SHOTGUN) ? key->pump : sExec.pose.kick;
    scene->isLeftClosed = MAX(key->support, key->hammer) > 0.5f;
    scene->isRightClosed = key->stow < 0.5f;
    scene->mix = Since(4.0f);
}

static void UpdateCamera(PlayState* play) {
    const CameraSpot* spot = &sCameras[sExec.move];
    s16 yaw = sExec.yaw + (s16)(s32)(spot->angle * sExec.cameraSide * (32768.0f / 180.0f));
    f32 ahead = spot->ahead;
    f32 height = spot->height;
    Vec3f at;
    Vec3f eye;
    f32 k = 0.3f + (0.25f * Since(8.0f));

    if (sExec.move == MOVE_CHIN) {
        height += (sExec.frame > 23) ? 6.0f : 0.0f;
    } else if (sExec.move == MOVE_JUGGLE) {
        height += CLAMP((sExec.bodyPos.y - sExec.floorPos.y) * 0.35f, 0.0f, 24.0f);
    } else if (sExec.move == MOVE_DELIVERY) {
        ahead -= CLAMP((sExec.frame - 28) * 0.6f, 0.0f, 16.0f) * sExec.walk;
    } else if ((sExec.move == MOVE_SKY) && (sExec.frame > LOB_START) && (sExec.frame < 40)) {
        height += 12.0f;
    }
    at = Ahead(&sExec.floorPos, sExec.yaw, ahead, height);
    eye = Ahead(&at, yaw, spot->dist * Math_CosF(CAMERA_PITCH), spot->dist * Math_SinF(CAMERA_PITCH));
    if ((sExec.frame - sExec.start) <= 1) {
        Camera* camera = GET_ACTIVE_CAM(play);

        if (sExec.at.x == 0.0f) {
            sExec.at = camera->at;
            sExec.eye = camera->eye;
        }
    }
    sExec.at = Between(&sExec.at, &at, k);
    sExec.eye = Between(&sExec.eye, &eye, k);
    ModCamera_Set(play, &sExec.at, &sExec.eye, 42.0f);
}

void GunExec_Pose(Vec3s* joints) {
    const FaceKey* faces = sFaces[sExec.move];
    f32 part = Since(3.0f);
    s16* look;
    s32 face = 0;
    s32 i;

    if ((sExec.victim == NULL) || (sExec.frame <= sExec.start)) {
        return;
    }
    joints[JOINT_ROOT_POS].x += (s16)((sExec.joints[JOINT_ROOT_POS].x - joints[JOINT_ROOT_POS].x) * part);
    joints[JOINT_ROOT_POS].y += (s16)((sExec.joints[JOINT_ROOT_POS].y - joints[JOINT_ROOT_POS].y) * part);
    joints[JOINT_ROOT_POS].z += (s16)((sExec.joints[JOINT_ROOT_POS].z - joints[JOINT_ROOT_POS].z) * part);
    for (i = JOINT_ROOT; i <= JOINT_RIGHT_HAND; i++) {
        if ((i != JOINT_HAT) && (i != JOINT_COLLAR)) {
            BlendJoint(&joints[i], &sExec.joints[i], part);
        }
    }
    for (i = 1; (i < FACES) && (faces[i].t != 0); i++) {
        if (sExec.frame >= faces[i].t) {
            face = i;
        }
    }
    look = &GET_APPEARANCE_FROM_JOINT_TABLE(joints);
    *look = (*look & 0xFF00) | ((faces[face].mouth + 1) << 4) | (faces[face].eyes + 1);
}

static void Finish(PlayState* play, Player* player) {
    Actor* victim = sExec.victim;
    s16 turned = (sExec.pose.turn.z.z < 0.0f) ? 0x8000 : 0;

    if (!sExec.isReleased) { // Something came in between.
        player->actor.world.pos = sExec.fromPos;
        turned = 0;
        if (victim->update != NULL) {
            NpcData* data = GetNpcData(victim);

            victim->world.pos = sExec.floorPos;
            victim->shape.yOffset = data->saved.yOffset;
            data->kneel = 0.0f;
            Reactions_DieAs(play, player, victim, DEATH_FALL_BACK);
        }
    }
    sExec.victim = NULL;
    OWN->victim = NULL;
    Tell(NULL);
    Guns_SetScene(NULL);
    player->actor.update = sExec.playerUpdate;
    player->actor.shape.rot.x = player->actor.shape.rot.z = 0;
    player->actor.shape.rot.y = player->actor.world.rot.y = player->yaw = sExec.yaw + turned;
    player->actor.prevPos = player->actor.world.pos;
    player->invincibilityTimer = -12;
    func_8085B384(player, play); // Stand idle
    ModCamera_End(play);
}

static void GunExec_PlayerUpdate(Actor* thisx, PlayState* play) {
    Player* player = (Player*)thisx;
    const MoveData* move = &sMoves[sExec.move];
    MoveKey key;
    GunScene scene;

    if (sExec.victim == NULL) {
        thisx->update = sExec.playerUpdate;
        return;
    }
    if ((sExec.victim->update == NULL) || (play->csCtx.state != CS_STATE_IDLE) ||
        (CutsceneManager_GetCurrentCsId() != CS_ID_NONE) || (play->transitionTrigger != TRANS_TRIGGER_OFF)) {
        Finish(play, player);
        return;
    }
    if (sExec.hitStop > 0) {
        sExec.hitStop--;
        UpdateCamera(play);
        return;
    }
    sExec.frame++;
    PlayerAnimation_Update(play, &player->skelAnime);
    UpdateLink(play, player, &key, &scene);
    Guns_SetScene(&scene);
    UpdateVictim(play);
    PlayMoveEffects(play, player, &key);
    while ((sExec.nextHit < move->hitCount) && (sExec.frame >= move->hits[sExec.nextHit].t)) {
        Strike(play, player, &move->hits[sExec.nextHit]);
        sExec.nextHit++;
    }
    if (sExec.frame == sNeeds[sExec.move].release) {
        Release(play, player, DEATH_FALL_BACK, 1.5f, 0.0f);
    }
    Tell(&scene);
    UpdateCamera(play);
    if (sExec.frame >= move->length) {
        Finish(play, player);
    }
}

// ---- How it starts ----

static s32 IsReady(PlayState* play, Player* player, Actor* actor) {
    NpcData* data;

    if (!IsAttackable(actor, player) || (actor->category == ACTORCAT_PLAYER) || (actor->xzDistToPlayer > REACH) ||
        (fabsf(actor->playerHeightRel) > 25.0f) ||
        (ABS_ALT((s16)(actor->yawTowardsPlayer + 0x8000 - player->actor.shape.rot.y)) > FACING)) {
        return false;
    }
    data = GetNpcData(actor);
    if ((data->state == NPC_STATE_DYING) || (data->state == NPC_STATE_EXECUTED) || (data->burnTimer > 0) ||
        (data->bomberDraw != NULL) || (data->pieceCount > 1) || data->isHalved || (actor->id == ACTOR_EN_KAKASI) ||
        Sprout_IsHost(actor) || Sprout_IsSprout(actor)) {
        return false;
    }
    if (data->state != NPC_STATE_DOWNED) {
        // Guards don't let him do that before they are hurt.
        if (Guard_IsGuard(actor) && Guard_IsEnabled() &&
            (data->damageTaken < (s32)((GET_SETTING(double, "npc_health") + 1.0) * 0.5))) {
            return false;
        }
        if ((data->skelAnime == NULL) && !Reactions_IsLiving(actor)) {
            return false;
        }
    }
    return true;
}

static Actor* FindVictim(PlayState* play, Player* player) {
    static const u8 sCategories[] = { ACTORCAT_NPC, ACTORCAT_ENEMY, ACTORCAT_PROP, ACTORCAT_MISC, ACTORCAT_ITEMACTION };
    Actor* nearest = NULL;
    f32 best = REACH * 3.0f;
    u32 i;

    if (!Execution_IsEnabled() || Execution_IsActive() || Vehicle_IsDriving() || Vehicle_IsShooter() || !CanBeKilled() ||
        (player->transformation != PLAYER_FORM_HUMAN) || !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) ||
        (player->rideActor != NULL) || (player->actor.depthInWater > 20.0f) || !IsSafeToAttack(play, player)) {
        return NULL;
    }
    for (i = 0; i < ARRAY_COUNT(sCategories); i++) {
        Actor* actor = play->actorCtx.actorLists[sCategories[i]].first;

        for (; actor != NULL; actor = actor->next) {
            // A dog that walks by doesn't come before a person.
            f32 dist = actor->xzDistToPlayer + (Reactions_HasHands(actor) ? 0.0f : REACH);

            if ((dist < best) && IsReady(play, player, actor)) {
                best = dist;
                nearest = actor;
            }
        }
    }
    return nearest;
}

static f32 GetHeight(PlayState* play, Actor* victim) {
    NpcData* data = GetNpcData(victim);
    s32 i;

    if (data->state == NPC_STATE_DOWNED) {
        return data->dimHeight;
    }
    for (i = 0; i < play->colChkCtx.colOCCount; i++) {
        Collider* col = play->colChkCtx.colOC[i];

        if ((col != NULL) && (col->actor == victim) && (col->shape == COLSHAPE_CYLINDER)) {
            return ((ColliderCylinder*)col)->dim.height;
        }
    }
    return MODEL_HEIGHT;
}

static u32 GetMoves(PlayState* play, Actor* victim, s32 gun, s32 ammo) {
    Vec3f from = Ahead(&sExec.floorPos, 0, 0.0f, 30.0f);
    Vec3f to = Ahead(&sExec.floorPos, 0, 0.0f, 400.0f);
    Vec3f hit;
    f32 room = IsFree(play, &from, &to, &hit) ? 400.0f : (hit.y - sExec.floorPos.y);
    u32 possible = 0;
    s32 i;
    s32 k;

    sExec.room = room;
    for (i = 0; i < MOVE_MAX; i++) {
        const MoveNeeds* needs = &sNeeds[i];

        if ((sMoves[i].gun != gun) || (i == sLastMove) || (ammo < needs->bullets) || (room < needs->room) || !HasRoom(play, 0, needs->behind) ||
            ((i == MOVE_SKY) && !Reactions_HasHands(victim)) || // Needs hands to catch it with
            // Children and the like can't be cut in half.
            ((i == MOVE_HALVES) && (!Dismember_IsEnabled() || (GetHeight(play, victim) < 45.0f)))) {
            continue;
        }
        for (k = 0; (needs->around > 0.0f) && (k < 4); k++) {
            if (!HasRoom(play, k * 0x4000, needs->around)) {
                break;
            }
        }
        if ((needs->around > 0.0f) && (k < 4)) {
            continue;
        }
        possible |= 1 << i;
    }
    return possible;
}

// How much is in the way of the camera when it films from this side
static s32 GetViewBlock(PlayState* play, Actor* victim, Move move, s32 side) {
    static const u8 sCategories[] = { ACTORCAT_NPC, ACTORCAT_ENEMY, ACTORCAT_PLAYER, ACTORCAT_BG };
    s16 yaw = sExec.yaw + (s16)(s32)(sCameras[move].angle * side * (32768.0f / 180.0f));
    f32 dist = sCameras[move].dist;
    Vec3f from = Ahead(&sExec.floorPos, 0, 0.0f, 40.0f);
    Vec3f to = Ahead(&from, yaw, dist, dist * CAMERA_PITCH);
    Vec3f hit;
    s32 count = IsFree(play, &from, &to, &hit) ? 0 : 100;
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sCategories); i++) {
        Actor* actor = play->actorCtx.actorLists[sCategories[i]].first;

        for (; actor != NULL; actor = actor->next) {
            f32 x = actor->world.pos.x - from.x;
            f32 z = actor->world.pos.z - from.z;
            f32 ahead = (x * Math_SinS(yaw)) + (z * Math_CosS(yaw));
            f32 aside = fabsf((x * Math_CosS(yaw)) - (z * Math_SinS(yaw)));

            if ((actor == victim) || (actor == &GET_PLAYER(play)->actor) || (actor->update == NULL) || (actor->draw == NULL) ||
                (fabsf(actor->world.pos.y - sExec.floorPos.y) > 80.0f)) {
                continue;
            }
            // Someone right in front of the camera hides the most.
            if ((ahead > 30.0f) && (ahead < (dist + 25.0f)) && (aside < 55.0f)) {
                count += (ahead > (dist * 0.5f)) ? 3 : 1;
            }
        }
    }
    return count;
}

static void FindPlaces(PlayState* play, Actor* victim) {
    CollisionPoly* poly;
    Vec3f from;
    f32 floorY;

    sExec.yaw = victim->yawTowardsPlayer + 0x8000;
    sExec.floorPos = victim->world.pos;
    from = Ahead(&sExec.floorPos, 0, 0.0f, 20.0f);
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &from);
    if (fabsf(floorY - sExec.floorPos.y) < 20.0f) {
        sExec.floorPos.y = floorY;
    }
}

s32 GunExec_CanStart(PlayState* play, Player* player, s32 gun, s32 ammo) {
    Actor* victim = FindVictim(play, player);

    if (victim == NULL) {
        return false;
    }
    FindPlaces(play, victim);
    return GetMoves(play, victim, gun, ammo) != 0;
}

s32 GunExec_TryStart(PlayState* play, Player* player, s32 gun, s32 ammo) {
    PlayerAnimationHeader* idle;
    Actor* victim = FindVictim(play, player);
    NpcData* data;
    u32 possible;
    s32 isDowned;

    if (victim == NULL) {
        return false;
    }
    data = GetNpcData(victim);
    isDowned = data->state == NPC_STATE_DOWNED;
    bzero(&sExec, sizeof(sExec));
    FindPlaces(play, victim);
    possible = GetMoves(play, victim, gun, ammo);
    if (possible == 0) {
        return false;
    }
    if (!isDowned) {
        if (!Reactions_TakeOver(play, victim, NULL)) {
            return false;
        }
        if (!Reactions_CanBeDowned(data)) {
            Reactions_Panic(play, victim); // Too big for it, or flying
            return false;
        }
        data->kneel = 0.0f;
        Wanted_AddCrime(victim, false);
    }
    sExec.move = Variety_Pick(&sStyles[gun], possible);
    Variety_Use(&sStyles[gun], sExec.move);
    sLastMove = sExec.move;
    sExec.frame = sExec.start = isDowned ? sNeeds[sExec.move].skip : 0;
    while ((sExec.nextHit < sMoves[sExec.move].hitCount) && (sMoves[sExec.move].hits[sExec.nextHit].t <= sExec.start)) {
        sExec.nextHit++;
    }
    sExec.playerUpdate = player->actor.update;
    sExec.startYaw = victim->shape.rot.y;
    sExec.bodyHeight = CLAMP(data->dimHeight, 25.0f, 75.0f);
    sExec.kneel = data->kneel;
    sExec.fromPos = player->actor.world.pos;
    sExec.bodyPos = sExec.floorPos;
    sExec.bodyUp.y = 1.0f;
    sExec.walk = HasRoom(play, 0, 108.0f) ? 1.0f : HasRoom(play, 0, 82.0f) ? 0.65f : 0.35f;
    sExec.cameraSide = (GetViewBlock(play, victim, sExec.move, 1) > GetViewBlock(play, victim, sExec.move, -1)) ? -1 : 1;

    bzero(OWN, sizeof(*OWN));
    OWN->victim = victim;
    OWN->key = Link_GetKey(victim);
    OWN->pose.hang.y = -1.0f;
    OWN->pose.kneel = data->kneel;
    OWN->pose.fade = 1.0f;
    Dismember_ForgetPose(LINK_PEERS);

    sExec.victim = victim;
    data->state = NPC_STATE_EXECUTED;
    data->wasHit = true;
    victim->speed = 0.0f;
    victim->velocity.x = victim->velocity.y = victim->velocity.z = 0.0f;
    DetachNpcFromPlayer(player, victim);
    if (player->focusActor != NULL) {
        Player_ReleaseLockOn(player);
    }
    func_8082DC38(player);
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
    player->skelAnime.movementFlags = 0;
    player->actor.update = GunExec_PlayerUpdate;
    idle = Player_GetIdleAnim(player);
    PlayerAnimation_Change(play, &player->skelAnime, idle, 1.0f, 0.0f, Animation_GetLastFrame(idle), ANIMMODE_LOOP, -4.0f);
    ModCamera_Start(play);
    return true;
}

// ---- What there is to see ----

void GunExec_PostUpdate(PlayState* play) {
    static Color_RGBA8 sPrim = { 200, 200, 200, 110 };
    static Color_RGBA8 sEnv = { 130, 130, 130, 110 };
    static Vec3f sRise = { 0.0f, 0.1f, 0.0f };
    static Vec3f sStill;
    s32 i;

    if (Execution_IsActive() && !GunExec_IsActive()) {
        sLastMove = -1;
    }
    for (i = 0; i <= LINK_PEERS; i++) {
        Shown* shown = &sShown[i];

        if ((shown->victim != NULL) && shown->hasLob && shown->isFlying) {
            func_800B0EB0(play, &shown->lobPos, &sStill, &sRise, &sPrim, &sEnv, 40, 12, 12);
        }
        if (i == LINK_PEERS) {
            break; // The rest is about the other players.
        }
        if (shown->victim == NULL) {
            continue;
        }
        if ((++shown->age > SHOW_AGE) || (shown->victim->update == NULL)) {
            shown->victim = NULL;
            Guns_SeeScene(play, i, NULL, NULL, false);
        }
    }
}

// The grenade that is stuck in someone
void GunExec_Draw(PlayState* play) {
    s32 i;

    for (i = 0; i <= LINK_PEERS; i++) {
        Shown* shown = &sShown[i];
        NpcData* data;
        Vec3f up = { 0.0f, 1.0f, 0.0f };
        Vec3f front = { 0.0f, 0.0f, 1.0f };
        Vec3f pos;
        f32 size;

        if ((shown->victim != NULL) && shown->hasLob) {
            Guns_DrawStuckGrenade(play, &shown->lobPos, &shown->lobBack, shown->isLit);
        }
        if (!shown->hasGrenade || (shown->victim == NULL) || (shown->victim->update == NULL)) {
            continue;
        }
        data = GetNpcData(shown->victim);
        size = CLAMP(data->dimHeight, 25.0f, 75.0f) / MODEL_HEIGHT;
        Matrix_Push();
        Matrix_RotateYS(shown->victim->shape.rot.y, MTXMODE_NEW);
        Matrix_RotateXS(shown->victim->shape.rot.x, MTXMODE_APPLY);
        Matrix_RotateZS(shown->victim->shape.rot.z, MTXMODE_APPLY);
        Matrix_MultVec3f(&up, &pos);
        up = pos;
        Matrix_MultVec3f(&front, &pos);
        front = pos;
        Matrix_Pop();
        pos = shown->victim->world.pos;
        AddScaled(&pos, &up, (36.0f - (3.0f * shown->pose.bend)) * size);
        AddScaled(&pos, &front, (6.5f + (4.0f * shown->pose.bend)) * size);
        Guns_DrawStuckGrenade(play, &pos, &front, shown->isLit);
    }
}
