/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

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
    uint32_t seq_job;
} SndEffect;

extern SndLane snd_effect_slots[EFFECT_SLOTS];
extern SndEffect snd_effects[EFFECT_SLOTS];

void snd_effect_retire(uint32_t index);
Cons32DeviceStatus snd_effect_stop_playback(SndEffect *effect);
void snd_timed_voice_next(SndEffect *effect, uint32_t index);
bool snd_timed_voice_complete(SndEffect *effect);
#if SND_SEQ_RESIDENT_TRIAL
void snd_pcm_prepare(SndEffect *effect, const SndChannelSetup *setup);
void snd_pcm_cancel_pending(SndEffect *effect);
bool snd_pcm_start(SndEffect *effect, uint32_t priority);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
