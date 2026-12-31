#include "gun_sound.h"
#include "base.h"
#include "audio/playback.h"
#include "audio/soundfont.h"
#include "vehicle_sound.h"
#include "zelda_arena.h"

// The guns use sound effects that are a single note and almost never heard: a horse for the shots (Epona is a car now), the
// warning of the camera for a deep boom below explosions, and a rooster for everything else. Their instruments are swapped for as long as a sound needs to start.
// See vehicle_sound.c for why the samples have to be copied.

#define GUN_FONT 0
#define OUTPUT_RATE 32000.0f
#define SWAP_FRAMES 8

typedef struct {
    AdpcmBookHeader header;
    s16 values[ENGINE_SOUND_PREDICTORS * 16];
} GunBook;

typedef struct {
    AdpcmLoop loop;
    GunBook book;
    u8 data[1]; // And the rest of it
} LoadedGunSound;

typedef struct {
    LoadedGunSound* loaded;
    s32 wait; // Frames before trying again
    f32 pitch;
    f32 loudness; // From 0 to 1, which is exactly as loud as the sample
    f32 pan;      // From -1 for the left to 1
    Sample sample;
    Instrument instrument;
    AdpcmLoop safeLoop; // These two always stay in memory.
    GunBook safeBook;
} GunSound;

typedef struct {
    s32 instrument;
    u16 sfxId;
    Instrument* original;
    s16 timer;
    u8 next;
    Vec3f pos[2]; // Taking turns, so that a sound doesn't cut off the end of the last one
} GunSlot;

static GunSound sSounds[GUN_SOUND_MAX];
typedef enum {
    SLOT_SHOT,
    SLOT_CLICK,
    SLOT_BOOM,
    SLOT_GUNNER,
    SLOT_ROTOR,
    SLOT_BEAST,
    SLOT_TAP,
    SLOT_MAX,
} GunSlotId;

static GunSlot sSlots[SLOT_MAX] = {
    { .instrument = 50, .sfxId = NA_SE_IT_INGO_HORSE_NEIGH },
    { .instrument = 61, .sfxId = NA_SE_EV_CHICKEN_CRY_M },
    { .instrument = 90, .sfxId = NA_SE_SY_ATTENTION_URGENCY },
    { .instrument = 76, .sfxId = NA_SE_EV_METALDOOR_STOP }, // Of a door inside the Pirates' Fortress
    { .instrument = 118, .sfxId = NA_SE_EV_DUMMY_383 - SFX_FLAG }, // Holds a note. Only a seesaw in a temple sounds like it.
    { .instrument = 38, .sfxId = NA_SE_IT_ARROW_STICK_HRAD },
    { .instrument = 98, .sfxId = NA_SE_EV_FAIVE_LUPY_COUNT }, // Counts rupees at one place.
};
// All helicopters together are one sound that never stops, or they would only blur each other.
#define ROTOR_FRAMES 4 // How long it still plays when nobody asks for it anymore

static f32 sRotorPower; // The sum of the squares
static f32 sRotorPan;
static f32 sRotorPitch;
static f32 sRotorBest;
static s32 sRotorTime;

static s32 sDuck; // Frames until the music is back
static EnvelopePoint sEnvelope[] = { { 1, 32700 }, { 1000, 32700 }, { -1, 0 } };

static Instrument** GetSlot(s32 index) {
    SoundFont* font;

    if (gAudioCtx.soundFontList == NULL) {
        return NULL;
    }
    font = &gAudioCtx.soundFontList[GUN_FONT];
    if ((font->instruments == NULL) || (font->numInstruments <= index) || (font->instruments[index] == NULL)) {
        return NULL;
    }
    return &font->instruments[index];
}

static s32 IsOurs(Instrument* instrument) {
    s32 i;

    for (i = 0; i < GUN_SOUND_MAX; i++) {
        if (instrument == &sSounds[i].instrument) {
            return true;
        }
    }
    return false;
}

static void Restore(GunSlot* slot) {
    Instrument** instrument = GetSlot(slot->instrument);

    if ((instrument != NULL) && IsOurs(*instrument)) {
        *instrument = slot->original;
    }
    slot->timer = 0;
}

static s32 Load(GunSound* sound, const GunSoundData* data) {
    s32 size = data->sampleCount / 16 * 9;
    s32 loadedSize = ALIGN16(sizeof(LoadedGunSound) + size + 32); // The hardware reads a little past the end.
    LoadedGunSound* loaded;
    TunedSample tuned;
    size_t maxFree;
    size_t allFree;
    size_t allUsed;

    if (sound->loaded != NULL) {
        return true;
    }
    if (sound->wait > 0) {
        return false;
    }
    // Leave enough for whatever else has to appear in this area.
    ZeldaArena_GetSizes(&maxFree, &allFree, &allUsed);
    loaded = (maxFree > (size_t)(loadedSize + 0x8000)) ? ZeldaArena_Malloc(loadedSize) : NULL;
    if ((loaded == NULL) || (((uintptr_t)loaded + loadedSize) > 0x81000000)) {
        if (loaded != NULL) {
            ZeldaArena_Free(loaded);
        }
        sound->wait = 100;
        return false;
    }
    bzero(loaded, loadedSize);
    Lib_MemCpy(loaded->data, (void*)data->data, size);
    Lib_MemCpy(loaded->book.values, (void*)gEngineSoundBook, sizeof(gEngineSoundBook));
    loaded->book.header.order = 2;
    loaded->book.header.numPredictors = ENGINE_SOUND_PREDICTORS;
    loaded->loop.header.loopEnd = data->sampleCount; // Plays once
    loaded->loop.header.sampleEnd = data->sampleCount;
    if (data->loop != NULL) {
        loaded->loop.header.count = 0xFFFFFFFF;
        Lib_MemCpy(loaded->loop.predictorState, (void*)data->loop, sizeof(loaded->loop.predictorState));
    }

    bzero(&sound->sample, sizeof(sound->sample));
    sound->sample.codec = CODEC_ADPCM;
    sound->sample.medium = MEDIUM_RAM;
    sound->sample.isRelocated = true;
    sound->sample.size = size;
    sound->sample.sampleAddr = loaded->data;
    sound->sample.loop = &loaded->loop;
    sound->sample.book = (AdpcmBook*)&loaded->book;
    sound->safeLoop = loaded->loop;
    sound->safeBook = loaded->book;

    tuned.sample = &sound->sample;
    tuned.tuning = data->rate / OUTPUT_RATE;
    bzero(&sound->instrument, sizeof(sound->instrument));
    sound->instrument.isRelocated = true;
    sound->instrument.normalRangeHi = 127;
    sound->instrument.adsrDecayIndex = 250; // Gone within a frame when the next shot replaces it. Otherwise they pile up.
    sound->instrument.envelope = sEnvelope;
    sound->instrument.lowPitchTunedSample = tuned;
    sound->instrument.normalPitchTunedSample = tuned;
    sound->instrument.highPitchTunedSample = tuned;
    sound->loaded = loaded;
    return true;
}

static void PlayInSlot(GunSlot* slot, Vec3f* projectedPos, GunSoundId id, f32 pitch, f32 loudness) {
    static f32 sOne = 1.0f; // More than this is ignored by the game: the sound gets the volume of whatever played before it.
    static const u16 sFallback[GUN_SOUND_DATA_MAX] = {
        NA_SE_IT_BOMB_EXPLOSION,   NA_SE_IT_BOMB_EXPLOSION, NA_SE_IT_BOMB_EXPLOSION,     NA_SE_IT_BOMB_EXPLOSION,
        NA_SE_IT_HOOKSHOT_RECEIVE,
        NA_SE_IT_HOOKSHOT_READY,   NA_SE_IT_HOOKSHOT_READY, NA_SE_IT_HOOKSHOT_READY,     NA_SE_IT_HOOKSHOT_READY,
        NA_SE_IT_HOOKSHOT_RECEIVE, NA_SE_IT_HOOKSHOT_READY, NA_SE_EV_BOMB_BOUND,
        NA_SE_IT_BIG_BOMB_EXPLOSION, NA_SE_EV_FLAME_IGNITION, NA_SE_EV_FLAME_IGNITION,
        NA_SE_EN_KAICHO_CRY,       NA_SE_EN_KAICHO_ATTACK,  NA_SE_EN_KAICHO_ATTACK,      NA_SE_EN_MIZUBABA1_MOUTH,
        NA_SE_EN_DODO_M_EAT,       NA_SE_EN_CUTBODY,        NA_SE_IT_HOOKSHOT_READY,
        NA_SE_IT_BOMB_EXPLOSION,
    };
    Instrument** instrument = GetSlot(slot->instrument);
    u16 sfxId = slot->sfxId;
    s32 i = slot->next;

    if ((instrument != NULL) && Load(&sSounds[id], &gGunSounds[id])) {
        if (!IsOurs(*instrument)) {
            slot->original = *instrument;
        }
        *instrument = &sSounds[id].instrument;
        slot->timer = SWAP_FRAMES;
        sSounds[id].pitch = pitch;
        sSounds[id].loudness = loudness;
    } else {
        Restore(slot);
        sfxId = sFallback[id]; // No memory left in this area
    }
    if (slot != &sSlots[SLOT_SHOT]) {
        slot->next ^= 1; // But a shot replaces the last one.
    }
    slot->pos[i] = *projectedPos;
    AudioSfx_PlaySfx(sfxId, &slot->pos[i], 4, &sOne, &sOne, &gSfxDefaultReverb);
}

// The game changes the pitch, volume and tone of every sound effect: a bit random, softer in the middle than at the sides, with
// the echo of the area. That makes a gun dull, so its samples go to the mixer exactly as they are. This runs on the audio thread.
static Note* sMixedNote;
static NoteSampleState* sMixedState;
static s32 sIsMuted;

typedef struct {
    u8 reverb;
    u8 gain;
    u8 pan;
    u8 surround;
    StereoData stereo;
    f32 frequency;
    f32 velocity;
} NoteMix; // The start of NoteSubAttributes in playback.c

RECOMP_HOOK("AudioPlayback_InitSampleState") void GunSound_BeforeMix(Note* note, NoteSampleState* state, NoteMix* mix) {
    sMixedNote = note;
    sMixedState = state;
    sIsMuted = (mix->velocity <= 0.0f) || (mix->frequency <= 0.0f);
}

RECOMP_HOOK_RETURN("AudioPlayback_InitSampleState") void GunSound_AfterMix(void) {
    NoteSampleState* state = sMixedState;
    uintptr_t tuned = (uintptr_t)sMixedNote->sampleState.tunedSample;
    GunSound* sound;
    f32 pitch;
    f32 volume;

    if (sIsMuted || sMixedNote->sampleState.bitField1.isSyntheticWave || (tuned < (uintptr_t)&sSounds[0]) ||
        (tuned >= (uintptr_t)&sSounds[GUN_SOUND_MAX])) {
        return;
    }
    sound = &sSounds[(tuned - (uintptr_t)&sSounds[0]) / sizeof(GunSound)];
    pitch = sound->instrument.normalPitchTunedSample.tuning * sound->pitch;
    volume = sound->loudness * sMixedNote->playbackState.adsr.current * 4095.0f;
    state->frequencyFixedPoint = (u16)(CLAMP(pitch, 0.1f, 1.9f) * 32768.0f);
    volume = CLAMP(volume, 0.0f, 4095.0f);
    state->targetVolLeft = (u16)(volume * (1.0f - (CLAMP(sound->pan, 0.0f, 1.0f) * 0.6f)));
    state->targetVolRight = (u16)(volume * (1.0f + (CLAMP(sound->pan, -1.0f, 0.0f) * 0.6f)));
    state->bitField0.strongLeft = state->bitField0.strongRight = false;
    state->bitField1.hasTwoParts = false;
    state->bitField1.useHaasEffect = false;
    state->haasEffectLeftDelaySize = state->haasEffectRightDelaySize = 0;
    state->targetReverbVol = 0;
    state->gain = 0;
    state->filter = NULL;
    state->combFilterSize = 0;
    state->combFilterGain = 0;
    state->surroundEffectIndex = 0xFF;
}

// The music steps back for a moment, so that nothing is as loud as the guns.
static void Duck(s32 frames) {
    if (sDuck == 0) {
        AudioSeq_SetVolumeScale(SEQ_PLAYER_BGM_MAIN, VOL_SCALE_INDEX_SFX, 0x28, 2);
    }
    sDuck = MAX(sDuck, frames);
}

// A shot is just its sample at full volume, once. Anything else at the same time only makes it less sharp.
void GunSound_Play(Vec3f* projectedPos, GunSoundId id, f32 pitch, f32 loudness) {
    s32 isShot = (id <= GUN_SOUND_REVOLVER) || (id == GUN_SOUND_CANNON);

    PlayInSlot(&sSlots[isShot ? SLOT_SHOT : SLOT_CLICK], projectedPos, id, pitch, loudness);
    if (isShot) {
        Duck(16);
    }
}

void GunSound_FadeFlame(void) {
    sSounds[GUN_SOUND_FLAME].loudness *= 0.6f;
}

// The gunners of the helicopters have the same gun, but their shots may not cut off those of the player.
s32 GunSound_PlayGunner(f32 loudness, f32 pan) {
    static Vec3f sPos;
    static f32 sOne = 1.0f;
    GunSound* ak = &sSounds[GUN_SOUND_AK];
    GunSound* sound = &sSounds[GUN_SOUND_GUNNER];
    GunSlot* slot = &sSlots[SLOT_GUNNER];
    Instrument** instrument = GetSlot(slot->instrument);

    if ((instrument == NULL) || !Load(ak, &gGunSounds[GUN_SOUND_AK])) {
        return false;
    }
    if (sound->loaded == NULL) {
        // One copy of the sample is enough for both.
        *sound = *ak;
        sound->instrument.lowPitchTunedSample.sample = &sound->sample;
        sound->instrument.normalPitchTunedSample.sample = &sound->sample;
        sound->instrument.highPitchTunedSample.sample = &sound->sample;
    }
    if (!IsOurs(*instrument)) {
        slot->original = *instrument;
    }
    *instrument = &sound->instrument;
    slot->timer = SWAP_FRAMES;
    sound->pitch = 1.0f;
    sound->loudness = loudness;
    sound->pan = pan;
    AudioSfx_PlaySfx(slot->sfxId, &sPos, 4, &sOne, &sOne, &gSfxDefaultReverb);
    return true;
}

s32 GunSound_PlayBeast(GunSoundId id, f32 pitch, f32 loudness, f32 pan) {
    static Vec3f sPos;

    if (!Load(&sSounds[id], &gGunSounds[id])) {
        return false;
    }
    sSounds[id].pan = pan;
    PlayInSlot(&sSlots[SLOT_BEAST], &sPos, id, pitch, loudness);
    return true;
}

// Its feet, which are a lot faster than its voice
s32 GunSound_PlayTap(f32 pitch, f32 loudness, f32 pan) {
    static Vec3f sPos;

    if (!Load(&sSounds[GUN_SOUND_TAP], &gGunSounds[GUN_SOUND_TAP])) {
        return false;
    }
    sSounds[GUN_SOUND_TAP].pan = pan;
    PlayInSlot(&sSlots[SLOT_TAP], &sPos, GUN_SOUND_TAP, pitch, loudness);
    return true;
}

// The game's own explosions, a bit deeper and all at once. The bomb that does the damage plays another one.
void GunSound_PlayExplosion(f32 near) {
    static Vec3f sPos;
    static f32 sDeep = 0.72f;
    static f32 sDeeper = 0.6f;
    static f32 sVolume;

    sVolume = 0.65f + (CLAMP(near, 0.0f, 1.0f) * 0.35f);
    AudioSfx_PlaySfx(NA_SE_IT_BIG_BOMB_EXPLOSION, &sPos, 4, &sDeep, &sVolume, &gSfxDefaultReverb);
    AudioSfx_PlaySfx(NA_SE_EV_EXPLOSION, &sPos, 4, &sDeeper, &sVolume, &gSfxDefaultReverb);
    if ((near > 0.5f) && Load(&sSounds[GUN_SOUND_BIG_BOOM], &gGunSounds[GUN_SOUND_BIG_BOOM])) {
        PlayInSlot(&sSlots[SLOT_BOOM], &sPos, GUN_SOUND_BIG_BOOM, 1.0f, 0.55f);
    }
    Duck(30);
}

s32 GunSound_AddRotor(f32 loudness, f32 pan, f32 pitch) {
    if (!Load(&sSounds[GUN_SOUND_ROTOR], &gRotorSound)) {
        return false;
    }
    if (loudness > sRotorBest) {
        sRotorBest = loudness;
        sRotorPitch = pitch; // Of the nearest one
    }
    sRotorPower += SQ(loudness);
    sRotorPan += SQ(loudness) * pan;
    return true;
}

static void UpdateRotor(void) {
    static Vec3f sPos;
    static f32 sOne = 1.0f;
    GunSound* sound = &sSounds[GUN_SOUND_ROTOR];
    GunSlot* slot = &sSlots[SLOT_ROTOR];
    Instrument** instrument = GetSlot(slot->instrument);
    f32 loudness = MIN(sqrtf(sRotorPower), 1.0f);

    if ((sound->loaded == NULL) || (instrument == NULL)) {
        sRotorTime = 0;
    } else if (sRotorBest > 0.0f) {
        if (sRotorTime == 0) {
            sound->loudness = 0.0f; // It comes closer instead of being there at once.
            sound->pan = sRotorPan / sRotorPower;
            sound->pitch = sRotorPitch;
        }
        sRotorTime = ROTOR_FRAMES;
        sound->loudness += (loudness - sound->loudness) * 0.25f;
        sound->pan += ((sRotorPan / sRotorPower) - sound->pan) * 0.3f;
        sound->pitch += (sRotorPitch - sound->pitch) * 0.2f;
    } else if (sRotorTime > 0) {
        sRotorTime--;
        sound->loudness *= 0.45f;
    }
    sRotorPower = sRotorPan = sRotorBest = 0.0f;
    if (sRotorTime > 0) {
        if (!IsOurs(*instrument)) {
            slot->original = *instrument;
        }
        *instrument = &sound->instrument;
        slot->timer = SWAP_FRAMES;
        AudioSfx_PlaySfx(slot->sfxId, &sPos, 4, &sOne, &sOne, &gSfxDefaultReverb);
    }
}

void GunSound_Preload(void) {
    static const u8 sBigOnes[] = { GUN_SOUND_AK, GUN_SOUND_SHOTGUN, GUN_SOUND_BIG_BOOM, GUN_SOUND_LAUNCHER,
                                      GUN_SOUND_REVOLVER, GUN_SOUND_FLAME };
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sBigOnes); i++) {
        Load(&sSounds[sBigOnes[i]], &gGunSounds[sBigOnes[i]]);
    }
}

static void EndDuck(s32 frames) {
    sDuck = 0;
    AudioSeq_SetVolumeScale(SEQ_PLAYER_BGM_MAIN, VOL_SCALE_INDEX_SFX, 0x7F, frames);
}

void GunSound_Update(void) {
    s32 i;

    UpdateRotor();
    for (i = 0; i < ARRAY_COUNT(sSlots); i++) {
        if ((sSlots[i].timer > 0) && (--sSlots[i].timer == 0)) {
            Restore(&sSlots[i]);
        }
    }
    for (i = 0; i < GUN_SOUND_MAX; i++) {
        DECR(sSounds[i].wait);
    }
    if ((sDuck > 0) && (--sDuck == 0)) {
        EndDuck(20);
    }
}

// Same as VehicleSound_OnPlayDestroy: nothing may keep playing from memory that is about to be cleared.
void GunSound_OnPlayDestroy(void) {
    s32 i;
    s32 j;

    if (sDuck > 0) {
        EndDuck(1);
    }
    sRotorTime = 0;
    sRotorPower = sRotorPan = sRotorBest = 0.0f;
    for (i = 0; i < ARRAY_COUNT(sSlots); i++) {
        Restore(&sSlots[i]);
    }
    for (i = 0; i < GUN_SOUND_MAX; i++) {
        GunSound* sound = &sSounds[i];

        sound->wait = 0;
        if (sound->loaded == NULL) {
            continue;
        }
        sound->loaded = NULL;
        sound->sample.loop = &sound->safeLoop;
        sound->sample.book = (AdpcmBook*)&sound->safeBook;
        for (j = 0; (gAudioCtx.notes != NULL) && (j < gAudioCtx.numNotes); j++) {
            Note* note = &gAudioCtx.notes[j];
            TunedSample* tuned = note->sampleState.tunedSample;

            if (note->sampleState.bitField0.enabled && !note->sampleState.bitField1.isSyntheticWave &&
                ((tuned == &sound->instrument.lowPitchTunedSample) ||
                 (tuned == &sound->instrument.normalPitchTunedSample) ||
                 (tuned == &sound->instrument.highPitchTunedSample))) {
                AudioPlayback_NoteDisable(note);
            }
        }
    }
}
