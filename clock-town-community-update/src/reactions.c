#include "gun_executions.h"
#include "base.h"
#include "link.h"
#include "recompconfig.h"
#include "gun_sound.h"
#include "voice_data.h"
#include "segmented_address.h"
#include "libc64/os_malloc.h"

// What NPCs do when they get hurt: scream, run away, burn and fall over dead.
//
// While this happens the NPC's own update function is paused. If it survives, it walks back to where it was, everything
// is put back, and its own update function continues as if nothing happened.

#define PANIC_FRAMES 100
#define BURN_FRAMES 110
#define FIRE_FADE_FRAMES 70
#define RETURN_TIMEOUT 200
#define BODY_VANISH_FRAMES 140
#define MAX_OBJECT_OFFSET 0x40000
#define BLEED_OUT_FRAMES 200

typedef enum {
    VOICE_NONE,
    VOICE_OWN, // Has clips in the game
    VOICE_MAN,
    VOICE_BOY,
    VOICE_WOMAN,
    VOICE_GIRL,
    VOICE_OLD_WOMAN,
    VOICE_GORON,
    VOICE_ZORA,
    VOICE_DEKU,
    VOICE_DOG,
    VOICE_MONKEY,
    VOICE_BEAVER,
    VOICE_COW,
    VOICE_FROG,
} VoiceType;

typedef struct {
    s16 objectId;
    f32 playSpeed;
    u32 offset;
} RunAnimation;

// Running, or else walking or panicking, animations that are stored together with the NPC's own model.
static RunAnimation sRunAnimations[] = {
    { OBJECT_CS, 1.3f, 0x36B0 },       // Bombers
    { OBJECT_DAIKU, 1.3f, 0xC44 },     // Carpenters
    { OBJECT_BOJ, 1.3f, 0x11F84 },     // Townsmen and Sakon
    { OBJECT_AN1, 2.2f, 0x13048 },     // Anju
    { OBJECT_AND, 2.2f, 0xDA58 },      // Anju in her wedding dress
    { OBJECT_AOB, 2.0f, 0x6040 },      // Mamamu Yan
    { OBJECT_AZ, 2.2f, 0xC94C },       // Beavers
    { OBJECT_BBA, 2.2f, 0x6B10 },      // Bomb Shop owner's mother
    { OBJECT_DNQ, 1.3f, 0xAEB8 },      // Deku Princess
    { OBJECT_DNS, 1.3f, 0xFEC },       // King's Chamber guards
    { OBJECT_DNT, 2.2f, 0xB0B4 },      // Business Scrubs
    { OBJECT_DOG, 1.3f, 0x1BD8 },      // Dogs
    { OBJECT_GELDB, 1.3f, 0x1DFC },    // Pirates
    { OBJECT_GLA, 1.3f, 0x30C },       // Pirate guards
    { OBJECT_GK, 1.3f, 0xAE34 },       // Goron Elder's son
    { OBJECT_IN2, 2.2f, 0xAD18 },      // Gorman
    { OBJECT_JG, 2.2f, 0x9440 },       // Goron Elder
    { OBJECT_MA1, 1.3f, 0x7328 },      // Romani
    { OBJECT_MA2, 2.2f, 0x16720 },     // Cremia
    { OBJECT_MM, 1.3f, 0x2238 },       // Postman
    { OBJECT_OB, 1.3f, 0x10CD8 },      // Moon children
    { OBJECT_PAMERA, 2.2f, 0x8AE0 },   // Pamela
    { OBJECT_RSN, 2.2f, 0x9120 },      // Bomb Shop owner
    { OBJECT_RZ, 2.2f, 0x5390 },       // Rosa Sisters
    { OBJECT_TK, 1.3f, 0x3FB8 },       // Dampe
    { OBJECT_ZO, 1.3f, 0xE400 },       // Zoras
    { OBJECT_ZOV, 2.2f, 0x23F4 },      // Lulu
};

static void Npc_Update(Actor* thisx, PlayState* play);
static void Npc_Draw(Actor* thisx, PlayState* play);

// Things in the NPC category that don't live, so they just disappear like before.
static s32 IsLiving(Actor* actor) {
    switch (actor->id) {
        case ACTOR_EN_BJT:
        case ACTOR_EN_ELF:
        case ACTOR_EN_FU_KAGO:
        case ACTOR_EN_FU_MATO:
        case ACTOR_EN_KUJIYA:
        case ACTOR_EN_PO_FUSEN:
        case ACTOR_EN_STONE_HEISHI:
        case ACTOR_EN_SYATEKI_OKUTA:
        case ACTOR_BG_CRACE_MOVEBG:
        case ACTOR_OBJ_NOZOKI:
        case ACTOR_OBJ_MU_PICT:
            return false;
        default:
            return true;
    }
}

static s32 CanRun(Actor* actor, NpcData* data) {
    switch (actor->id) {
        case ACTOR_EN_COW: // The tail is a separate actor, which would stay behind
        case ACTOR_EN_KAKASI:
        case ACTOR_EN_OWL:
        case ACTOR_EN_GG: // Darmani's ghost
        case ACTOR_EN_GG2:
            return false;
        default:
            return data->dimRadius < 70;
    }
}

static VoiceType GetVoiceType(Actor* actor) {
    switch (actor->id) {
        case ACTOR_EN_CNE_01:
            return Townsfolk_IsMan(actor) ? VOICE_MAN : VOICE_WOMAN;

        case ACTOR_EN_BOMBERS:
        case ACTOR_EN_BOMBERS2:
        case ACTOR_EN_BOMJIMA:
        case ACTOR_EN_BOMJIMB:
        case ACTOR_EN_BOM_BOWL_MAN:
        case ACTOR_EN_JS:
        case ACTOR_EN_TEST3:
            return VOICE_BOY;

        case ACTOR_EN_AN:
        case ACTOR_EN_AND:
        case ACTOR_EN_AL:
        case ACTOR_EN_AH:
        case ACTOR_EN_AOB_01:
        case ACTOR_EN_GE1:
        case ACTOR_EN_GE2:
        case ACTOR_EN_GE3:
        case ACTOR_EN_MA_YTO:
        case ACTOR_EN_RECEPGIRL:
        case ACTOR_EN_RU:
        case ACTOR_EN_RZ:
        case ACTOR_EN_TAKARAYA:
        case ACTOR_EN_TG:
        case ACTOR_EN_ZOV:
        case ACTOR_DM_AL:
        case ACTOR_DM_AN:
        case ACTOR_DM_AH:
            return VOICE_WOMAN;

        case ACTOR_EN_MA4:
        case ACTOR_EN_MA_YTS:
        case ACTOR_EN_PAMERA:
        case ACTOR_EN_ZL1:
            return VOICE_GIRL;

        case ACTOR_EN_INVADEPOH:
            switch ((actor->params >> 4) & 0xF) {
                case 10:
                    return VOICE_DOG;
                case 11:
                    return VOICE_WOMAN;
                default:
                    return VOICE_GIRL;
            }

        case ACTOR_EN_BABA:
        case ACTOR_EN_BBA_01:
        case ACTOR_EN_DNH:
        case ACTOR_EN_NB:
        case ACTOR_EN_TRT:
        case ACTOR_EN_TRT2:
        case ACTOR_EN_TRU:
        case ACTOR_EN_TRU_MT:
        case ACTOR_DM_NB:
            return VOICE_OLD_WOMAN;

        case ACTOR_EN_GO:
        case ACTOR_EN_GEG:
        case ACTOR_EN_GK:
        case ACTOR_EN_JG:
        case ACTOR_EN_RG:
        case ACTOR_EN_S_GORO:
            return VOICE_GORON;

        case ACTOR_EN_ZO:
        case ACTOR_EN_ZOB:
        case ACTOR_EN_ZOD:
        case ACTOR_EN_ZOG:
        case ACTOR_EN_ZOS:
        case ACTOR_EN_ZOT:
        case ACTOR_EN_ZOW:
            return VOICE_ZORA;

        case ACTOR_EN_AKINDONUTS:
        case ACTOR_EN_DNK:
        case ACTOR_EN_DNO:
        case ACTOR_EN_DNP:
        case ACTOR_EN_DNQ:
        case ACTOR_EN_DNS:
        case ACTOR_EN_GUARD_NUTS:
        case ACTOR_EN_LIFT_NUTS:
        case ACTOR_EN_LOOK_NUTS:
        case ACTOR_EN_SCOPENUTS:
        case ACTOR_EN_SELLNUTS:
            return VOICE_DEKU;

        case ACTOR_EN_DG:
        case ACTOR_EN_RACEDOG:
            return VOICE_DOG;
        case ACTOR_EN_MNK:
            return VOICE_MONKEY;
        case ACTOR_EN_AZ:
            return VOICE_BEAVER;
        case ACTOR_EN_COW:
            return VOICE_COW;
        case ACTOR_EN_FG:
        case ACTOR_EN_MINIFROG:
            return VOICE_FROG;

        case ACTOR_EN_KAKASI:
        case ACTOR_EN_OT:
        case ACTOR_EN_OWL:
        case ACTOR_EN_NWC:
        case ACTOR_EN_SCOPECROW:
        case ACTOR_EN_SSH:
            return VOICE_NONE;

        default:
            return VOICE_MAN;
    }
}

// Not a dog, a cow, a frog or something like that
s32 Reactions_HasHands(Actor* actor) {
    VoiceType voice = GetVoiceType(actor);

    return (voice != VOICE_DOG) && (voice != VOICE_COW) && (voice != VOICE_FROG) && (voice != VOICE_NONE);
}

typedef enum {
    CRY_HURT,
    CRY_SCREAM,
    CRY_DEATH,
    CRY_ATTACK, // Only for guards
} CryType;

#define MAX_CLIPS 5

typedef struct {
    s16 actorId;
    f32 pitch;            // Of the shared cries of men, for those without clips
    u16 clips[MAX_CLIPS]; // What this character says in his own conversations
} OwnVoice;

static OwnVoice sOwnVoices[] = {
    { ACTOR_EN_BAISEN, 0.84f, { NA_SE_VO_BAVO00 } },
    { ACTOR_EN_BAL, 1.12f, { NA_SE_VO_TIVO02, NA_SE_VO_TIVO03, NA_SE_VO_TIVO04, NA_SE_VO_TIVO05 } },
    { ACTOR_EN_BJI_01, 0.9f, { NA_SE_VO_SKVO00, NA_SE_VO_SKVO01 } },
    { ACTOR_EN_DAIKU, 0.95f, { NA_SE_VO_MSVO00, NA_SE_VO_MSVO01 } },
    { ACTOR_EN_DAIKU2, 0.95f, { NA_SE_VO_MSVO00, NA_SE_VO_MSVO01 } },
    { ACTOR_EN_DT, 0.88f, { NA_SE_VO_DTVO00 } },
    { ACTOR_EN_FSN, 0.92f, { NA_SE_VO_ITVO00, NA_SE_VO_ITVO01, NA_SE_VO_ITVO02 } },
    { ACTOR_EN_FU, 1.04f, { NA_SE_VO_DAVO00, NA_SE_VO_DAVO01, NA_SE_VO_DAVO02 } },
    { ACTOR_EN_GM, 0.86f, { NA_SE_VO_IN_LOST, NA_SE_VO_IN_CRY_0 } },
    { ACTOR_EN_GURUGURU, 0.96f, { NA_SE_VO_GUVO00 } },
    { ACTOR_EN_HGO, 0.93f, { NA_SE_VO_PFVO00, NA_SE_VO_PFVO01, NA_SE_VO_GBVO02 } },
    { ACTOR_EN_HS, 1.05f, { NA_SE_VO_HYVO00, NA_SE_VO_HYVO01 } },
    { ACTOR_EN_IN, 0.9f, { NA_SE_VO_IN_LASH_0, NA_SE_VO_IN_CRY_0, NA_SE_VO_IN_LOST } },
    { ACTOR_EN_JA, 1.08f, { NA_SE_VO_JOVO00, NA_SE_VO_JYVO00 } }, // One for each twin
    { ACTOR_EN_JGAME_TSN, 0.9f, { NA_SE_VO_SHVO00, NA_SE_VO_SHVO01, NA_SE_VO_KAVO02, NA_SE_VO_KAVO03 } },
    { ACTOR_EN_KBT, 1.0f, { NA_SE_VO_ZBVO00, NA_SE_VO_ZBVO01 } },
    { ACTOR_EN_KENDO_JS, 0.87f, { NA_SE_VO_KTVO00, NA_SE_VO_KTVO01, NA_SE_VO_KTVO03 } },
    { ACTOR_EN_KGY, 0.76f, { NA_SE_VO_GAVO00, NA_SE_VO_GAVO01 } },
    { ACTOR_EN_MK, 0.94f, { NA_SE_VO_KHVO00, NA_SE_VO_KHVO01, NA_SE_VO_KHVO02 } },
    { ACTOR_EN_MM3, 1.06f, { NA_SE_VO_POVO00 } },
    { ACTOR_EN_MUTO, 0.78f, { NA_SE_VO_MTVO00 } },
    { ACTOR_EN_OSN, 1.02f, { NA_SE_VO_OMVO00, NA_SE_VO_OMVO01, NA_SE_VO_OMVO02, NA_SE_VO_OMVO05 } },
    { ACTOR_EN_OSSAN, 0.95f, { NA_SE_VO_ITVO00, NA_SE_VO_ITVO01, NA_SE_VO_ITVO02 } },
    { ACTOR_EN_PM, 1.06f, { NA_SE_VO_POVO00 } },
    { ACTOR_EN_SHN, 0.98f, { NA_SE_VO_SHVO00, NA_SE_VO_SHVO01, NA_SE_VO_KAVO02, NA_SE_VO_KAVO03 } },
    { ACTOR_EN_SUTTARI, 1.1f, { NA_SE_VO_OMVO03 } },
    { ACTOR_EN_SYATEKI_MAN, 0.94f, { NA_SE_VO_SHVO00, NA_SE_VO_SHVO01, NA_SE_VO_SHVO04, NA_SE_VO_KAVO03 } },
    { ACTOR_EN_TK, 0.82f, { NA_SE_VO_DPVO00, NA_SE_VO_DPVO01, NA_SE_VO_DPVO02 } },
    { ACTOR_EN_TOTO, 0.9f, { NA_SE_VO_TTVO00 } },
    { ACTOR_EN_TSN, 0.9f, { NA_SE_VO_SHVO00, NA_SE_VO_SHVO01, NA_SE_VO_KAVO02, NA_SE_VO_KAVO03 } },
    { ACTOR_EN_YB, 1.0f, { NA_SE_VO_KMVO00, NA_SE_VO_KMVO01 } },
    // Women, children and others
    { ACTOR_DM_AN, 1.0f, { NA_SE_VO_ANVO00, NA_SE_VO_ANVO01, NA_SE_VO_ANVO02, NA_SE_VO_ANVO03 } },
    { ACTOR_EN_AL, 1.0f, { NA_SE_VO_ARVO00, NA_SE_VO_ARVO01 } },
    { ACTOR_DM_AL, 1.0f, { NA_SE_VO_ARVO00, NA_SE_VO_ARVO01 } },
    { ACTOR_EN_AN, 1.0f, { NA_SE_VO_ANVO00, NA_SE_VO_ANVO01, NA_SE_VO_ANVO02, NA_SE_VO_ANVO03, NA_SE_VO_ANVO04 } },
    { ACTOR_EN_AND, 1.0f, { NA_SE_VO_ANVO00, NA_SE_VO_ANVO01, NA_SE_VO_ANVO02, NA_SE_VO_ANVO03 } },
    { ACTOR_EN_AOB_01, 1.0f, { NA_SE_VO_MMVO00, NA_SE_VO_MMVO01, NA_SE_VO_MMVO02, NA_SE_VO_MMVO04, NA_SE_VO_MMVO05 } },
    { ACTOR_EN_BABA, 1.0f, { NA_SE_VO_BBVO01, NA_SE_VO_BBVO02, NA_SE_VO_BBVO03, NA_SE_VO_BBVO04, NA_SE_VO_BBVO05 } },
    { ACTOR_EN_BOMBERS, 1.0f, { NA_SE_VO_CDVO00, NA_SE_VO_CDVO03 } },
    { ACTOR_EN_BOMBERS2, 1.0f, { NA_SE_VO_CDVO02 } },
    { ACTOR_EN_BOMJIMA, 1.0f, { NA_SE_VO_CDVO01, NA_SE_VO_JMVO04 } },
    { ACTOR_EN_BOMJIMB, 1.0f, { NA_SE_VO_CDVO00, NA_SE_VO_CDVO01, NA_SE_VO_JMVO02, NA_SE_VO_JMVO04 } },
    { ACTOR_EN_DNP, 1.0f, { NA_SE_VO_DHVO00, NA_SE_VO_DHVO01, NA_SE_VO_DHVO02, NA_SE_VO_DHVO03, NA_SE_VO_DHVO04 } },
    { ACTOR_EN_MA4, 1.0f, { NA_SE_VO_RMVO00, NA_SE_VO_RMVO01, NA_SE_VO_RMVO02 } },
    { ACTOR_EN_MA_YTO, 1.0f, { NA_SE_VO_CRVO00, NA_SE_VO_CRVO01, NA_SE_VO_CRVO02, NA_SE_VO_CRVO03 } },
    { ACTOR_EN_MA_YTS, 1.0f, { NA_SE_VO_RMVO00, NA_SE_VO_RMVO01, NA_SE_VO_RMVO02 } },
    { ACTOR_EN_MS, 1.0f, { NA_SE_VO_DJVO00, NA_SE_VO_DJVO01 } },
    { ACTOR_EN_NB, 1.0f, { NA_SE_VO_OBVO01 } },
    { ACTOR_DM_NB, 1.0f, { NA_SE_VO_OBVO01 } },
    { ACTOR_EN_PAMERA, 1.0f, { NA_SE_VO_PMVO00, NA_SE_VO_PMVO01, NA_SE_VO_PMVO02, NA_SE_VO_PMVO03 } },
    { ACTOR_EN_RECEPGIRL, 1.0f, { NA_SE_VO_HNVO00 } },
    { ACTOR_EN_RZ, 1.0f, { NA_SE_VO_ROVO01, NA_SE_VO_ROVO02, NA_SE_VO_RYVO02, NA_SE_VO_RYVO03 } },
    { ACTOR_EN_TAKARAYA, 1.0f, { NA_SE_VO_HNVO00, NA_SE_VO_HNVO01, NA_SE_VO_HNVO02 } },
    { ACTOR_EN_ZOB, 1.0f, { NA_SE_VO_JPVO00 } },
    { ACTOR_EN_ZOD, 1.0f, { NA_SE_VO_DJVO00, NA_SE_VO_DJVO01 } },
    { ACTOR_EN_ZOG, 1.0f, { NA_SE_VO_MKVO00, NA_SE_VO_MKVO01 } },
    // I found no voice clips for these, so only the pitch is theirs.
    { ACTOR_EN_GINKO_MAN, 0.96f, { 0 } },
    { ACTOR_EN_TAB, 0.84f, { 0 } },
    { ACTOR_EN_RSN, 0.88f, { 0 } },
    { ACTOR_EN_SOB1, 0.88f, { 0 } },
    { ACTOR_EN_GB2, 0.8f, { 0 } },
    { ACTOR_EN_GG, 0.68f, { 0 } },
    { ACTOR_EN_GG2, 0.68f, { 0 } },
};

static u16 PickOther(u16* sounds, s32 count, u16 last) {
    s32 i = (s32)(Rand_ZeroOne() * count);

    i = CLAMP(i, 0, count - 1);
    if ((sounds[i] == last) && (count > 1)) {
        i = (i + 1) % count;
    }
    return sounds[i];
}

static OwnVoice* GetOwnVoice(Actor* actor) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sOwnVoices); i++) {
        if (sOwnVoices[i].actorId == actor->id) {
            return &sOwnVoices[i];
        }
    }
    return NULL;
}

// Everyone who talks with a voice of their own in the game also screams with it.
static u16 ChooseOwnCry(Actor* actor, NpcData* data, CryType type, f32* pitch) {
    static u16 sRomani[] = { NA_SE_VO_RMVO00, NA_SE_VO_RMVO01, NA_SE_VO_RMVO02 };
    static u16 sCremia[] = { NA_SE_VO_CRVO00, NA_SE_VO_CRVO01, NA_SE_VO_CRVO02, NA_SE_VO_CRVO03 };
    OwnVoice* voice = GetOwnVoice(actor);
    u16* clips = NULL;
    s32 count = 0;

    if (actor->id == ACTOR_EN_INVADEPOH) {
        // Romani and Cremia during the alien attack, who share an actor with a dog
        VoiceType voiceType = GetVoiceType(actor);

        if (voiceType == VOICE_GIRL) {
            clips = sRomani;
            count = ARRAY_COUNT(sRomani);
        } else if (voiceType == VOICE_WOMAN) {
            clips = sCremia;
            count = ARRAY_COUNT(sCremia);
        }
    } else if (voice != NULL) {
        clips = voice->clips;
        while ((count < MAX_CLIPS) && (clips[count] != 0)) {
            count++;
        }
        if (actor->id == ACTOR_EN_JA) {
            clips += ((actor->params & 3) == 0) ? 0 : 1;
            count = 1;
        } else if (actor->id == ACTOR_EN_RZ) {
            // Two clips for each of the Rosa Sisters
            clips += (actor->params & 0x8000) ? 2 : 0;
            count = 2;
        }
    }
    if (count == 0) {
        return NA_SE_NONE;
    }
    // Shouting is higher and shorter than talking, dying is lower and longer.
    *pitch = (type == CRY_HURT) ? 1.15f : ((type == CRY_SCREAM) ? 1.3f : 0.8f);
    return PickOther(clips, count, data->lastCry);
}

// The cries of a grown man, at a pitch that fits him
static u16 ChooseManCry(Actor* actor, NpcData* data, CryType type, f32* pitch) {
    static u16 sHurt[] = { NA_SE_VO_LI_DAMAGE_S, NA_SE_VO_LI_LAND_DAMAGE_S, NA_SE_VO_LI_DEMO_DAMAGE, NA_SE_VO_LI_FREEZE };
    static u16 sScream[] = { NA_SE_VO_LI_FALL_L, NA_SE_VO_LI_TAKEN_AWAY, NA_SE_VO_LI_FREEZE };
    static u16 sAttack[] = { NA_SE_VO_LI_SWORD_N, NA_SE_VO_LI_SWORD_L };
    static u16 sDeath[] = { NA_SE_VO_LI_DOWN, NA_SE_VO_LI_TAKEN_AWAY, NA_SE_VO_LI_FALL_L };
    OwnVoice* voice = GetOwnVoice(actor);

    if (voice != NULL) {
        *pitch = voice->pitch;
    } else {
        // Guards and other men without a voice each keep a pitch of their own.
        s32 seed = (s32)fabsf(actor->home.pos.x) + ((s32)fabsf(actor->home.pos.z) * 7);

        *pitch = 0.8f + ((seed % 8) * 0.035f);
    }
    switch (type) {
        case CRY_HURT:
            return PickOther(sHurt, ARRAY_COUNT(sHurt), data->lastCry);
        case CRY_SCREAM:
            return PickOther(sScream, ARRAY_COUNT(sScream), data->lastCry);
        case CRY_ATTACK:
            return PickOther(sAttack, ARRAY_COUNT(sAttack), data->lastCry);
        default:
            return PickOther(sDeath, ARRAY_COUNT(sDeath), data->lastCry);
    }
}

// The pirates are the only women who scream in this game, and a sword hitting them is part of the same sound. Two sounds
// that nothing uses are turned into only the voice.
static u16 GetWomanCry(CryType type) {
    static const u16 sPlaces[][3] = {
        // Script of the unused sound, of the pirate, and the voice in that one
        { 0x7470, 0x98DB, 0x98E2 },
        { 0x74D8, 0x98E8, 0x98EF },
    };
    const u16* place = sPlaces[(type == CRY_HURT) ? 0 : 1];
    u8* data = gAudioCtx.seqPlayers[SEQ_PLAYER_SFX].seqData;

    if ((data != NULL) && (data[place[1]] == 0x88) && (data[place[1] + 1] == (place[2] >> 8)) &&
        (data[place[1] + 2] == (place[2] & 0xFF)) && (data[place[1] + 3] == 0x89)) {
        data[place[0]] = 0x88; // Play this
        data[place[0] + 1] = place[2] >> 8;
        data[place[0] + 2] = place[2] & 0xFF;
        data[place[0] + 3] = 0xFF; // and nothing else
        return (type == CRY_HURT) ? NA_SE_EN_MIBOSS_UNARI_OLD : NA_SE_EN_MIBOSS_FAINT_OLD;
    }
    return (type == CRY_HURT) ? NA_SE_EN_PIRATE_DAMAGE : NA_SE_EN_PIRATE_DEAD;
}

#define CRY_RANGE 1500.0f
#define CRY_LOUDNESS 0.72f // Compared to a gun

typedef enum {
    VOICES_NONE, // Or one of their own
    VOICES_WOMEN,
    VOICES_MEN,
} Voices;

// Ordinary people, and those with a name but without a voice in the game
static Voices GetVoices(Actor* actor, u32* key) {
    *key = Link_GetKey(actor);
    switch (actor->id) {
        case ACTOR_EN_CNE_01:
            return Townsfolk_IsMan(actor) ? VOICES_MEN : VOICES_WOMEN;

        case ACTOR_EN_AH:
        case ACTOR_DM_AH: // Anju's mother, also in cutscenes
            *key = ACTOR_EN_AH;
            return VOICES_WOMEN;
        case ACTOR_EN_TG:
        case ACTOR_EN_RU:
            *key = actor->id;
            return VOICES_WOMEN;

        case ACTOR_EN_STOP_HEISHI:
        case ACTOR_EN_HEISHI:
        case ACTOR_EN_DEMO_HEISHI:
        case ACTOR_EN_ENDING_HERO4:
        case ACTOR_EN_STH:
        case ACTOR_EN_STH2:
        case ACTOR_EN_ANI:
            return VOICES_MEN;

        case ACTOR_EN_SOB1:
            if ((actor->params & 0x1F) != 2) { // The others are a Zora and Gorons.
                return VOICES_NONE;
            }
            *key = ACTOR_EN_RSN; // The same man
            return VOICES_MEN;
        case ACTOR_EN_RSN:
        case ACTOR_EN_GINKO_MAN:
        case ACTOR_EN_TAB:
        case ACTOR_EN_GB2:
            *key = actor->id;
            return VOICES_MEN;

        default:
            return VOICES_NONE;
    }
}

// Everyone else gets one of the voices, and keeps it: it comes from who they are, so it's the same in the game of a friend.
// Returns false if they have one of their own, or use the cries from the game, or if it can't be played.
static s32 CryWithVoice(Actor* actor, NpcData* data, CryType type) {
    static u8 sLast[2][4]; // Of anyone, counted from 1
    u32 key;
    Voices voices = GetVoices(actor, &key);
    s32 isMan = (voices == VOICES_MEN);
    s32 voiceCount = isMan ? MAN_VOICES : WOMAN_VOICES;
    const VoiceCry* cry;
    f32 near = 1.0f - (sqrtf(actor->xyzDistToPlayerSq) / CRY_RANGE);
    f32 side = actor->projectedPos.x / MAX(fabsf(actor->projectedPos.z) + 60.0f, 60.0f);
    f32 pitch;
    s32 first = 0;
    s32 count;
    s32 pick;
    s32 tries;
    s32 i;

    if (voices == VOICES_NONE) {
        return false;
    }
    key = (key ^ (key >> 16)) * 0xE4AAFACB; // Neighbours have almost the same key.
    key ^= key >> 15;
    i = (key >> 16) % (voiceCount + 1);
    if (i == voiceCount) {
        return false; // The cries from the game itself are one of the voices.
    }
    cry = isMan ? gManCries[i] : gWomanCries[i];
    if (near < 0.05f) {
        return true; // Too far away
    }
    if (gCryCounts[isMan][type] == 0) {
        type = CRY_HURT; // Women don't attack.
    }
    for (i = 0; i < (s32)type; i++) {
        first += gCryCounts[isMan][i];
    }
    count = gCryCounts[isMan][type];
    pick = (s32)(Rand_ZeroOne() * count);
    pick = CLAMP(pick, 0, count - 1);
    // Neither what this one said last, nor what anyone else did
    for (tries = 0; (tries < 2) && ((first + pick + 1 == data->lastCry) || (first + pick + 1 == sLast[isMan][type])); tries++) {
        pick = (pick + 1) % count;
    }

    cry += first + pick;
    pitch = 0.95f + ((key & 0xFF) * (0.1f / 255.0f));
    if (!GunSound_PlayCry(&gVoiceSamples[cry->offset], cry->sampleCount, VOICE_RATE, key | 1, &actor->projectedPos,
                          pitch * (0.98f + (Rand_ZeroOne() * 0.04f)), near * near * CRY_LOUDNESS, CLAMP(side, -1.0f, 1.0f))) {
        return false;
    }
    data->lastCry = sLast[isMan][type] = first + pick + 1;
    return true;
}

static void Cry(Actor* actor, NpcData* data, CryType type) {
    f32 pitch = 1.0f;
    u16 sfxId = ChooseOwnCry(actor, data, type, &pitch);
    s32 linkVoice = -1;

    if (sfxId != NA_SE_NONE) {
        data->lastCry = sfxId;
    } else if (CryWithVoice(actor, data, type)) {
        return;
    }
    switch ((sfxId != NA_SE_NONE) ? VOICE_OWN : GetVoiceType(actor)) {
        case VOICE_OWN:
            break;
        case VOICE_MAN:
            sfxId = ChooseManCry(actor, data, type, &pitch);
            data->lastCry = sfxId;
            break;
        case VOICE_BOY:
            linkVoice = 1;
            break;
        case VOICE_DEKU:
            linkVoice = 4;
            break;
        case VOICE_ZORA:
            linkVoice = 5;
            break;
        case VOICE_GORON:
            linkVoice = 6;
            break;
        case VOICE_GIRL:
            pitch = 1.3f;
            sfxId = GetWomanCry(type);
            break;
        case VOICE_OLD_WOMAN:
            pitch = 0.8f;
            sfxId = GetWomanCry(type);
            break;
        case VOICE_WOMAN:
            sfxId = GetWomanCry(type);
            break;
        case VOICE_DOG:
            sfxId = NA_SE_EV_SMALL_DOG_CRY;
            break;
        case VOICE_MONKEY:
            sfxId = NA_SE_EV_MONKEY_VO_DAMAGE;
            break;
        case VOICE_BEAVER:
            sfxId = NA_SE_EV_BEAVER_VOICE_0;
            break;
        case VOICE_COW:
            sfxId = NA_SE_EV_COW_CRY;
            break;
        case VOICE_FROG:
            sfxId = NA_SE_EV_FROG_CRY_0;
            break;
        default:
            return;
    }

    if (linkVoice >= 0) {
        sfxId = (type == CRY_HURT) ? NA_SE_VO_LI_DAMAGE_S : ((type == CRY_SCREAM) ? NA_SE_VO_LI_FALL_L : NA_SE_VO_LI_DOWN);
        sfxId += linkVoice * SFX_VOICE_BANK_SIZE;
    }

    // Everyone sounds a bit different. The game keeps the pointer, so this has to stay in memory.
    data->voicePitch = pitch * (0.92f + (Rand_ZeroOne() * 0.16f));
    AudioSfx_PlaySfx(sfxId, &actor->projectedPos, 4, &data->voicePitch, &gSfxDefaultFreqAndVolScale,
                     &gSfxDefaultReverb);
}

void Reactions_Shout(Actor* actor) {
    Cry(actor, GetNpcData(actor), CRY_ATTACK);
}

void Reactions_CryHurt(Actor* actor) {
    Cry(actor, GetNpcData(actor), CRY_HURT);
}

static s32 IsRam(void* ptr) {
    return ((u32)ptr >= 0x80000400) && ((u32)ptr < 0x80800000) && (((u32)ptr & 3) == 0);
}

// Joints are made of halfwords, so for about half of all characters they don't start at a multiple of four.
static s32 IsJointTable(void* ptr) {
    return ((u32)ptr >= 0x80000400) && ((u32)ptr < 0x80800000) && (((u32)ptr & 1) == 0);
}

// The start of the loaded object file that this pointer is in.
u8* FindObjectContaining(PlayState* play, void* ptr) {
    u8* best = NULL;
    s32 i;

    for (i = 0; i < play->objectCtx.numEntries; i++) {
        u8* segment = play->objectCtx.slots[i].segment;

        if ((segment != NULL) && (segment <= (u8*)ptr) && (((u8*)ptr - segment) < MAX_OBJECT_OFFSET) && (segment > best)) {
            best = segment;
        }
    }
    return best;
}

static s32 IsAnimation(AnimationHeader* header, u32 segment, s32 frameCount) {
    return IsRam(header) && (header->common.frameCount > 0) &&
           ((frameCount < 0) || (header->common.frameCount == frameCount)) &&
           (((u32)header->frameData >> 24) == segment) && (((u32)header->jointIndices >> 24) == segment);
}

// Finds which loaded object an animation belongs to. Many NPCs borrow animations from another object.
static s32 FindAnimationObject(PlayState* play, Actor* actor, NpcData* data) {
    u32 animation = (u32)data->skelAnime->animation;
    s32 frameCount = data->skelAnime->animLength;
    s32 i;

    if ((animation >> 24) == 0x04) {
        data->animObjectId = play->objectCtx.slots[actor->objectSlot].id;
        return IsAnimation(Lib_SegmentedToVirtual((void*)animation), 0x04, frameCount);
    }

    if (((animation >> 24) != 0x06) || ((animation & 0xFFFFFF) >= MAX_OBJECT_OFFSET)) {
        u8* object = IsRam((void*)animation) ? FindObjectContaining(play, (void*)animation) : NULL;

        if ((object == NULL) || !IsAnimation((AnimationHeader*)animation, 0x06, frameCount)) {
            return false;
        }
        for (i = 0; i < play->objectCtx.numEntries; i++) {
            if (play->objectCtx.slots[i].segment == object) {
                data->animObjectId = play->objectCtx.slots[i].id;
                return true;
            }
        }
        return false;
    }

    // Try the NPC's own object first.
    for (i = -1; i < play->objectCtx.numEntries; i++) {
        s32 slot = (i < 0) ? actor->objectSlot : i;
        u8* object = play->objectCtx.slots[slot].segment;

        if ((object != NULL) && (play->objectCtx.slots[slot].id > 0) &&
            IsAnimation((AnimationHeader*)(object + (animation & 0xFFFFFF)), 0x06, frameCount)) {
            data->animObjectId = play->objectCtx.slots[slot].id;
            return true;
        }
    }
    return false;
}

static s32 LooksLikeSkelAnime(SkelAnime* skelAnime) {
    return (skelAnime->limbCount >= 3) && (skelAnime->limbCount <= 100) && (skelAnime->mode <= 5) &&
           IsRam(skelAnime->skeleton) && (((u32)skelAnime->skeleton[0] >> 24) == 0x06) &&
           (skelAnime->animation != NULL) && IsJointTable(skelAnime->jointTable) && (skelAnime->update.normal != NULL) &&
           (((u32)skelAnime->update.normal >> 24) == 0x80) && (skelAnime->animLength >= 1.0f) &&
           (skelAnime->animLength <= 2000.0f) && (skelAnime->curFrame >= -1.0f) && (skelAnime->curFrame <= 2000.0f) &&
           (skelAnime->playSpeed >= -20.0f) && (skelAnime->playSpeed <= 20.0f);
}

// Every NPC type keeps its skeleton at a different place in its data, so look for it.
static SkelAnime* FindSkelAnime(Actor* actor) {
    ArenaNode* node = (ArenaNode*)((u8*)actor - sizeof(ArenaNode));
    u8* ptr = (u8*)(actor + 1);
    u8* end;

    if ((node->magic != 0x7373) || (node->size < sizeof(Actor)) || (node->size > 0x4000)) {
        return NULL;
    }
    end = (u8*)actor + node->size - sizeof(SkelAnime);

    for (; ptr <= end; ptr += 4) {
        if (LooksLikeSkelAnime((SkelAnime*)ptr)) {
            return (SkelAnime*)ptr;
        }
    }
    return NULL;
}

// A curled up Goron is drawn as a single ball without any limbs, so he has to uncurl before anything can happen to him.
// Returns which flags said that he was curled up.
static u16* GetCurlFlags(Actor* actor, u16* mask) {
    u32 offset;

    switch (actor->id) {
        case ACTOR_EN_S_GORO: // In the Bomb Shop, and asleep in the shrine
            offset = 0x1DC;
            *mask = 1 << 0;
            break;
        case ACTOR_EN_GO:
            offset = 0x390;
            *mask = (1 << 8) | (1 << 9); // In a snowball, or curled up
            break;
        case ACTOR_EN_GEG: // Looking for Don Gero
            offset = 0x230;
            *mask = 1 << 0;
            break;
        case ACTOR_EN_RG: // Racers
            offset = 0x310;
            *mask = 1 << 4;
            break;
        default:
            return NULL;
    }
    return (u16*)((u8*)actor + offset);
}

static void Uncurl(Actor* actor, NpcData* data) {
    u16 mask;
    u16* flags = GetCurlFlags(actor, &mask);

    data->saved.curl = 0;
    if ((flags != NULL) && (*flags & mask)) {
        data->saved.curl = *flags & mask;
        data->saved.curlOffset = actor->shape.yOffset;
        *flags &= ~mask;
        actor->shape.yOffset = 0.0f;
        actor->shape.rot.x = actor->shape.rot.z = 0; // From rolling
    }
}

static void CurlUpAgain(Actor* actor, NpcData* data) {
    u16 mask;
    u16* flags = GetCurlFlags(actor, &mask);

    if ((flags != NULL) && (data->saved.curl != 0)) {
        *flags |= data->saved.curl;
        actor->shape.yOffset = data->saved.curlOffset;
    }
}

static void Animate(PlayState* play, NpcData* data, f32 playSpeed) {
    uintptr_t savedSegment = gSegments[0x06];
    s32 slot;

    if (!data->canAnimate || data->isPosed) {
        return;
    }
    slot = Object_GetSlot(&play->objectCtx, data->animObjectId);
    if ((slot < 0) || !Object_IsLoaded(&play->objectCtx, slot)) {
        return;
    }

    gSegments[0x06] = OS_K0_TO_PHYSICAL(play->objectCtx.slots[slot].segment);
    data->skelAnime->playSpeed = playSpeed;
    if (SkelAnime_Update(data->skelAnime) && (data->skelAnime->mode >= ANIMMODE_ONCE)) {
        data->skelAnime->curFrame = data->skelAnime->startFrame;
    }
    gSegments[0x06] = savedSegment;
}

void Reactions_Animate(PlayState* play, Actor* actor, f32 playSpeed) {
    Animate(play, GetNpcData(actor), playSpeed);
}

static void StartRunAnimation(PlayState* play, Actor* actor, NpcData* data) {
    s16 objectId = play->objectCtx.slots[actor->objectSlot].id;
    u8* object = play->objectCtx.slots[actor->objectSlot].segment;
    uintptr_t savedSegment = gSegments[0x06];
    s32 i;

    data->runSpeed = 3.0f;
    data->hasRunAnimation = false;
    if (!data->canAnimate || (FindObjectContaining(play, data->skelAnime->skeleton) != object)) {
        return;
    }

    for (i = 0; i < ARRAY_COUNT(sRunAnimations); i++) {
        AnimationHeader* animation = (AnimationHeader*)(object + sRunAnimations[i].offset);

        if ((sRunAnimations[i].objectId != objectId) || !IsAnimation(animation, 0x06, -1)) {
            continue;
        }
        gSegments[0x06] = OS_K0_TO_PHYSICAL(object);
        Animation_Change(data->skelAnime, animation, 1.0f, 0.0f, animation->common.frameCount - 1, ANIMMODE_LOOP, 0.0f);
        gSegments[0x06] = savedSegment;
        data->animObjectId = objectId;
        data->runSpeed = sRunAnimations[i].playSpeed;
        data->hasRunAnimation = true;
        return;
    }
}

s32 Reactions_IsLiving(Actor* actor) {
    return IsLiving(actor);
}

// Pauses the NPC's own behavior. Returns false for things that can't react.
// Says how big they are.
static Collider* FindHurtbox(PlayState* play, Actor* actor) {
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];

        if ((col != NULL) && (col->actor == actor) && (col->shape == COLSHAPE_CYLINDER) && (((ColliderCylinder*)col)->dim.height >= 15)) {
            return col;
        }
    }
    return NULL;
}

// How the game draws this kind of actor, for someone who has hidden himself
static ActorFunc FindDraw(Actor* actor) {
    ActorOverlay* overlay = actor->overlayEntry;
    ActorProfile* profile;

    if ((overlay == NULL) || (overlay->profile == NULL)) {
        return NULL;
    }
    profile = overlay->profile;
    if (overlay->vramStart != NULL) {
        if (overlay->loadedRamAddr == NULL) {
            return NULL;
        }
        profile = (ActorProfile*)((uintptr_t)profile - (uintptr_t)overlay->vramStart + (uintptr_t)overlay->loadedRamAddr);
    }
    return profile->draw;
}

s32 Reactions_TakeOver(PlayState* play, Actor* actor, Collider* hurtbox) {
    NpcData* data = GetNpcData(actor);
    ActorFunc draw;

    if (data->state != NPC_STATE_NORMAL) {
        return true;
    }
    if (!IsLiving(actor)) {
        return false;
    }
    draw = (actor->draw != NULL) ? actor->draw : FindDraw(actor);
    if (draw == NULL) {
        return false;
    }
    data->skelAnime = FindSkelAnime(actor);
    if (data->skelAnime == NULL) {
        return false;
    }

    if (hurtbox == NULL) {
        hurtbox = FindHurtbox(play, actor);
    }
    if ((hurtbox == NULL) || Guard_IsGuard(actor)) {
        // The space a gate guard blocks is a lot larger than he is.
        data->dimRadius = 20;
        data->dimHeight = 64;
        data->dimYShift = 0;
    } else if (hurtbox->shape == COLSHAPE_CYLINDER) {
        Cylinder16* dim = &((ColliderCylinder*)hurtbox)->dim;

        data->dimRadius = dim->radius;
        data->dimHeight = dim->height;
        data->dimYShift = (dim->pos.y + dim->yShift) - actor->world.pos.y;
    } else {
        data->dimRadius = 20;
        data->dimHeight = 60;
        data->dimYShift = 0;
    }

    Npc_Silence(GET_PLAYER(play), actor);
    Softlocks_OnLost(play, actor);
    Townsfolk_OnTakeOver(play, actor);
    data->canAnimate = FindAnimationObject(play, actor, data);
    data->canBleed = actor->id != ACTOR_EN_KAKASI;
    Uncurl(actor, data);
    data->saved.skelAnime = *data->skelAnime;
    data->saved.animObjectId = data->animObjectId;
    data->saved.update = actor->update;
    data->saved.pos = actor->world.pos;
    data->saved.worldRot = actor->world.rot;
    data->saved.shapeRot = actor->shape.rot;
    data->saved.yOffset = actor->shape.yOffset;
    data->saved.gravity = actor->gravity;
    data->saved.terminalVelocity = actor->terminalVelocity;
    data->saved.speed = actor->speed;
    data->saved.velocity = actor->velocity;
    data->saved.flags = actor->flags;

    // Floating and swimming NPCs stay at their height until they die.
    {
        CollisionPoly* poly;
        Vec3f above = actor->world.pos;
        f32 floorY;

        above.y += 20.0f;
        floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
        data->isFloating = (floorY <= BGCHECK_Y_MIN) || ((actor->world.pos.y - floorY) > 25.0f);
    }

    if (draw != Npc_Draw) {
        data->originalDraw = draw;
        actor->draw = Npc_Draw;
    }
    actor->update = Npc_Update;
    actor->flags |= ACTOR_FLAG_UPDATE_CULLING_DISABLED;
    actor->flags &= ~(ACTOR_FLAG_TALK | ACTOR_FLAG_TALK_OFFER_AUTO_ACCEPTED);
    actor->velocity.y = 0.0f;
    data->state = NPC_STATE_PANIC;
    return true;
}

static void GiveBackControl(Actor* actor, NpcData* data) {
    u32 drawFlag = actor->flags & ACTOR_FLAG_DRAW_CULLING_DISABLED;

    *data->skelAnime = data->saved.skelAnime;
    data->animObjectId = data->saved.animObjectId;
    actor->world.pos = data->saved.pos;
    actor->world.rot = data->saved.worldRot;
    actor->shape.rot = data->saved.shapeRot;
    actor->shape.yOffset = data->saved.yOffset;
    CurlUpAgain(actor, data);
    actor->gravity = data->saved.gravity;
    actor->terminalVelocity = data->saved.terminalVelocity;
    actor->speed = data->saved.speed;
    actor->velocity = data->saved.velocity;
    actor->flags = (data->saved.flags & ~ACTOR_FLAG_TALK) | drawFlag;
    actor->update = data->saved.update;
    data->burnTimer = 0;
    data->fire = 0.0f;
    data->timer = 0;
    data->startle = 0;
    data->isPosed = false;
    data->state = NPC_STATE_NORMAL;
}

void Reactions_Panic(PlayState* play, Actor* actor) {
    NpcData* data = GetNpcData(actor);

    if (data->kneel > 0.0f) { // Set on fire while on their knees
        data->kneel = 0.0f;
        actor->shape.yOffset = data->saved.yOffset;
        actor->shape.rot.x = actor->shape.rot.z = 0;
        data->timer = 0;
    }

    if ((data->state != NPC_STATE_PANIC) || (data->timer == 0) || (data->startle > 0)) {
        StartRunAnimation(play, actor, data);
        data->runYaw = actor->yawTowardsPlayer + 0x8000 + (s16)Rand_CenteredFloat(0x3000);
        Cry(actor, data, CRY_SCREAM);
    } else {
        Cry(actor, data, CRY_HURT);
    }
    data->startle = 0;
    data->state = NPC_STATE_PANIC;
    data->timer = PANIC_FRAMES;
    data->cryTimer = 35 + (s16)(Rand_ZeroOne() * 20.0f);
}

// Walks back to where they were.
void Reactions_Return(Actor* actor) {
    NpcData* data = GetNpcData(actor);

    data->state = NPC_STATE_RETURNING;
    data->timer = RETURN_TIMEOUT;
}

static s32 CanWitness(PlayState* play, Actor* actor, Vec3f* pos, f32 sight, f32 hearing) {
    f32 dist = Math_Vec3f_DistXZ(&actor->world.pos, pos);
    CollisionPoly* poly;
    Vec3f from = actor->world.pos;
    Vec3f to = *pos;
    Vec3f hit;
    s32 bgId;

    if ((dist > sight) || (fabsf(from.y - to.y) > (sight * 0.3f))) {
        return false;
    }
    if (dist < hearing) {
        return true; // Close enough to hear it
    }
    from.y += 40.0f;
    to.y += 40.0f;
    return !BgCheck_EntityLineTest1(&play->colCtx, &from, &to, &hit, &poly, true, false, false, true, &bgId);
}

// Not everyone screams at the same moment.
static void Startle(Actor* actor, NpcData* data) {
    data->state = NPC_STATE_PANIC;
    data->timer = PANIC_FRAMES;
    data->startle = 2 + (u8)(Rand_ZeroOne() * 14.0f);
    actor->speed = 0.0f;
}

// Everyone near someone who gets attacked panics too. Guards come to help instead.
static void AlarmAt(PlayState* play, Player* player, Actor* victim, Vec3f* pos) {
    s32 canRun = GET_SETTING(u32, "run_away") == 0;
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    // Only those who are really there have something that can be hit.
    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        Actor* actor = (col != NULL) ? col->actor : NULL;
        NpcData* data;

        if ((actor == NULL) || (actor == victim) || !IsAttackable(actor, player)) {
            continue;
        }
        data = GetNpcData(actor);
        if (data->state == NPC_STATE_PANIC) {
            if ((data->burnTimer == 0) && (Math_Vec3f_DistXZ(&actor->world.pos, pos) < 400.0f)) {
                data->timer = MAX(data->timer, PANIC_FRAMES);
            }
            continue;
        }
        if (((data->state != NPC_STATE_NORMAL) && (data->state != NPC_STATE_RETURNING)) || !CanWitness(play, actor, pos, 400.0f, 120.0f)) {
            continue;
        }
        if (Guard_IsGuard(actor) && Guard_IsEnabled()) {
            if (Reactions_TakeOver(play, actor, col) && !Guard_Fight(play, actor, false)) {
                Reactions_Panic(play, actor);
            }
        } else if (canRun && CanRun(actor, data) && Reactions_TakeOver(play, actor, col)) {
            if (!CanRun(actor, data)) { // Too big, which is only known now
                GiveBackControl(actor, data);
                continue;
            }
            Startle(actor, data);
        }
    }
}

void Reactions_Alarm(PlayState* play, Player* player, Actor* victim) {
    AlarmAt(play, player, victim, &victim->world.pos);
}

// While Link himself is being updated the list of who can be hit is still empty, so then nobody would notice.
static Actor* sLateVictim;
static Vec3f sLatePos;

void Reactions_AlarmLater(Actor* victim) {
    sLateVictim = victim;
    sLatePos = victim->world.pos;
}

s32 Reactions_HasAlarm(void) {
    return sLateVictim != NULL;
}

void Reactions_UpdateAlarm(PlayState* play, Player* player) {
    if (sLateVictim != NULL) {
        AlarmAt(play, player, sLateVictim, &sLatePos); // Only compared, because they can be gone by now
        sLateVictim = NULL;
    }
}

// One of the plants is around. Guards go for it, and everyone else runs.
void Reactions_Scare(PlayState* play, Player* player, Vec3f* pos) {
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        Actor* actor = (col != NULL) ? col->actor : NULL;
        NpcData* data;

        if ((actor == NULL) || (actor == &player->actor) || !IsAttackable(actor, player)) {
            continue;
        }
        data = GetNpcData(actor);
        if (data->state == NPC_STATE_PANIC) {
            if ((data->burnTimer == 0) && (Math_Vec3f_DistXZ(&actor->world.pos, pos) < 400.0f)) {
                data->timer = MAX(data->timer, 40);
            }
            continue;
        }
        if (((data->state != NPC_STATE_NORMAL) && (data->state != NPC_STATE_RETURNING)) ||
            !CanWitness(play, actor, pos, 420.0f, 140.0f)) {
            continue;
        }
        if (Guard_IsGuard(actor) && Guard_IsEnabled()) {
            if (Reactions_TakeOver(play, actor, col)) {
                data->isOnSprout = true;
                Sprout_Distract(actor);
                if (!Guard_Fight(play, actor, false)) {
                    Reactions_Panic(play, actor);
                }
            }
        } else if ((GET_SETTING(u32, "run_away") == 0) && CanRun(actor, data) && Reactions_TakeOver(play, actor, col)) {
            if (CanRun(actor, data)) {
                Startle(actor, data);
            } else {
                GiveBackControl(actor, data);
            }
        }
    }
}

// Gunshots and grenades are heard from further away, even around a corner. Guards only care about what gets hit.
void Reactions_HearShot(PlayState* play, Player* player, Vec3f* pos) {
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    s32 i;

    if (GET_SETTING(u32, "run_away") != 0) {
        return;
    }
    for (i = 0; i < colChkCtx->colACCount; i++) {
        Collider* col = colChkCtx->colAC[i];
        Actor* actor = (col != NULL) ? col->actor : NULL;
        NpcData* data;

        if ((actor == NULL) || (actor == &player->actor) || !IsAttackable(actor, player) || Guard_IsGuard(actor)) {
            continue;
        }
        data = GetNpcData(actor);
        if (data->state == NPC_STATE_PANIC) {
            if ((data->burnTimer == 0) && (Math_Vec3f_DistXZ(&actor->world.pos, pos) < 700.0f)) {
                data->timer = MAX(data->timer, PANIC_FRAMES);
            }
            continue;
        }
        if (((data->state != NPC_STATE_NORMAL) && (data->state != NPC_STATE_RETURNING)) || !CanRun(actor, data) ||
            !CanWitness(play, actor, pos, 700.0f, 350.0f) || !Reactions_TakeOver(play, actor, col)) {
            continue;
        }
        if (CanRun(actor, data)) {
            Startle(actor, data);
        } else { // Too big, which is only known now
            GiveBackControl(actor, data);
        }
    }
}

// Whoever looks right into a gun runs. From behind they have no idea.
void Reactions_SeeGun(PlayState* play, Player* player, Vec3f* from, Vec3f* dir) {
    static Actor* sWho; // Only compared
    static s16 sSeenFor;
    CollisionCheckContext* colChkCtx = &play->colChkCtx;
    f32 level = sqrtf(SQ(dir->x) + SQ(dir->z));
    f32 best = 260.0f;
    Collider* hurtbox = NULL;
    Actor* who = NULL;
    NpcData* data;
    s32 i;

    if ((GET_SETTING(u32, "run_away") == 0) && (level > 0.3f)) {
        for (i = 0; i < colChkCtx->colACCount; i++) {
            Collider* col = colChkCtx->colAC[i];
            Actor* actor = (col != NULL) ? col->actor : NULL;
            f32 x;
            f32 z;
            f32 along;
            f32 aside;
            f32 height;
            s16 facing;

            if ((actor == NULL) || (actor == &player->actor) || !IsAttackable(actor, player) || Guard_IsGuard(actor)) {
                continue;
            }
            x = actor->world.pos.x - from->x;
            z = actor->world.pos.z - from->z;
            along = ((x * dir->x) + (z * dir->z)) / level;
            aside = fabsf((x * dir->z) - (z * dir->x)) / level;
            if ((along < 0.0f) || (along >= best) || (aside > (24.0f + (along * 0.06f)))) {
                continue;
            }
            height = from->y + (dir->y * along / level) - actor->world.pos.y;
            if ((height < 5.0f) || (height > 110.0f)) {
                continue; // At the floor, or over their head
            }
            facing = Math_Vec3f_Yaw(&actor->world.pos, &player->actor.world.pos) - actor->shape.rot.y;
            data = GetNpcData(actor);
            if ((ABS_ALT(facing) > 0x3400) || ((data->state != NPC_STATE_NORMAL) && (data->state != NPC_STATE_RETURNING)) ||
                !CanRun(actor, data) || !CanWitness(play, actor, &player->actor.world.pos, 300.0f, 0.0f)) {
                continue;
            }
            best = along;
            who = actor;
            hurtbox = col;
        }
    }
    if (who != sWho) {
        sWho = who;
        sSeenFor = 0;
    }
    if ((who == NULL) || (++sSeenFor < 5)) { // Not when it only sweeps past them
        return;
    }
    sWho = NULL;
    data = GetNpcData(who);
    if (Reactions_TakeOver(play, who, hurtbox)) {
        if (CanRun(who, data)) {
            Startle(who, data);
            data->startle = 2 + (u8)(Rand_ZeroOne() * 4.0f);
        } else {
            GiveBackControl(who, data);
        }
    }
}

void Reactions_Ignite(PlayState* play, Actor* actor, s32 isFatal) {
    NpcData* data = GetNpcData(actor);

    if (data->burnTimer == 0) {
        data->burnTimer = BURN_FRAMES;
        Actor_PlaySfx(actor, NA_SE_EV_FLAME_IGNITION);
    }
    data->fire = 1.0f;
    data->burnIsFatal = isFatal;
    Reactions_Panic(play, actor);
}

// Someone can be dead while a Goron still holds on to them.
void Reactions_CountDeath(PlayState* play, Player* player, Actor* actor) {
    NpcData* data = GetNpcData(actor);

    data->isCounted = true;
    data->defeated = true;
    Wanted_AddCrime(actor, true);
    FreezeFrames_OnKill(play, actor);
    Respawn_OnDeath(play, actor);
    DetachNpcFromPlayer(player, actor);
    Cry(actor, data, CRY_DEATH);
}

void Reactions_DieAs(PlayState* play, Player* player, Actor* actor, DeathType deathType) {
    NpcData* data = GetNpcData(actor);

    if (data->isCounted) {
        DetachNpcFromPlayer(player, actor);
    } else {
        if (data->state != NPC_STATE_DYING) {
            Wanted_AddCrime(actor, true);
            FreezeFrames_OnKill(play, actor);
            Respawn_OnDeath(play, actor);
        }
        DetachNpcFromPlayer(player, actor);
        Cry(actor, data, CRY_DEATH);
    }
    data->defeated = true;
    data->state = NPC_STATE_DYING;
    data->timer = 0;
    data->fallAngle = 0;
    data->fallSpeed = 0;
    data->hasLanded = false;
    data->baseRot = actor->shape.rot;
    data->baseRot.x = data->baseRot.z = 0;

    data->deathType = deathType;
    data->hasPool = false;
    data->bounces = 0;
    data->hopPhase = 0;
    data->lift = 0.0f;
    data->limp = 0.0f;
    data->headLimb = 0;
    data->headRoll = Rand_CenteredFloat(0x5000);
    data->isRagdoll = false;
    if (data->isPosed) {
        data->kneel = 0.0f; // Kneels with his own legs
    }

    actor->gravity = -1.5f;
    actor->terminalVelocity = -20.0f;
    actor->world.rot.y = actor->yawTowardsPlayer + 0x8000;
    if (data->deathType == DEATH_BLOWN_AWAY) {
        // Face the player, so the body flips over backwards while it flies away.
        data->baseRot.y = actor->yawTowardsPlayer;
        actor->velocity.y = 13.0f;
        actor->speed = 8.0f;
    } else if (data->deathType == DEATH_FALL_BACK) {
        data->baseRot.y = actor->yawTowardsPlayer;
        actor->speed = 3.0f;
    }
}

void Reactions_Die(PlayState* play, Player* player, Actor* actor, u32 dmgFlags) {
    s32 type;

    if (dmgFlags & (DMG_EXPLOSIVES | DMG_POWDER_KEG | DMG_GORON_PUNCH | DMG_GORON_POUND | DMG_GORON_SPIKES)) {
        type = DEATH_BLOWN_AWAY;
    } else if (GetNpcData(actor)->burnTimer > 0) {
        type = DEATH_FALL_FORWARD;
    } else {
        type = (s32)(Rand_ZeroOne() * DEATH_RANDOM_COUNT);
        if (type >= DEATH_RANDOM_COUNT) {
            type = DEATH_FALL_BACK;
        }
    }
    Reactions_DieAs(play, player, actor, type);
}

// Someone who is dead already goes through the air again, also from where he lay.
void Reactions_ThrowBody(PlayState* play, Actor* actor, s16 yaw, f32 speed, f32 up) {
    NpcData* data = GetNpcData(actor);
    Vec3f zero = { 0.0f, 0.0f, 0.0f };
    Vec3f velocity;

    data->deathType = DEATH_BLOWN_AWAY;
    data->hasLanded = data->hasPool = false;
    data->bounces = 0;
    data->fallSpeed = 0;
    data->timer = CLAMP(data->timer, 5, 20);
    data->baseRot.y = yaw + 0x8000;
    actor->gravity = -1.5f;
    actor->terminalVelocity = -20.0f;
    actor->bgCheckFlags &= ~BGCHECKFLAG_GROUND;
    actor->world.rot.y = yaw;
    actor->speed = speed;
    actor->velocity.y = up;
    if (Guard_PushRagdoll(play, actor, data, &actor->world.pos, &zero)) {
        // Falls slower than the others
        velocity.x = Math_SinS(yaw) * speed * 1.5f;
        velocity.y = up * ((up > 0.0f) ? 1.2f : 1.45f);
        velocity.z = Math_CosS(yaw) * speed * 1.5f;
        Guard_ThrowRagdoll(actor, &zero, &velocity);
    }
}

void Reactions_GetChestPos(Actor* actor, Vec3f* pos) {
    NpcData* data = GetNpcData(actor);

    *pos = actor->world.pos;
    pos->y += data->dimYShift + (data->dimHeight * (0.62f - (KNEEL_DEPTH * data->kneel))) + data->lift;
}

// Arms, legs and head fly off in all directions, along with a lot of blood and chunks of meat.
void Reactions_Gib(PlayState* play, Player* player, Actor* actor) {
    NpcData* data = GetNpcData(actor);
    Vec3f pos;

    Reactions_GetChestPos(actor, &pos);
    Reactions_DieAs(play, player, actor, DEATH_BLOWN_AWAY);
    actor->velocity.y = 15.0f;
    actor->speed = 10.0f;
    if (Dismember_IsEnabled()) {
        data->severRequest = SEVER_ALL;
    }
    if (data->canBleed) {
        Blood_SpawnHit(play, &pos);
        Splatter_Spray(&pos, 45, 20.0f, 16.0f, 11.0f);
        Splatter_Spray(&pos, 25, 8.0f, 8.0f, 14.0f);
        Splatter_ChunksOf(actor, &pos, 18, 12.0f);
        Blood_SplashPlayer(play, &pos, 170.0f, 7, 1.3f);
        Splatter_Pool(play, &actor->world.pos, 45.0f);
    }
    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
}

s32 Reactions_CanBeDowned(NpcData* data) {
    return !data->isFloating && (data->burnTimer == 0) && (data->dimRadius < 70);
}

// Out of health, but not dead yet.
void Reactions_Down(PlayState* play, Actor* actor) {
    NpcData* data = GetNpcData(actor);

    data->state = NPC_STATE_DOWNED;
    data->timer = 0;
    data->kneel = 0.0f;
    data->lift = 0.0f;
    data->tilt = 0;
    data->sway = 0;
    data->hasPool = false;
    data->baseRot.x = data->baseRot.z = 0;
    data->baseRot.y = actor->yawTowardsPlayer;
    actor->speed = 0.0f;
    Cry(actor, data, CRY_HURT);
}

void Npc_StayInLevel(PlayState* play, Actor* actor, const Vec3f* prevPos) {
    CollisionPoly* poly;
    Vec3f above = *prevPos;
    f32 floorY;

    above.y += 20.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &above);
    actor->world.pos.x = prevPos->x;
    actor->world.pos.z = prevPos->z;
    if (floorY <= BGCHECK_Y_MIN) {
        actor->world.pos.y = prevPos->y;
        actor->velocity.y = 0.0f;
        return;
    }
    actor->floorHeight = floorY;
    if (actor->world.pos.y <= floorY) {
        actor->world.pos.y = floorY;
        actor->velocity.y = 0.0f;
        actor->bgCheckFlags |= BGCHECKFLAG_GROUND;
    }
}

static void MoveNpc(PlayState* play, Actor* actor, NpcData* data) {
    Vec3f prevPos = actor->world.pos;

    Actor_MoveWithGravity(actor);
    Actor_UpdateBgCheckInfo(play, actor, 26.0f, CLAMP(data->dimRadius, 10, 30), 0.0f,
                            UPDBGCHECKINFO_FLAG_1 | UPDBGCHECKINFO_FLAG_4);

    // Never leave the level or jump off something high.
    if ((actor->floorHeight <= BGCHECK_Y_MIN) || (!data->isFloating && ((actor->floorHeight - prevPos.y) < -80.0f))) {
        if (actor->floorHeight <= BGCHECK_Y_MIN) {
            Npc_StayInLevel(play, actor, &prevPos);
        } else {
            actor->world.pos.x = prevPos.x;
            actor->world.pos.z = prevPos.z;
        }
        data->runYaw += 0x6000;
    } else if (actor->bgCheckFlags & BGCHECKFLAG_WALL) {
        data->runYaw = actor->wallYaw + (s16)Rand_CenteredFloat(0x6000);
    }
}

static void SetHeightOffset(Actor* actor, NpcData* data, f32 offset) {
    actor->shape.yOffset = data->saved.yOffset + ((actor->scale.y > 0.0001f) ? (offset / actor->scale.y) : 0.0f);
}

static void ApplyPose(Actor* actor, NpcData* data) {
    if (Guard_PoseDowned(actor, data)) {
        SetHeightOffset(actor, data, data->lift);
        return;
    }
    actor->shape.rot.x = data->tilt;
    actor->shape.rot.y = data->baseRot.y;
    actor->shape.rot.z = data->sway;
    // The legs sink into the floor, which looks like kneeling with any model.
    SetHeightOffset(actor, data, data->lift - (data->dimHeight * KNEEL_DEPTH * data->kneel));
}

static void UpdateRunning(PlayState* play, Actor* actor, NpcData* data, f32 speed, f32 animSpeed) {
    data->hopPhase += 0x1800;
    Math_ScaledStepToS(&actor->world.rot.y, data->runYaw, 0xC00);
    actor->shape.rot.y = actor->world.rot.y;
    actor->gravity = data->isFloating ? 0.0f : -1.5f;
    actor->terminalVelocity = -20.0f;
    Math_StepToF(&actor->speed, speed, 1.0f);

    if (Guard_PoseRunning(actor, data)) {
        MoveNpc(play, actor, data);
        return;
    }

    // NPCs without a running animation hop and waddle instead.
    if (!data->hasRunAnimation && !data->isFloating) {
        SetHeightOffset(actor, data, fabsf(Math_SinS(data->hopPhase)) * 5.0f);
        actor->shape.rot.z = Math_SinS(data->hopPhase) * 0x700;
        actor->shape.rot.x = 0x600;
    }

    MoveNpc(play, actor, data);
    Animate(play, data, data->hasRunAnimation ? animSpeed : (animSpeed * 0.8f));
}

static void SpawnSmoke(PlayState* play, Actor* actor, NpcData* data) {
    static Color_RGBA8 sPrim = { 40, 40, 40, 160 };
    static Color_RGBA8 sEnv = { 10, 10, 10, 160 };
    Vec3f pos = actor->world.pos;
    Vec3f velocity = { 0.0f, 1.5f, 0.0f };
    Vec3f accel = { 0.0f, 0.1f, 0.0f };

    pos.x += Rand_CenteredFloat(data->dimRadius);
    pos.y += (data->state == NPC_STATE_PANIC) ? (data->dimHeight * 0.8f) : 8.0f;
    pos.z += Rand_CenteredFloat(data->dimRadius);
    func_800B0DE0(play, &pos, &velocity, &accel, &sPrim, &sEnv, 100, 12);
}

static void UpdatePanic(PlayState* play, Player* player, Actor* actor, NpcData* data) {
    s32 burning = data->burnTimer > 0;

    if (data->startle > 0) {
        // Look at what is going on first.
        Math_ScaledStepToS(&actor->shape.rot.y, actor->yawTowardsPlayer, 0x1000);
        actor->world.rot.y = actor->shape.rot.y;
        Animate(play, data, 0.5f);
        if (data->startle == 1) {
            Reactions_Panic(play, actor);
        } else {
            data->startle--;
        }
        return;
    }

    if (burning) {
        data->burnTimer--;
        Math_StepToF(&data->charred, 1.0f, 1.0f / (BURN_FRAMES * 0.7f));
        if ((data->burnTimer % 6) == 0) {
            SpawnSmoke(play, actor, data);
            data->runYaw += (s16)Rand_CenteredFloat(0x5000);
        }
        if (data->burnTimer == 0) {
            if (data->burnIsFatal) {
                data->burnTimer = 1; // Still counts as burning when choosing how to fall
                Reactions_Die(play, player, actor, 0);
                return;
            }
        }
        data->timer = MAX(data->timer, 20);
    } else {
        Math_StepToF(&data->fire, 0.0f, 0.05f);
    }

    if (DECR(data->cryTimer) == 0) {
        Cry(actor, data, CRY_SCREAM);
        data->cryTimer = burning ? 28 : (45 + (s16)(Rand_ZeroOne() * 20.0f));
    }

    if (!burning && (data->timer > 0) && ((data->timer % 20) == 0) && (actor->xzDistToPlayer < 250.0f) &&
        !(actor->bgCheckFlags & BGCHECKFLAG_WALL)) {
        data->runYaw = actor->yawTowardsPlayer + 0x8000 + (s16)Rand_CenteredFloat(0x3000);
    }

    if (CanRun(actor, data) && (burning || (GET_SETTING(u32, "run_away") == 0))) {
        UpdateRunning(play, actor, data, burning ? 6.5f : 5.5f, data->runSpeed);
    } else {
        Animate(play, data, 2.0f);
    }

    if (DECR(data->timer) == 0) {
        data->state = NPC_STATE_RETURNING;
        data->timer = RETURN_TIMEOUT;
    }
}

static void UpdateDowned(PlayState* play, Player* player, Actor* actor, NpcData* data) {
    data->timer++;
    Math_StepToF(&data->kneel, 1.0f, 0.14f);
    data->tilt = (s16)(0x900 * data->kneel) + (s16)(Math_SinS(data->timer * 0x500) * 0x180);
    data->sway = Math_SinS(data->timer * 0x320) * 0x240;
    actor->gravity = -1.5f;
    actor->terminalVelocity = -20.0f;
    actor->speed = 0.0f;
    MoveNpc(play, actor, data);
    Animate(play, data, 0.25f);
    ApplyPose(actor, data);

    if (data->canBleed) {
        if ((data->timer % 10) == 0) {
            Vec3f pos;

            Reactions_GetChestPos(actor, &pos);
            Blood_SpawnDroplets(play, &pos, 2, 1.5f, 2.0f);
        }
        if (data->timer == 25) {
            Splatter_Pool(play, &actor->world.pos, 26.0f);
        }
    }
    if ((data->timer % 60) == 40) {
        Cry(actor, data, CRY_HURT);
    }
    if (data->timer >= BLEED_OUT_FRAMES) {
        Reactions_DieAs(play, player, actor, DEATH_FALL_FORWARD);
    }
}

static void UpdateReturning(PlayState* play, Actor* actor, NpcData* data) {
    f32 dist = Math_Vec3f_DistXZ(&actor->world.pos, &data->saved.pos);

    Math_StepToF(&data->fire, 0.0f, 0.05f);
    if (data->isSent) {
        data->timer = RETURN_TIMEOUT; // Keeps walking until nobody is looking
    }
    if ((dist < 8.0f) || (DECR(data->timer) == 0)) {
        GiveBackControl(actor, data);
        return;
    }
    data->runYaw = Math_Vec3f_Yaw(&actor->world.pos, &data->saved.pos);
    UpdateRunning(play, actor, data, MIN(3.5f, dist), data->runSpeed * 0.6f);
}

static void Land(PlayState* play, Actor* actor, NpcData* data) {
    data->hasLanded = true;
    Actor_PlaySfx(actor, NA_SE_EV_HUMAN_BOUND);
    Actor_SpawnFloorDustRing(play, actor, &actor->world.pos, data->dimRadius, 6, 3.0f, 100, 10, true);
    if (data->canBleed && (data->charred < 0.5f)) {
        Vec3f pos = actor->world.pos;

        pos.y += 6.0f;
        Blood_SpawnDroplets(play, &pos, 8, 3.0f, 4.0f);
        Splatter_Spray(&pos, 12, 9.0f, 5.0f, 9.0f);
    }
}

// Tips the body over like a falling tree, with a small bounce at the end. Returns true once it lies still.
static s32 TipOver(PlayState* play, Actor* actor, NpcData* data) {
    if (data->hasLanded && (data->fallSpeed == 0)) {
        return true;
    }

    data->fallSpeed += 0x120;
    data->fallAngle = MIN(data->fallAngle + data->fallSpeed, 0x4000);
    if (data->fallAngle >= 0x4000) {
        if (!data->hasLanded) {
            Land(play, actor, data);
            data->fallSpeed = -0x380;
        } else {
            data->fallSpeed = 0;
        }
    }
    return false;
}


#define BOUNCES 2 // After a kick down to the ground: a real one, and a small one after it

// The rest of the landing is up to the caller. The result is how fast he goes up again.
static f32 Bounce(PlayState* play, Actor* actor, NpcData* data) {
    s32 isFirst = data->bounces == BOUNCES;

    data->bounces--;
    if (!isFirst) {
        Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);
        Actor_SpawnFloorDustRing(play, actor, &actor->world.pos, data->dimRadius, 4, 2.0f, 80, 8, true);
    }
    return isFirst ? 8.5f : 4.2f;
}

void Reactions_SetBounces(Actor* actor) {
    GetNpcData(actor)->bounces = BOUNCES;
}

static void UpdateDeath(PlayState* play, Player* player, Actor* actor, NpcData* data) {
    s32 onGround = actor->bgCheckFlags & BGCHECKFLAG_GROUND;
    s32 sideways = false;
    s32 direction = -1; // Backwards
    s32 still = false;
    s32 fallAngle;

    data->timer++;
    if (data->gibTimer > 0) {
        // The torso goes once the limbs are off.
        data->gibTimer--;
        if ((data->severRequest == SEVER_NONE) || (data->gibTimer == 0)) {
            s32 i;

            data->gibTimer = 0;
            data->severRequest = SEVER_NONE;
            data->isEaten = true;
            for (i = 0; i < data->pieceCount; i++) {
                data->pieces[i].bleedTimer = 0; // No stumps to bleed from
            }
        }
    }
    if (Dismember_UpdateCut(play, actor, data)) {
        if ((data->timer >= BODY_VANISH_FRAMES) && Respawn_BodiesVanish()) {
            DefeatNpc(play, player, actor);
        }
        data->timer = MIN(data->timer, 1000);
        return;
    }
    if (data->isHalved && (data->timer < LEGS_STAND_FRAMES)) {
        // The legs don't know yet.
        actor->speed = 0.0f;
        actor->shape.rot.x = Math_SinS(data->timer * 0xA00) * (data->timer * 0x28);
        MoveNpc(play, actor, data);
        return;
    }
    if (data->timer == (data->isHalved ? LEGS_STAND_FRAMES : 1)) {
        Guard_StartRagdoll(play, actor, data);
    }

    if (data->burnTimer > 0) {
        Math_StepToF(&data->charred, 1.0f, 0.05f);
        if (data->timer > 25) {
            Math_StepToF(&data->fire, 0.0f, 1.0f / FIRE_FADE_FRAMES);
        }
        if (((data->timer % 8) == 0) && (data->timer < 160)) {
            SpawnSmoke(play, actor, data);
        }
    }

    if (data->isRagdoll) {
        still = Guard_UpdateRagdoll(play, actor, data);
        DECR(data->hopPhase);
        if ((data->ragdollImpact > 5.0f) && (data->bounces > 0)) {
            Vec3f zero = { 0.0f, 0.0f, 0.0f };
            Vec3f up = { 0.0f, 0.0f, 0.0f };

            up.x = Math_SinS(actor->world.rot.y) * 3.0f;
            up.z = Math_CosS(actor->world.rot.y) * 3.0f;
            up.y = Bounce(play, actor, data) * 1.15f;
            Guard_ThrowRagdoll(actor, &zero, &up);
        }
        if (data->ragdollImpact > 2.5f) {
            if (!data->hasLanded) {
                Land(play, actor, data);
                data->hopPhase = 6;
                if ((data->ragdollImpact > 20.0f) && data->canBleed && (data->charred < 0.5f)) {
                    // Splat, after a fall from a helicopter
                    Vec3f pos = actor->world.pos;

                    pos.y += 6.0f;
                    Actor_PlaySfx(actor, NA_SE_EN_CUTBODY);
                    Splatter_Spray(&pos, 30, 14.0f, 9.0f, 11.0f);
                    Splatter_ChunksOf(actor, &pos, 6, 7.0f);
                    Splatter_Pool(play, &actor->world.pos, 55.0f);
                }
            } else if ((data->ragdollImpact > 4.0f) && (data->hopPhase == 0)) {
                Actor_PlaySfx(actor, NA_SE_PL_BODY_HIT);
                data->hopPhase = 6;
            }
        }
        if (still && !data->hasPool) {
            data->hasPool = true;
            if (data->canBleed && (data->charred < 0.5f)) {
                Splatter_Pool(play, &actor->world.pos, 38.0f + (Rand_ZeroOne() * 14.0f));
            }
        }
        if ((data->timer >= BODY_VANISH_FRAMES) && Respawn_BodiesVanish()) {
            DefeatNpc(play, player, actor);
        }
        data->timer = MIN(data->timer, 1000);
        return;
    }

    // The body goes limp.
    if (data->timer < 16) {
        Animate(play, data, 1.0f - (data->timer / 16.0f));
    }

    if (data->hasLanded) {
        Math_StepToF(&data->limp, 1.0f, 1.0f / 14.0f);
    }

    switch (data->deathType) {
        case DEATH_FALL_FORWARD:
            // Sway on the spot first.
            direction = 1;
            if (data->timer < 14) {
                actor->shape.rot.z = Math_SinS(data->timer * 0x1000) * 0x500;
            } else {
                actor->shape.rot.z = 0;
                still = TipOver(play, actor, data);
            }
            break;
        case DEATH_SPIN:
            // Twirl around, then drop sideways.
            sideways = true;
            if (data->timer < 20) {
                data->baseRot.y += 0x1C00 - (data->timer * 0x120);
            } else {
                still = TipOver(play, actor, data);
            }
            break;
        case DEATH_FALL_SIDEWAYS:
            sideways = true;
            still = TipOver(play, actor, data);
            break;
        case DEATH_BLOWN_AWAY:
            if (!data->hasLanded) {
                data->fallAngle += 0xA00; // Somersault
                // Where the level ends there is nothing to land on.
                if ((onGround && (data->timer > 3)) || ((actor->floorHeight <= BGCHECK_Y_MIN) && (data->timer > 14)) || (data->timer > 90)) {
                    Land(play, actor, data);
                    data->fallAngle = 0x4000;
                    actor->velocity.y = 4.0f;
                    data->fallSpeed = 1;
                }
            } else {
                still = onGround && (actor->speed == 0.0f);
            }
            break;
        default:
            still = TipOver(play, actor, data);
            break;
    }

    if ((data->bounces > 0) && onGround && (data->hasLanded || (data->deathType != DEATH_BLOWN_AWAY))) {
        actor->velocity.y = Bounce(play, actor, data);
        still = false;
    }

    actor->shape.rot.y = data->baseRot.y;
    fallAngle = data->fallAngle;
    if (data->hasLanded && !onGround) {
        fallAngle -= (s32)(CLAMP(actor->velocity.y, -8.0f, 8.5f) * 0x110); // Flops while it bounces
    }
    if (data->twitch > 0.0f) {
        // Jerks after a bullet or a blow
        f32 twitch = Corpse_GetTwitch(data);

        fallAngle -= (s32)(fabsf(twitch) * 0x700);
        actor->shape.rot.y += (s16)(twitch * 0x500);
        Math_StepToF(&data->twitch, 0.0f, 0.08f);
    }
    if (sideways) {
        actor->shape.rot.x = 0;
        actor->shape.rot.z = fallAngle;
    } else {
        actor->shape.rot.x = direction * fallAngle;
        if (data->deathType != DEATH_FALL_FORWARD) {
            actor->shape.rot.z = 0;
        }
    }
    // A lying body turns around its feet, so raise it or half of it would be inside the floor.
    Math_StepToF(&data->kneel, 0.0f, 0.08f);
    SetHeightOffset(actor, data,
                    (fabsf(Math_SinS(data->fallAngle)) * CLAMP(data->dimRadius * 0.3f, 4.0f, 14.0f)) -
                        (data->dimHeight * KNEEL_DEPTH * data->kneel));

    if (still && onGround && !data->hasPool) {
        data->hasPool = true;
        if (data->canBleed && (data->charred < 0.5f)) {
            Splatter_Pool(play, &actor->world.pos, 38.0f + (Rand_ZeroOne() * 14.0f));
        }
    }

    if (onGround && ((data->deathType != DEATH_BLOWN_AWAY) || data->hasLanded)) {
        Math_StepToF(&actor->speed, 0.0f, 0.4f);
    }
    if (!still || !onGround || data->isPushed) {
        data->isFloating = true; // Bodies may fall off ledges
        MoveNpc(play, actor, data);
        if ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) && (actor->speed == 0.0f)) {
            data->isPushed = false;
        }
    }

    if ((data->timer >= BODY_VANISH_FRAMES) && Respawn_BodiesVanish()) {
        DefeatNpc(play, player, actor);
    } else if (data->timer > 1000) {
        data->timer = 1000;
    }
}

// Putting on a mask or showing an item counts as a scene too, but nobody has to be anywhere for that.
static s32 IsStoryScene(PlayState* play) {
    static u8 sHarmless[] = { PLAYER_CS_ID_ITEM_OCARINA, PLAYER_CS_ID_ITEM_GET, PLAYER_CS_ID_ITEM_BOTTLE,
                              PLAYER_CS_ID_ITEM_SHOW, PLAYER_CS_ID_MASK_TRANSFORMATION };
    s16 csId = CutsceneManager_GetCurrentCsId();
    u32 i;

    if (play->csCtx.state != CS_STATE_IDLE) {
        return true;
    }
    if (csId == CS_ID_NONE) {
        return false;
    }
    for (i = 0; i < ARRAY_COUNT(sHarmless); i++) {
        if (csId == play->playerCsIds[sHarmless[i]]) {
            return false;
        }
    }
    return true;
}

static void RunNpc(Actor* thisx, PlayState* play) {
    NpcData* data = GetNpcData(thisx);
    Player* player = GET_PLAYER(play);

    if (data->state == NPC_STATE_DYING) {
        UpdateDeath(play, player, thisx, data);
        return;
    }

    if (data->state == NPC_STATE_EXECUTED) {
        if (Grab_IsVictim(thisx) || Izuna_IsVictim(thisx) || GunExec_IsVictim(thisx) || Burrow_IsVictim(thisx) ||
            Sprout_IsHost(thisx)) {
            return; // Moved by goron_grab.c, izuna.c, gun_executions.c, burrow.c or sprout.c
        }
        if (Execution_IsActive()) {
            ApplyPose(thisx, data);
        } else {
            Reactions_DieAs(play, player, thisx, DEATH_FALL_BACK);
        }
        return;
    }

    if ((data->state == NPC_STATE_PANIC) || (data->state == NPC_STATE_FIGHT)) {
        s32 isNear = Sprout_Distract(thisx);

        if (data->isOnSprout && !isNear) {
            data->isOnSprout = false;
            if ((data->state == NPC_STATE_FIGHT) && (Wanted_GetStars() == 0)) {
                Reactions_Return(thisx); // It's gone, and the player did nothing.
            }
        }
    }

    // Story scenes need everyone in place.
    if (IsStoryScene(play)) {
        if (data->state == NPC_STATE_DOWNED) {
            data->damageTaken = 0;
        }
        GiveBackControl(thisx, data);
        return;
    }

    if (data->state == NPC_STATE_FIGHT) {
        if (Link_IsPuppet(data)) {
            return; // His fight is in the other game.
        }
        Guard_UpdateFight(play, player, thisx, data);
    } else if (data->state == NPC_STATE_DOWNED) {
        UpdateDowned(play, player, thisx, data);
    } else if (data->state == NPC_STATE_PANIC) {
        UpdatePanic(play, player, thisx, data);
    } else {
        UpdateReturning(play, thisx, data);
    }
}

// Someone who is dying does that in both games by himself. Only what starts it is passed on.
static void Npc_Update(Actor* thisx, PlayState* play) {
    s32 isDying = GetNpcData(thisx)->state == NPC_STATE_DYING;

    Link_SetQuiet(isDying ? 1 : 0);
    RunNpc(thisx, play);
    Link_SetQuiet(isDying ? -1 : 0);
}

#define FLAME_COUNT 10
#define MARKER_RIM 12

// A pulsing red light on the chest of someone who can be executed.
static void DrawDeathblowMarker(PlayState* play, Actor* actor, NpcData* data) {
    static Vtx sVtx[1 + MARKER_RIM];
    static s32 sReady = false;
    f32 scale = 0.09f + (Math_SinS(play->gameplayFrames * 0x1400) * 0.02f);
    Vec3f pos;
    Vec3f toEye;
    f32 dist;
    s32 i;

    if (!sReady) {
        for (i = 0; i <= MARKER_RIM; i++) {
            s16 angle = i * (0x10000 / MARKER_RIM);

            sVtx[i].v.ob[0] = (i == 0) ? 0 : (s16)(Math_SinS(angle) * 100.0f);
            sVtx[i].v.ob[1] = (i == 0) ? 0 : (s16)(Math_CosS(angle) * 100.0f);
            sVtx[i].v.cn[0] = 255;
            sVtx[i].v.cn[1] = (i == 0) ? 190 : 0;
            sVtx[i].v.cn[2] = (i == 0) ? 170 : 0;
            sVtx[i].v.cn[3] = (i == 0) ? 255 : 0;
        }
        sReady = true;
    }

    // Move it out of the body, towards the camera.
    Reactions_GetChestPos(actor, &pos);
    toEye.x = play->view.eye.x - pos.x;
    toEye.y = play->view.eye.y - pos.y;
    toEye.z = play->view.eye.z - pos.z;
    dist = sqrtf(SQ(toEye.x) + SQ(toEye.y) + SQ(toEye.z));
    if ((dist < 40.0f) || (dist > 1200.0f)) {
        return;
    }
    dist = (data->dimRadius + 10.0f) / dist;
    pos.x += toEye.x * dist;
    pos.y += toEye.y * dist;
    pos.z += toEye.z * dist;

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Gfx_SetupDL25_Xlu(play->state.gfxCtx);
    Matrix_Translate(pos.x, pos.y, pos.z, MTXMODE_NEW);
    Matrix_ReplaceRotation(&play->billboardMtxF);
    Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    gDPSetRenderMode(POLY_XLU_DISP++, G_RM_PASS, G_RM_AA_ZB_XLU_SURF2);
    gDPSetCombineLERP(POLY_XLU_DISP++, 0, 0, 0, SHADE, 0, 0, 0, SHADE, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPVertex(POLY_XLU_DISP++, sVtx, 1 + MARKER_RIM, 0);
    for (i = 0; i < MARKER_RIM; i++) {
        gSP1Triangle(POLY_XLU_DISP++, 0, 1 + i, 1 + ((i + 1) % MARKER_RIM), 0);
    }
    gDPPipeSync(POLY_XLU_DISP++);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING | G_FOG);
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
}

static void Npc_Draw(Actor* thisx, PlayState* play) {
    // Where the flames are, relative to the NPC's radius and height.
    static Vec3f sFlameOffsets[FLAME_COUNT] = {
        { 0.0f, 0.95f, 0.0f },  { 0.4f, 0.75f, 0.2f },  { -0.4f, 0.7f, -0.2f }, { 0.2f, 0.6f, -0.4f },
        { -0.3f, 0.5f, 0.4f },  { 0.5f, 0.45f, 0.0f },  { -0.5f, 0.35f, 0.0f }, { 0.1f, 0.3f, 0.4f },
        { 0.3f, 0.12f, -0.2f }, { -0.3f, 0.08f, 0.1f },
    };
    static Vec3f sFlamePos[FLAME_COUNT];
    NpcData* data = GetNpcData(thisx);
    s32 i;

    if ((data->fire > 0.0f) && (thisx->scale.x > 0.0001f) && (thisx->scale.y > 0.0001f)) {
        for (i = 0; i < FLAME_COUNT; i++) {
            Vec3f offset;

            offset.x = (sFlameOffsets[i].x * data->dimRadius) / thisx->scale.x;
            offset.y = ((sFlameOffsets[i].y * data->dimHeight) + data->dimYShift) / thisx->scale.y;
            offset.z = (sFlameOffsets[i].z * data->dimRadius) / thisx->scale.x;
            Matrix_MultVec3f(&offset, &sFlamePos[i]);
        }
    }

    // Burnt NPCs are covered in thick black fog. The closer the end of the fog is to 1000, the darker they get.
    if (data->charred > 0.0f) {
        s32 fogEnd = 1060 + (s32)((1.0f - data->charred) * 3500.0f);

        OPEN_DISPS(play->state.gfxCtx);
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetFogColor(POLY_OPA_DISP++, 0, 0, 0, 255);
        gSPFogPosition(POLY_OPA_DISP++, 0, fogEnd);
        CLOSE_DISPS(play->state.gfxCtx);
    }

    Dismember_Draw(thisx, play, data);

    if (data->charred > 0.0f) {
        func_800AE5A0(play);
    }

    // Not while someone else is already busy with them
    if ((data->state == NPC_STATE_DOWNED) && (GunExec_GetPose(thisx, &i) == NULL)) {
        DrawDeathblowMarker(play, thisx, data);
    }

    if (data->fire > 0.0f) {
        Matrix_Push();
        Actor_DrawDamageEffects(play, thisx, sFlamePos, FLAME_COUNT, CLAMP(data->dimHeight / 90.0f, 0.35f, 1.1f), 0.0f,
                                data->fire, ACTOR_DRAW_DMGEFF_FIRE);
        Matrix_Pop();
    }
}
