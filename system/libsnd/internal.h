/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_INTERNAL_H
#define CONS32_SND_INTERNAL_H

#include "seq_policy.h"

#include <stdbool.h>
#include <cons32_snd.h>

#define SND_CHANNELS 8u
#define SND_SAMPLE_SLOTS 64u
#define SND_GEN_MAX 0x1fffffu
#define SND_HANDLE_SAMPLE 0u
#define SND_HANDLE_CHANNEL 1u
#define SND_HANDLE_VOICE 2u
#define SND_HANDLE_EFFECT 3u

#define SND_LANE_FREE 0u
#define SND_LANE_EFFECT 1u
#define SND_LANE_RESERVED 2u
#define SND_LANE_CLIP 3u

#define SND_SLOT_FREE 0u
#define SND_SLOT_STAGED 1u
#define SND_SLOT_READY 2u

typedef struct SndLane {
    uint32_t generation;
    uint32_t role;
    uint32_t priority;
    uint32_t age;
} SndLane;

typedef struct SndSample {
    uint32_t generation;
    uint32_t state;
    uint32_t address;
    uint32_t bytes;
    uint32_t written;
    uint32_t format;
} SndSample;

typedef struct SndChannelSetup {
    uint32_t sample_slot;
    uint32_t address;
    uint32_t control;
} SndChannelSetup;

typedef struct SndSession {
    int32_t owner;
    uint32_t music_count;
#if SND_SEQ_RESIDENT_TRIAL
    uint32_t pcm_job;
    uint32_t pcm_lane;
#endif
    SndSample samples[SND_SAMPLE_SLOTS];
    SndLane channels[SND_CHANNELS];
    SndLane voices[SND_CHANNELS];
    uint32_t sample_pins[SND_CHANNELS][2];
    uint32_t pending_sample_refs[SND_SAMPLE_SLOTS];
    uint32_t voice_holds[SND_CHANNELS];
} SndSession;

extern SndSession snd_session;

Cons32DeviceStatus snd_owner(void);
bool snd_buffer(const void *data, uint32_t length, uint32_t alignment);
uint32_t snd_handle(uint32_t kind, uint32_t index, uint32_t generation);
int32_t snd_handle_index(uint32_t kind, uint32_t handle, uint32_t limit);

int32_t snd_lane_find(const SndLane *lanes, uint32_t kind, uint32_t handle);
int32_t snd_lane_choose(const SndLane *lanes, uint32_t priority);
void snd_lane_claim(SndLane *lanes, uint32_t index, uint32_t role, uint32_t priority);
void snd_lane_retire(SndLane *lanes, uint32_t index);

void snd_reap_channels(void);
void snd_clear_pins(uint32_t channel);
void snd_pin_sample(uint32_t channel, uint32_t slot);
bool snd_sample_pinned(uint32_t slot);
#if SND_SEQ_RESIDENT_TRIAL
bool snd_pcm_playing(void);
void snd_pcm_stop(void);
#endif
bool snd_valid_voice(const SndVoiceSpec *spec);
void snd_effect_voice_reassign(uint32_t voice);
void snd_clip_voice_reassign(uint32_t voice);
void snd_sample_clip_reassign(void);
bool snd_channel_settings(uint32_t rate, uint32_t volume, uint32_t pan);
Cons32DeviceStatus snd_prepare_channel(const SndSamplePlay *play, SndChannelSetup *setup);
void snd_start_channel(uint32_t channel, const SndSamplePlay *play, const SndChannelSetup *setup);

Cons32DeviceStatus snd_music_stage_empty(uint32_t channel);

void snd_backend_master(uint32_t left, uint32_t right);
void snd_backend_filter(uint32_t cutoff, uint32_t resonance, uint32_t mode);
void snd_backend_quiet(void);
#if __CONS32_PROFILE__
Cons32DeviceStatus snd_backend_upload(uint32_t address, const uint8_t *data, uint32_t length);
#else
void snd_backend_upload(uint32_t address, const uint8_t *data, uint32_t length);
#endif
bool snd_backend_channel_playing(uint32_t channel);
uint32_t snd_backend_channel_position(uint32_t channel);
void snd_backend_channel_stop(uint32_t channel);
void snd_backend_channel_segment(uint32_t channel, const SndSamplePlay *play, uint32_t address);
bool snd_backend_channel_format(uint32_t channel, uint32_t control);
void snd_backend_channel_stage(uint32_t channel, const SndSamplePlay *play, uint32_t address);
void snd_backend_channel_tune(uint32_t channel, uint32_t rate, uint32_t volume, uint32_t pan);
void snd_backend_channel_start(uint32_t channel, uint32_t control);
void snd_backend_voice_modulate(uint32_t index, const SndEffectStep *step);
void snd_backend_voice_stop(uint32_t index);
void snd_backend_voice_configure(uint32_t index, const SndVoiceSpec *spec);
void snd_backend_voice_gate(uint32_t index, uint32_t enabled);
bool snd_backend_voice_active(uint32_t index);
void snd_backend_voice_inspect(uint32_t index, SndVoiceState *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
