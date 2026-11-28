#ifndef CONS32_SND_EFFECT_QUEUE_H
#define CONS32_SND_EFFECT_QUEUE_H

#include "schedule.h"

#define EFFECT_SLOTS SND_CHANNELS
#define EFFECT_SAMPLE 1u
#define EFFECT_SYNTH 2u

typedef struct SndEffect {
    SndEdge origin;
    SndSamplePlay sample;
    SndVoiceSpec voice;
    SndEffectStep steps[SND_EFFECT_MAX_STEPS];
    uint32_t kind;
    uint32_t offset;
    uint32_t count;
    uint32_t cursor;
    uint32_t lane;
} SndEffect;

extern SndLane snd_effect_slots[EFFECT_SLOTS];
extern SndEffect snd_effects[EFFECT_SLOTS];

void snd_effect_retire(uint32_t index);
Cons32DeviceStatus snd_effect_stop_playback(const SndEffect *effect);

#endif
