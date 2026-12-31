#include "base.h"

// Keeps the music from crashing the game.
//
// Besides what is always in memory, there is room for the instruments of two pieces of music. For a third one the game
// throws out the one that has no note playing at that very moment, even when its music still goes on. A fight makes that
// likely, because every hit takes away notes from the music. The next note then plays an instrument that isn't there anymore,
// and once something else is in its place, that can write over anything in memory.
//
// All of this runs on the audio thread.

#define GAME_MEMORY_END 0x80800000 // Everything of the mods comes after it.
#define SAFE_FONT 1 // Always in memory

void* AudioLoad_SyncLoadFont(u32 fontId);
void AudioHeap_DiscardSequence(s32 seqId);
u8 AudioScript_GetInstrument(SequenceChannel* channel, u8 instId, Instrument** instOut, AdsrSettings* adsr);

static s32 IsFontInUse(s32 fontId) {
    s32 i;
    s32 j;

    for (i = 0; i < ARRAY_COUNT(gAudioCtx.seqPlayers); i++) {
        SequencePlayer* seqPlayer = &gAudioCtx.seqPlayers[i];
        s32 index;
        s32 count;

        if (!seqPlayer->enabled || (seqPlayer->seqId >= gAudioCtx.numSequences)) {
            continue;
        }
        index = ((u16*)gAudioCtx.sequenceFontTable)[seqPlayer->seqId];
        count = gAudioCtx.sequenceFontTable[index++];
        for (j = 0; j < count; j++) {
            if (gAudioCtx.sequenceFontTable[index + j] == fontId) {
                return true;
            }
        }
    }
    return false;
}

static s16 sSequences[2]; // That were in memory

// Before it chooses which one has to go: only one that nobody plays from, if there is one.
RECOMP_HOOK("AudioHeap_AllocCached") void MusicGuard_BeforeAlloc(s32 tableType, size_t size, s32 cache, s32 id) {
    AudioTemporaryCache* temporary = &gAudioCtx.fontCache.temporary;
    s32 isUsed[2];
    s32 i;

    sSequences[0] = sSequences[1] = -1;
    if ((tableType == SEQUENCE_TABLE) && (cache == CACHE_TEMPORARY)) {
        for (i = 0; i < 2; i++) {
            sSequences[i] = gAudioCtx.seqCache.temporary.entries[i].id;
        }
    }
    if ((tableType != FONT_TABLE) || (cache != CACHE_TEMPORARY) || (temporary->entries[0].id == -1) ||
        (temporary->entries[1].id == -1)) {
        return;
    }
    for (i = 0; i < 2; i++) {
        isUsed[i] = IsFontInUse(temporary->entries[i].id);
    }
    if (isUsed[0] == isUsed[1]) {
        return;
    }
    for (i = 0; i < 2; i++) {
        u8* status = &gAudioCtx.fontLoadStatus[temporary->entries[i].id];

        if ((*status == LOAD_STATUS_COMPLETE) || (*status == LOAD_STATUS_DISCARDABLE) ||
            (*status == LOAD_STATUS_MAYBE_DISCARDABLE)) {
            *status = isUsed[i] ? LOAD_STATUS_COMPLETE : LOAD_STATUS_DISCARDABLE;
        }
    }
}

// The game forgets to stop music when only its notes, and not its instruments, get thrown out.
RECOMP_HOOK_RETURN("AudioHeap_AllocCached") void MusicGuard_AfterAlloc(void) {
    AudioCacheEntry* entries = gAudioCtx.seqCache.temporary.entries;
    s32 i;

    for (i = 0; i < 2; i++) {
        if ((sSequences[i] != -1) && (entries[0].id != sSequences[i]) && (entries[1].id != sSequences[i])) {
            AudioHeap_DiscardSequence(sSequences[i]);
        }
    }
}

static s32 IsInMemory(void* ptr) {
    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t heap = (uintptr_t)gAudioCtx.audioHeap;

    if ((addr & 3) != 0) {
        return false;
    }
    if ((addr >= (uintptr_t)&gAudioCtx) && (addr < (uintptr_t)(&gAudioCtx + 1))) {
        return true; // The echo of an area
    }
    return ((addr >= heap) && (addr < (heap + gAudioCtx.audioHeapSize))) || ((addr >= GAME_MEMORY_END) && (addr < 0xA0000000));
}

static s32 IsPlayable(TunedSample* tunedSample) {
    Sample* sample;

    if (!IsInMemory(tunedSample)) {
        return false;
    }
    // Guns and engines. Their samples are in the memory of the area, and those files take care of them when it is left.
    if ((uintptr_t)tunedSample >= GAME_MEMORY_END) {
        return true;
    }
    sample = tunedSample->sample;
    return IsInMemory(sample) && IsInMemory(sample->loop) && ((sample->codec != CODEC_ADPCM) || IsInMemory(sample->book));
}

// What plays instead of an instrument that is gone. It's a normal one without volume: the mixer never finishes with one that is
// too slow, or that has nothing in it.
static TunedSample sSilence;
static Instrument sSilent;
static EnvelopePoint sEnvelope[] = { { 1, 32700 }, { 1000, 32700 }, { -1, 0 } };

static s32 IsSilence(TunedSample* tunedSample) {
    return (tunedSample == &sSilence) || (((uintptr_t)tunedSample >= (uintptr_t)&sSilent) &&
                                         ((uintptr_t)tunedSample < (uintptr_t)(&sSilent + 1)));
}

static TunedSample* GetSilence(void) {
    SoundFont* font = &gAudioCtx.soundFontList[SAFE_FONT];
    s32 i;

    for (i = 0; i < font->numInstruments; i++) {
        Instrument* instrument = font->instruments[i];

        if ((instrument != NULL) && IsPlayable(&instrument->normalPitchTunedSample)) {
            sSilence = instrument->normalPitchTunedSample;
            break;
        }
    }
    return &sSilence;
}

// The same as in the game, except for the check. It would read from address 0 otherwise.
RECOMP_PATCH TunedSample* AudioPlayback_GetInstrumentTunedSample(Instrument* instrument, s32 semitone) {
    TunedSample* tunedSample;

    if (semitone < instrument->normalRangeLo) {
        tunedSample = &instrument->lowPitchTunedSample;
    } else if (semitone <= instrument->normalRangeHi) {
        tunedSample = &instrument->normalPitchTunedSample;
    } else {
        tunedSample = &instrument->highPitchTunedSample;
    }
    return IsPlayable(tunedSample) ? tunedSample : GetSilence();
}

// The music and its notes also remember the sample from before.
RECOMP_HOOK("AudioPlayback_NoteInitForLayer") void MusicGuard_BeforeNote(Note* note, SequenceLayer* layer) {
    if ((layer->tunedSample != NULL) && !IsPlayable(layer->tunedSample)) {
        layer->tunedSample = GetSilence();
    }
}

// Only for what the mods play, because they put one sample in the place of another. The mixer would work with a negative length then.
static s32 IsPastEnd(NoteSampleState* state, NoteSynthesisState* synthState) {
    Sample* sample = state->tunedSample->sample;

    return ((uintptr_t)state->tunedSample >= GAME_MEMORY_END) && !state->bitField0.needsInit && (sample->loop != NULL) &&
           (sample->codec == CODEC_ADPCM) && (synthState->samplePosInt > (s32)sample->loop->header.loopEnd);
}

RECOMP_HOOK("AudioSynth_ProcessSample") void MusicGuard_BeforeSample(s32 noteIndex, NoteSampleState* state,
                                                                       NoteSynthesisState* synthState) {
    if (state->bitField0.enabled && !state->bitField1.isSyntheticWave &&
        (!IsPlayable(state->tunedSample) || IsPastEnd(state, synthState))) {
        Note* note = &gAudioCtx.notes[noteIndex];

        state->tunedSample = note->sampleState.tunedSample = GetSilence();
        state->bitField0.needsInit = true; // From its start
        note->playbackState.startSamplePos = 0;
        state->targetVolLeft = state->targetVolRight = 0;
        state->targetReverbVol = 0;
    }
}

static Note* sMixedNote;
static NoteSampleState* sMixedState;

RECOMP_HOOK("AudioPlayback_InitSampleState") void MusicGuard_BeforeMix(Note* note, NoteSampleState* state) {
    sMixedNote = note;
    sMixedState = state;
}

RECOMP_HOOK_RETURN("AudioPlayback_InitSampleState") void MusicGuard_AfterMix(void) {
    if (!sMixedNote->sampleState.bitField1.isSyntheticWave && IsSilence(sMixedNote->sampleState.tunedSample)) {
        sMixedState->targetVolLeft = sMixedState->targetVolRight = 0;
        sMixedState->targetReverbVol = 0;
    }
}

static void FixEnvelope(EnvelopePoint** envelope, uintptr_t start, uintptr_t end) {
    if (((uintptr_t)*envelope >= start) && ((uintptr_t)*envelope < end)) {
        *envelope = sEnvelope;
    }
}

static void Forget(uintptr_t start, uintptr_t end) {
    TunedSample* silence = GetSilence();
    s32 i;
    s32 j;

    sSilent.isRelocated = true;
    sSilent.normalRangeLo = 0;
    sSilent.normalRangeHi = 127;
    sSilent.adsrDecayIndex = 250;
    sSilent.envelope = sEnvelope;
    sSilent.lowPitchTunedSample = sSilent.normalPitchTunedSample = sSilent.highPitchTunedSample = *silence;

#define IS_GONE(ptr) (((uintptr_t)(ptr) >= start) && ((uintptr_t)(ptr) < end))
    for (i = 0; i < ARRAY_COUNT(gAudioCtx.seqPlayers); i++) {
        for (j = 0; j < ARRAY_COUNT(gAudioCtx.seqPlayers[i].channels); j++) {
            SequenceChannel* channel = gAudioCtx.seqPlayers[i].channels[j];

            if (!IsInMemory(channel)) {
                continue;
            }
            if (IS_GONE(channel->instrument)) {
                channel->instrument = &sSilent;
            }
            FixEnvelope(&channel->adsr.envelope, start, end);
        }
    }
    for (i = 0; i < ARRAY_COUNT(gAudioCtx.sequenceLayers); i++) {
        SequenceLayer* layer = &gAudioCtx.sequenceLayers[i];

        if (IS_GONE(layer->instrument)) {
            layer->instrument = &sSilent;
        }
        if (IS_GONE(layer->tunedSample)) {
            layer->tunedSample = silence;
        }
        FixEnvelope(&layer->adsr.envelope, start, end);
    }
    for (i = 0; (gAudioCtx.notes != NULL) && (i < gAudioCtx.numNotes); i++) {
        Note* note = &gAudioCtx.notes[i];

        if (IS_GONE(note->sampleState.tunedSample)) {
            note->sampleState.tunedSample = silence;
        }
        FixEnvelope(&note->playbackState.adsr.envelope, start, end);
    }
#undef IS_GONE
}

// Called right before the memory of these instruments is used for something else.
RECOMP_HOOK("AudioHeap_DiscardFont") void MusicGuard_BeforeDiscard(s32 fontId) {
    AudioCache* fonts = &gAudioCtx.fontCache;
    s32 i;

    for (i = 0; i < 2; i++) {
        AudioCacheEntry* entry = &fonts->temporary.entries[i];

        if (entry->id == fontId) {
            Forget((uintptr_t)entry->addr, (uintptr_t)entry->addr + entry->size);
        }
    }
    for (i = 0; i < (s32)fonts->persistent.numEntries; i++) {
        AudioCacheEntry* entry = &fonts->persistent.entries[i];

        if (entry->id == fontId) {
            Forget((uintptr_t)entry->addr, (uintptr_t)entry->addr + entry->size);
        }
    }
}

#define RETRY_TIME 60 // About a second

static void Restore(SequencePlayer* seqPlayer) {
    Instrument* instrument;
    s32 i;
    s32 j;

    for (i = 0; i < ARRAY_COUNT(seqPlayer->channels); i++) {
        SequenceChannel* channel = seqPlayer->channels[i];

        if (!IsInMemory(channel) || !channel->enabled || (channel->seqPlayer != seqPlayer)) {
            continue;
        }
        if ((channel->instrument == &sSilent) && (channel->instOrWave >= 2) && (channel->instOrWave < 0x80) &&
            (AudioScript_GetInstrument(channel, channel->instOrWave - 2, &instrument, &channel->adsr) != 0)) {
            channel->instrument = instrument;
        }
        for (j = 0; j < ARRAY_COUNT(channel->layers); j++) {
            SequenceLayer* layer = channel->layers[j];

            if ((layer != NULL) && (layer->instrument == &sSilent) && (layer->instOrWave >= 2) &&
                (layer->instOrWave < 0x80) &&
                (AudioScript_GetInstrument(channel, layer->instOrWave - 2, &instrument, &layer->adsr) != 0)) {
                layer->instrument = instrument;
            }
        }
    }
}

// Brings the instruments back as soon as there is room for them again.
RECOMP_HOOK("AudioScript_ProcessSequences") void MusicGuard_Update(s32 arg0) {
    static s32 sWait;
    static s32 sTries;
    static s32 sSeqId;
    AudioCacheEntry* entries = gAudioCtx.fontCache.temporary.entries;
    SequencePlayer* seqPlayer = &gAudioCtx.seqPlayers[SEQ_PLAYER_BGM_MAIN];
    s32 index;
    s32 count;
    s32 i;

    // What was prepared for the mixer earlier in the same frame may not change anymore.
    if ((arg0 != (gAudioCtx.audioBufferParameters.updatesPerFrame - 1)) || (++sWait < RETRY_TIME)) {
        return;
    }
    sWait = 0;
    if ((gAudioCtx.resetStatus != 0) || !seqPlayer->enabled || (seqPlayer->seqId >= gAudioCtx.numSequences)) {
        return;
    }
    if (seqPlayer->seqId != sSeqId) {
        sSeqId = seqPlayer->seqId;
        sTries = 0;
    }
    index = ((u16*)gAudioCtx.sequenceFontTable)[seqPlayer->seqId];
    count = gAudioCtx.sequenceFontTable[index++];
    for (i = 0; i < count; i++) {
        s32 fontId = gAudioCtx.sequenceFontTable[index + i];

        if (gAudioCtx.fontLoadStatus[fontId] != LOAD_STATUS_NOT_LOADED) {
            continue;
        }
        if ((sTries >= 20) || ((entries[0].id != -1) && (entries[1].id != -1) && IsFontInUse(entries[0].id) &&
                               IsFontInUse(entries[1].id))) {
            return; // No room yet
        }
        sTries++;
        AudioLoad_SyncLoadFont(fontId);
    }
    Restore(seqPlayer);
}
