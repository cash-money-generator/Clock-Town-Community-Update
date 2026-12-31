#ifndef VOICE_DATA_H
#define VOICE_DATA_H

#include "global.h"

// Made by tools/make_voices.pl: the cries of everyone who has no voice of their own in the game

#define VOICE_RATE 14000.0f
#define VOICE_MAX_SAMPLES 18384 // Of the longest cry
#define WOMAN_VOICES 5
#define WOMAN_CRIES 15 // Of each voice
#define MAN_VOICES 5
#define MAN_CRIES 18

typedef struct {
    s32 offset; // In gVoiceSamples. 9 bytes for every 16 samples, with the predictors in gEngineSoundBook
    s32 sampleCount;
} VoiceCry;

extern const u8 gVoiceSamples[];
extern const VoiceCry gWomanCries[WOMAN_VOICES][WOMAN_CRIES];
extern const VoiceCry gManCries[MAN_VOICES][MAN_CRIES];
extern const u8 gCryCounts[2][4]; // Of women and men, by CryType. The cries of a voice are in this order too.

#endif
