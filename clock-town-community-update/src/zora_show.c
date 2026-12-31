#include "zora_show.h"
#include "base.h"
#include "gun_sound.h"
#include "link.h"
#include "vehicle_body.h"

extern Gfx object_link_zora_DL_00E2A0[]; // His guitar

#define GUITAR_NECK -1100.0f // What is on this side of it is what stays in his hands.
#define SHARDS 6             // Of the rest
#define PARTS (SHARDS + 1)   // The last one is the neck.
#define NECK SHARDS
#define PART_GFX 190 // The whole guitar has 123, and some of them become two.
#define SHARD_LIFE 70
#define SHOW_AGE 15 // Updates without hearing anything
#define SHOW_SHORT 2
#define SHOW_WORDS 18
#define BOLTS 7
#define BOLT_PARTS 4

typedef struct {
    Vec3f pos;
    Vec3f velocity;
    Vec3s rot;
    Vec3s turn;
    s16 life;
} Shard;

typedef struct {
    ZoraShow show;
    s16 age;
    s16 sentAge;
    u32 frame;
    MtxF guitarMtx;
    Shard shards[PARTS];
} Owner;

static Owner sOwners[LINK_PEERS + 1]; // The last one is our own.
static Gfx sParts[PARTS][PART_GFX];
static Vec3f sPartMiddle[PARTS];
static s32 sHasParts;
static s32 sIsScaled;
static LightInfo sLightInfo;
static LightNode* sLight;

#define OWNER(peer) (&sOwners[((peer) < 0) ? LINK_PEERS : (peer)])

void ZoraShow_Reset(void) {
    bzero(sOwners, sizeof(sOwners));
    sIsScaled = false;
    sLight = NULL; // Goes with the area
}

// ---- The fins ----

// The game makes them small unless he throws them.
void ZoraShow_BeforeLimb(s32 limbIndex, s32 peer) {
    f32 fins = OWNER(peer)->show.fins;
    f32 open = MIN(fins, 1.0f);
    f32 more = MAX(fins - 1.0f, 0.0f);

    sIsScaled = (fins > 0.01f) && ((limbIndex == PLAYER_LIMB_LEFT_FOREARM) || (limbIndex == PLAYER_LIMB_RIGHT_FOREARM));
    if (sIsScaled) {
        Matrix_Push();
        Matrix_Scale((0.4f + (0.6f * open) + (0.25f * more)) / 0.4f, (0.6f + (0.4f * open) + (0.5f * more)) / 0.6f,
                     (0.7f + (0.3f * open)) / 0.7f, MTXMODE_APPLY);
    }
}

void ZoraShow_AfterLimb(void) {
    if (sIsScaled) {
        sIsScaled = false;
        Matrix_Pop();
    }
}

// ---- The guitar ----

static s32 GetPart(const Vec3f* middle) {
    s32 along;

    if (middle->x >= GUITAR_NECK) {
        return NECK;
    }
    along = (s32)((GUITAR_NECK - middle->x) / 980.0f);
    return (CLAMP(along, 0, 2) * 2) + (middle->y > 0.0f ? 1 : 0);
}

// The model comes in one piece. These are copies of it that each draw only some of its triangles.
static void MakeParts(void) {
    Gfx* gfx = Lib_SegmentedToVirtual(object_link_zora_DL_00E2A0);
    Vec3f points[32];
    s32 counts[PARTS];
    s32 triangles[PARTS];
    s32 i;
    s32 k;
    s32 n;

    bzero(points, sizeof(points));
    bzero(counts, sizeof(counts));
    bzero(triangles, sizeof(triangles));
    bzero(sPartMiddle, sizeof(sPartMiddle));
    for (i = 0; i < (PART_GFX - 2); i++) {
        u32 w0 = gfx[i].words.w0;
        u32 w1 = gfx[i].words.w1;
        u32 command = w0 >> 24;

        if (command == G_ENDDL) {
            break;
        }
        if ((command == G_TRI1) || (command == G_TRI2)) {
            for (k = 0; k < ((command == G_TRI2) ? 2 : 1); k++) {
                u32 word = (k == 0) ? w0 : w1;
                Vec3f middle = { 0.0f, 0.0f, 0.0f };
                s32 part;

                for (n = 0; n < 3; n++) {
                    AddScaled(&middle, &points[((word >> (n * 8)) & 0xFF) / 2 % ARRAY_COUNT(points)], 1.0f / 3.0f);
                }
                part = GetPart(&middle);
                sParts[part][counts[part]].words.w0 = ((u32)G_TRI1 << 24) | (word & 0xFFFFFF);
                sParts[part][counts[part]].words.w1 = 0;
                // Two triangles can take the place of one command.
                if (counts[part] < (PART_GFX - 2)) {
                    counts[part]++;
                }
                AddScaled(&sPartMiddle[part], &middle, 1.0f);
                triangles[part]++;
            }
            continue;
        }
        if (command == G_VTX) {
            s32 count = (w0 >> 12) & 0xFF;
            s32 first = ((w0 & 0xFF) >> 1) - count;
            Vtx* vtx = Lib_SegmentedToVirtual((void*)w1);

            for (k = 0; k < count; k++) {
                if (((first + k) >= 0) && ((first + k) < ARRAY_COUNT(points))) {
                    points[first + k].x = vtx[k].v.ob[0];
                    points[first + k].y = vtx[k].v.ob[1];
                    points[first + k].z = vtx[k].v.ob[2];
                }
            }
        }
        for (k = 0; k < PARTS; k++) {
            sParts[k][counts[k]] = gfx[i];
            if (counts[k] < (PART_GFX - 2)) {
                counts[k]++;
            }
        }
    }
    for (k = 0; k < PARTS; k++) {
        sParts[k][counts[k]].words.w0 = (u32)G_ENDDL << 24;
        sParts[k][counts[k]].words.w1 = 0;
        if (triangles[k] > 0) {
            AddScaled(&sPartMiddle[k], &sPartMiddle[k], (1.0f / triangles[k]) - 1.0f);
        }
    }
    sHasParts = true;
}

static void FillMtx(MtxF* mtx, const Vec3f* pos, const Vec3f* x, const Vec3f* z, f32 scale) {
    Vec3f y = Cross(z, x);

    bzero(mtx, sizeof(*mtx));
    mtx->xx = x->x * scale;
    mtx->yx = x->y * scale;
    mtx->zx = x->z * scale;
    mtx->xy = y.x * scale;
    mtx->yy = y.y * scale;
    mtx->zy = y.z * scale;
    mtx->xz = z->x * scale;
    mtx->yz = z->y * scale;
    mtx->zz = z->z * scale;
    mtx->xw = pos->x;
    mtx->yw = pos->y;
    mtx->zw = pos->z;
    mtx->ww = 1.0f;
}

static void Launch(Owner* owner, s32 part, f32 x, f32 y, f32 z) {
    Shard* shard = &owner->shards[part];

    bzero(shard, sizeof(*shard));
    shard->life = SHARD_LIFE;
    Matrix_Push();
    Matrix_Put(&owner->guitarMtx);
    Matrix_MultVec3f(&sPartMiddle[part], &shard->pos);
    Matrix_Pop();
    Matrix_MtxFToYXZRot(&owner->guitarMtx, &shard->rot, true);
    shard->velocity.x = x;
    shard->velocity.y = y;
    shard->velocity.z = z;
    shard->turn.x = (s16)Rand_CenteredFloat(0x3000);
    shard->turn.y = (s16)Rand_CenteredFloat(0x2000);
    shard->turn.z = (s16)Rand_CenteredFloat(0x3000);
}

static void UpdateShards(Owner* owner, f32 floorY) {
    s32 i;

    for (i = 0; i < PARTS; i++) {
        Shard* shard = &owner->shards[i];

        if (shard->life <= 0) {
            continue;
        }
        shard->life--;
        shard->velocity.y -= 1.15f;
        AddScaled(&shard->pos, &shard->velocity, 1.0f);
        shard->rot.x += shard->turn.x;
        shard->rot.y += shard->turn.y;
        shard->rot.z += shard->turn.z;
        if ((shard->pos.y < (floorY + 2.5f)) && (shard->velocity.y < 0.0f)) {
            shard->pos.y = floorY + 2.5f;
            shard->velocity.x *= 0.55f;
            shard->velocity.y *= -0.3f;
            shard->velocity.z *= 0.55f;
            shard->turn.x /= 2;
            shard->turn.y /= 2;
            shard->turn.z /= 2;
            if (shard->velocity.y < 1.2f) {
                shard->velocity.y = 0.0f;
                shard->turn.x = shard->turn.y = shard->turn.z = 0;
            }
        }
    }
}

// How loud something is for someone who plays another part of it
static f32 GetNear(PlayState* play, const Vec3f* pos) {
    return CLAMP(1.1f - (Math_Vec3f_DistXYZ(&GET_PLAYER(play)->actor.world.pos, (Vec3f*)pos) / 900.0f), 0.0f, 1.0f);
}

static void Take(PlayState* play, s32 peer, const ZoraShow* show, const Vec3f* feet) {
    Owner* owner = OWNER(peer);
    GuitarState before = owner->show.guitar;
    f32 near = GetNear(play, feet);
    s32 i;

    owner->show = *show;
    owner->age = 0;
    if (show->guitar == before) {
        return;
    }
    if (show->guitar == GUITAR_BROKEN) {
        // It breaks where it is now, and not where it was drawn the last time.
        Vec3f pos = *feet;

        AddScaled(&pos, &show->guitarPos, 1.0f);
        FillMtx(&owner->guitarMtx, &pos, &show->guitarX, &show->guitarZ, 0.01f);
    }
    if (show->guitar == GUITAR_BROKEN) {
        if (near > 0.05f) {
            GunSound_PlayBeast(GUN_SOUND_GUITAR_BREAK, 1.0f, near, 0.0f);
        }
        for (i = 0; sHasParts && (i < SHARDS); i++) {
            Launch(owner, i, Rand_CenteredFloat(12.0f), 3.0f + (Rand_ZeroOne() * 6.0f), Rand_CenteredFloat(12.0f));
        }
    } else if ((show->guitar == GUITAR_NONE) && (before == GUITAR_BROKEN) && sHasParts) {
        Actor* actor = (peer < 0) ? &GET_PLAYER(play)->actor : (Link_GetFriend(peer) != NULL) ? &Link_GetFriend(peer)->actor : NULL;
        s16 yaw = (actor != NULL) ? actor->shape.rot.y : 0;

        Launch(owner, NECK, Math_SinS(yaw) * -5.0f, 6.0f, Math_CosS(yaw) * -5.0f); // Over his shoulder
    } else if ((show->guitar == GUITAR_WHOLE) && (near > 0.05f)) {
        GunSound_PlayBeast(GUN_SOUND_GUITAR_RIFF, 1.0f, near * 0.8f, 0.0f);
    }
}

static void PutVec(u32* words, const Vec3f* v) {
    words[0] = Link_Word(v->x);
    words[1] = Link_Word(v->y);
    words[2] = Link_Word(v->z);
}

static void GetVec(Vec3f* v, const u32* words) {
    v->x = CLAMP(Link_Float(words[0]), -500.0f, 500.0f);
    v->y = CLAMP(Link_Float(words[1]), -500.0f, 500.0f);
    v->z = CLAMP(Link_Float(words[2]), -500.0f, 500.0f);
}

void ZoraShow_Set(PlayState* play, const ZoraShow* show) {
    Owner* owner = OWNER(-1);
    s32 isLong = (show->guitar != GUITAR_NONE) || (show->power > 0.0f);
    s32 isNew = (show->guitar != owner->show.guitar) || (fabsf(show->fins - owner->show.fins) > 0.02f) ||
                ((show->power > 0.0f) != (owner->show.power > 0.0f));
    u32 words[SHOW_WORDS];

    Take(play, -1, show, &GET_PLAYER(play)->actor.world.pos);
    if (!Link_CanSend() || (!isLong && !isNew && (++owner->sentAge < 5))) {
        return;
    }
    owner->sentAge = 0;
    words[0] = show->guitar;
    words[1] = Link_Word(show->fins);
    if (isLong) {
        words[2] = Link_Word(show->power);
        PutVec(&words[3], &show->guitarPos);
        PutVec(&words[6], &show->guitarX);
        PutVec(&words[9], &show->guitarZ);
        PutVec(&words[12], &show->hand);
        PutVec(&words[15], &show->middle);
    }
    Link_Send(LINK_ZORA, words, isLong ? SHOW_WORDS : SHOW_SHORT);
}

void ZoraShow_End(PlayState* play) {
    static const ZoraShow sNothing;

    ZoraShow_Set(play, &sNothing);
    if (sLight != NULL) {
        LightContext_RemoveLight(play, &play->lightCtx, sLight);
        sLight = NULL;
    }
}

void ZoraShow_OnLink(PlayState* play, s32 peer, u32* words, s32 size) {
    Player* friend = Link_GetFriend(peer);
    ZoraShow show;

    if ((friend == NULL) || ((size != SHOW_WORDS) && (size != SHOW_SHORT)) || (words[0] > GUITAR_BROKEN)) {
        return;
    }
    bzero(&show, sizeof(show));
    show.guitar = words[0];
    show.fins = CLAMP(Link_Float(words[1]), 0.0f, 1.5f);
    show.grown = 1.0f;
    if (size == SHOW_WORDS) {
        show.power = CLAMP(Link_Float(words[2]), 0.0f, 1.0f);
        GetVec(&show.guitarPos, &words[3]);
        GetVec(&show.guitarX, &words[6]);
        GetVec(&show.guitarZ, &words[9]);
        GetVec(&show.hand, &words[12]);
        GetVec(&show.middle, &words[15]);
        Normalize(&show.guitarX);
        MakeSquare(&show.guitarZ, &show.guitarX);
    } else {
        show.guitar = GUITAR_NONE;
    }
    Take(play, peer, &show, &friend->actor.world.pos);
}

static void DrawGuitar(PlayState* play, Player* player, Owner* owner) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    s32 i;

    if (!sHasParts) {
        MakeParts();
    }
    OPEN_DISPS(gfxCtx);
    Matrix_Push();
    Gfx_SetupDL25_Opa(gfxCtx);
    if (owner->show.guitar != GUITAR_NONE) {
        Vec3f pos = player->actor.world.pos;

        AddScaled(&pos, &owner->show.guitarPos, 1.0f);
        FillMtx(&owner->guitarMtx, &pos, &owner->show.guitarX, &owner->show.guitarZ, 0.01f * MAX(owner->show.grown, 0.05f));
        Matrix_Put(&owner->guitarMtx);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++,
                       (owner->show.guitar == GUITAR_WHOLE) ? object_link_zora_DL_00E2A0 : sParts[NECK]);
    }
    for (i = 0; i < PARTS; i++) {
        Shard* shard = &owner->shards[i];
        f32 scale = 0.01f * MIN(shard->life / 10.0f, 1.0f); // Shrinks away in the end

        if (shard->life <= 0) {
            continue;
        }
        Matrix_SetTranslateRotateYXZ(shard->pos.x, shard->pos.y, shard->pos.z, &shard->rot);
        Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
        Matrix_Translate(-sPartMiddle[i].x, -sPartMiddle[i].y, -sPartMiddle[i].z, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, sParts[i]);
    }
    Matrix_Pop();
    CLOSE_DISPS(gfxCtx);
}

// ---- The electricity ----

static void DrawBolts(PlayState* play, Player* player, Owner* owner) {
    Vec3f hand = player->actor.world.pos;
    Vec3f middle = player->actor.world.pos;
    s32 count = 3 + (s32)(owner->show.power * (BOLTS - 3));
    s32 i;
    s32 k;

    AddScaled(&hand, &owner->show.hand, 1.0f);
    AddScaled(&middle, &owner->show.middle, 1.0f);
    Army_StartStreaks(play);
    for (i = 0; i < count; i++) {
        Vec3f from = hand;

        if ((i % 3) != 0) { // Out of their body instead of his hand
            from = middle;
            from.x += Rand_CenteredFloat(18.0f);
            from.y += Rand_CenteredFloat(52.0f);
            from.z += Rand_CenteredFloat(18.0f);
        }
        for (k = 0; k < BOLT_PARTS; k++) {
            Vec3f to = from;

            to.x += Rand_CenteredFloat(20.0f);
            to.y += Rand_CenteredFloat(20.0f);
            to.z += Rand_CenteredFloat(20.0f);
            Army_DrawStreak(play, &from, &to, 1.1f + (owner->show.power * 0.6f), 255);
            from = to;
        }
    }
    Army_EndStreaks(play);
}

static void Shine(PlayState* play, Player* player, Owner* owner) {
    Vec3f pos = player->actor.world.pos;
    s32 flicker = 150 + (s32)(Rand_ZeroOne() * 105.0f);

    AddScaled(&pos, &owner->show.middle, 1.0f);
    if (sLight == NULL) {
        sLight = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
    }
    Lights_PointNoGlowSetInfo(&sLightInfo, (s16)pos.x, (s16)pos.y, (s16)pos.z, flicker / 2, (flicker * 4) / 5, flicker,
                              (s16)(170.0f + (owner->show.power * 130.0f)));
}

void ZoraShow_Draw(PlayState* play, Player* player, s32 peer) {
    Owner* owner = OWNER(peer);
    s32 hasShards = false;
    s32 i;

    if (owner->frame != play->gameplayFrames) {
        owner->frame = play->gameplayFrames;
        if (play->actorCtx.freezeFlashTimer == 0) {
            UpdateShards(owner, player->actor.floorHeight);
            if (++owner->age > SHOW_AGE) {
                bzero(&owner->show, sizeof(owner->show));
            }
        }
    }
    for (i = 0; i < PARTS; i++) {
        hasShards |= owner->shards[i].life > 0;
    }
    if (player->transformation != PLAYER_FORM_ZORA) {
        // The guitar is part of his own model, which isn't loaded anymore.
        bzero(owner->shards, sizeof(owner->shards));
        bzero(&owner->show, sizeof(owner->show));
    } else {
        if (hasShards || (owner->show.guitar != GUITAR_NONE)) {
            DrawGuitar(play, player, owner);
        }
        if (owner->show.power > 0.0f) {
            DrawBolts(play, player, owner);
            Shine(play, player, owner);
            return;
        }
    }
    if ((sLight != NULL) && (peer < 0)) {
        LightContext_RemoveLight(play, &play->lightCtx, sLight);
        sLight = NULL;
    }
}
