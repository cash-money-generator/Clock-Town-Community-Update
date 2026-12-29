#include "vehicle_sound.h"
#include "attack_all_npcs.h"
#include "audio/soundfont.h"
#include "zelda_arena.h"

// The engines play the sound effect of the game's mechanical beavers, but with the instrument behind it replaced for as
// long as the ride lasts.

#define MOTOR_FONT 0
#define MOTOR_INSTRUMENT 108
#define MOTOR_NOTE_FREQ 1.334840f // The sound effect holds an F4.
#define OUTPUT_RATE 32000.0f

typedef struct {
    AdpcmBookHeader header;
    s16 values[ENGINE_SOUND_PREDICTORS * 16];
} EngineBook;

// The sound hardware can only read the first 16 MB, and mods are loaded after that. So this part has to be in the
// memory that the game uses for its actors, which starts over in every area.
typedef struct {
    AdpcmLoop loop;
    EngineBook book;
    u8 data[1]; // And the rest of it
} LoadedSound;

typedef struct {
    LoadedSound* loaded;
    s32 failed;
    Sample sample;
    Instrument instrument;
    AdpcmLoop safeLoop; // These two always stay in memory.
    EngineBook safeBook;
} EngineSound;

static EngineSound sSounds[2]; // The car and the bike
static Instrument* sMotorInstrument; // The game's own
static f32 sFreq;
static f32 sVolume;

static Instrument** GetInstrumentSlot(void) {
    SoundFont* font;

    if (gAudioCtx.soundFontList == NULL) {
        return NULL;
    }
    font = &gAudioCtx.soundFontList[MOTOR_FONT];
    if ((font->instruments == NULL) || (font->numInstruments <= MOTOR_INSTRUMENT) ||
        (font->instruments[MOTOR_INSTRUMENT] == NULL)) {
        return NULL;
    }
    return &font->instruments[MOTOR_INSTRUMENT];
}

static s32 IsOurs(Instrument* instrument) {
    return (instrument == &sSounds[0].instrument) || (instrument == &sSounds[1].instrument);
}

// The beavers get their own sound back.
void VehicleSound_StopEngine(void) {
    Instrument** slot = GetInstrumentSlot();

    if ((slot != NULL) && IsOurs(*slot)) {
        *slot = sMotorInstrument;
    }
}

static s32 LoadSound(EngineSound* sound, const EngineSoundData* data) {
    s32 size = data->sampleCount / 16 * 9;
    // The hardware reads a little past the end.
    s32 loadedSize = ALIGN16(sizeof(LoadedSound) + size + 32);
    LoadedSound* loaded;

    if (sound->loaded != NULL) {
        return true;
    }
    if (sound->failed) {
        return false;
    }
    loaded = ZeldaArena_Malloc(loadedSize);
    if ((loaded == NULL) || (((uintptr_t)loaded + loadedSize) > 0x81000000)) {
        if (loaded != NULL) {
            ZeldaArena_Free(loaded);
        }
        sound->failed = true;
        return false;
    }
    bzero(loaded, loadedSize);
    Lib_MemCpy(loaded->data, (void*)data->data, size);
    Lib_MemCpy(loaded->book.values, (void*)gEngineSoundBook, sizeof(gEngineSoundBook));
    Lib_MemCpy(loaded->loop.predictorState, (void*)data->loop, sizeof(loaded->loop.predictorState));
    loaded->book.header.order = 2;
    loaded->book.header.numPredictors = ENGINE_SOUND_PREDICTORS;
    loaded->loop.header.start = 0;
    loaded->loop.header.loopEnd = data->sampleCount;
    loaded->loop.header.count = 0xFFFFFFFF;
    loaded->loop.header.sampleEnd = data->sampleCount;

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
    sound->loaded = loaded;
    return true;
}

// Notes that are already playing keep the instrument they started with, so switching is always safe.
static s32 UseSound(s32 isBike) {
    EngineSound* sound = &sSounds[isBike ? 1 : 0];
    const EngineSoundData* data = &gEngineSounds[isBike ? 1 : 0];
    Instrument** slot = GetInstrumentSlot();
    TunedSample tuned;

    if ((slot == NULL) || !LoadSound(sound, data)) {
        return false;
    }
    if (*slot != &sound->instrument) {
        if (!IsOurs(*slot)) {
            sMotorInstrument = *slot;
        }
        sound->instrument = *sMotorInstrument;
        tuned.sample = &sound->sample;
        tuned.tuning = (data->rate / OUTPUT_RATE) / MOTOR_NOTE_FREQ;
        sound->instrument.lowPitchTunedSample = tuned;
        sound->instrument.normalPitchTunedSample = tuned;
        sound->instrument.highPitchTunedSample = tuned;
        *slot = &sound->instrument;
    }
    return true;
}

void VehicleSound_PlayEngine(Vec3f* pos, s32 isBike, f32 revs, f32 volume) {
    if (!UseSound(isBike)) {
        VehicleSound_StopEngine();
        sFreq = (0.5f + (revs * 1.0f)) * (isBike ? 1.3f : 1.0f);
    } else if (isBike) {
        // The sample is a four-stroke single at 3000 turns a minute. It idles at 1500 and goes up to 8400.
        sFreq = (1500.0f + (revs * 6900.0f)) / 3000.0f;
    } else {
        // The sample is a V12 at 4200 turns a minute. It idles at 850 and goes up to 5600: a real one
        // goes higher, but that sounds shrill here.
        sFreq = (850.0f + (revs * 4750.0f)) / 4200.0f;
    }
    sVolume = volume;
    AudioSfx_PlaySfx(NA_SE_EV_BEAVER_SWIM_MOTOR - SFX_FLAG, pos, 4, &sFreq, &sVolume, &gSfxDefaultReverb);
}

void VehicleSound_PlayTank(Vec3f* pos, f32 revs) {
    if (!UseSound(false)) {
        return;
    }
    // The V12 of the car, but at 750 to 2100 turns a minute
    sFreq = (750.0f + (MIN(revs, 1.0f) * 1350.0f)) / 4200.0f;
    sVolume = 1.0f; // The most that the game accepts
    AudioSfx_PlaySfx(NA_SE_EV_BEAVER_SWIM_MOTOR - SFX_FLAG, pos, 4, &sFreq, &sVolume, &gSfxDefaultReverb);
}

// The area's memory is about to be cleared, but the audio keeps going while the next area loads. A note that would still
// look up its length in there might never end, and write over everything else in memory.
void VehicleSound_OnPlayDestroy(void) {
    s32 i;
    s32 j;

    VehicleSound_StopEngine();
    for (i = 0; i < 2; i++) {
        EngineSound* sound = &sSounds[i];

        sound->failed = false;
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
