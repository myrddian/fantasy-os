/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_H
#define CONS32_SND_H

#include <cons32_device.h>

/* Guest linkage, ranges and handle lifetime are specified in spec/abi/libsnd-v1.md. */

#define SND_SAMPLE_BYTES 2097152u
#define SND_UPLOAD_LIMIT 32768u
#define SND_SAMPLE_S8 1u
#define SND_SAMPLE_S16 2u
#define SND_SAMPLE_IRQ 4u
#define SND_SAMPLE_FILTER 8u
#define SND_RATE_MAX 0x80000u

#define SND_VOICE_SYNC 2u
#define SND_VOICE_RING 4u
#define SND_VOICE_TEST 8u
#define SND_VOICE_TRIANGLE 16u
#define SND_VOICE_SAW 32u
#define SND_VOICE_PULSE 64u
#define SND_VOICE_NOISE 128u

#define SND_FILTER_LOW 1u
#define SND_FILTER_BAND 2u
#define SND_FILTER_HIGH 4u

typedef struct SndSamplePlay {
    uint32_t sample;
    uint32_t offset;
    uint32_t length;
    uint32_t loop_start;
    uint32_t loop_length;
    uint32_t rate;
    uint32_t volume;
    uint32_t pan;
    uint32_t flags;
} SndSamplePlay;

typedef struct SndVoiceSpec {
    uint32_t frequency;
    uint32_t pulse_width;
    uint32_t control;
    uint32_t attack_decay;
    uint32_t sustain_release;
    uint32_t volume;
    uint32_t pan;
    uint32_t route;
} SndVoiceSpec;

typedef struct SndVoiceState {
    uint32_t envelope;
    uint32_t oscillator;
} SndVoiceState;

Cons32DeviceStatus snd_init(void);
Cons32DeviceStatus snd_shutdown(void);
Cons32DeviceStatus snd_set_master(uint32_t left, uint32_t right);
Cons32DeviceStatus snd_set_filter(uint32_t cutoff, uint32_t resonance, uint32_t mode);

/* Byte extents. A staged handle becomes playable only after commit. Free also cancels staging. */
Cons32DeviceStatus snd_sample_begin(uint32_t byte_count, uint32_t format, uint32_t *out);
Cons32DeviceStatus snd_sample_write(uint32_t handle, uint32_t offset, const uint8_t *data,
                                   uint32_t byte_count);
Cons32DeviceStatus snd_sample_commit(uint32_t handle);
Cons32DeviceStatus snd_sample_free(uint32_t handle);
Cons32DeviceStatus snd_sample_upload(const uint8_t *data, uint32_t byte_count, uint32_t format,
                                    uint32_t *out);

/* Playback extents and positions count sample points. Loop offsets are relative to the segment. */
Cons32DeviceStatus snd_sample_play(const SndSamplePlay *play, uint32_t priority, uint32_t *out);
Cons32DeviceStatus snd_sample_stop(uint32_t handle);
Cons32DeviceStatus snd_sample_position(uint32_t handle, uint32_t *out);
#if __CONS32_PROFILE__
Cons32DeviceStatus snd_sample_wait(uint32_t handle);
#endif
Cons32DeviceStatus snd_sample_rate_hz(uint32_t hz, uint32_t *out);
Cons32DeviceStatus snd_sample_rate_note(uint32_t note, uint32_t root_note, uint32_t root_rate,
                                       uint32_t *out);

/* Fixed reservations outlive gate release. Automatic voices open their gate when started. */
Cons32DeviceStatus snd_voice_reserve(uint32_t index, uint32_t *out);
Cons32DeviceStatus snd_voice_start(const SndVoiceSpec *spec, uint32_t priority, uint32_t *out);
Cons32DeviceStatus snd_voice_configure(uint32_t handle, const SndVoiceSpec *spec);
Cons32DeviceStatus snd_voice_gate(uint32_t handle, uint32_t enabled);
Cons32DeviceStatus snd_voice_stop(uint32_t handle);
Cons32DeviceStatus snd_voice_inspect(uint32_t handle, SndVoiceState *out);
Cons32DeviceStatus snd_voice_freq_hz(uint32_t hz, uint32_t *out);
Cons32DeviceStatus snd_voice_freq_note(uint32_t note, uint32_t *out);

/* Tracker channels are reserved and addressed by physical index. */
Cons32DeviceStatus snd_music_reserve(uint32_t count);
Cons32DeviceStatus snd_music_release(void);
Cons32DeviceStatus snd_music_start(uint32_t channel, const SndSamplePlay *play);
Cons32DeviceStatus snd_music_stage(uint32_t channel, const SndSamplePlay *play);
Cons32DeviceStatus snd_music_tune(uint32_t channel, uint32_t rate, uint32_t volume, uint32_t pan);
Cons32DeviceStatus snd_music_stop(uint32_t channel);

#define SND_MOD_STOPPED 1u
#define SND_MOD_PLAYING 2u
#define SND_MOD_PAUSED 3u
#define SND_MOD_SOURCE_CHANGED (-35)
#define SND_MOD_CORRUPT (-8)
#define SND_EFFECT_MAX_STEPS 16u

typedef struct SndEdge {
    uint32_t low;
    uint32_t high;
} SndEdge;

typedef struct SndModPosition {
    uint32_t order;
    uint32_t row;
    uint32_t tick;
    uint32_t speed;
    uint32_t bpm;
    uint32_t state;
    uint32_t channels;
    uint32_t orders;
} SndModPosition;

typedef struct SndEffectStep {
    uint32_t offset;
    uint32_t frequency;
    uint32_t volume;
    uint32_t gate;
} SndEffectStep;

#define SND_SYNTH_CLIP_MAX_EVENTS 255u

enum {
    SND_SYNTH_FREQUENCY,
    SND_SYNTH_PULSE_WIDTH,
    SND_SYNTH_WAVE,
    SND_SYNTH_VOLUME,
    SND_SYNTH_GATE
};

typedef struct SndSynthEvent {
    uint32_t offset;
    uint32_t kind;
    uint32_t value;
} SndSynthEvent;

typedef struct SndSynthClip {
    SndVoiceSpec voice;
    SndSynthEvent *events;
    uint32_t capacity;
    uint32_t count;
} SndSynthClip;

#define SND_SAMPLE_CLIP_MAX_EVENTS 255u

enum {
    SND_SAMPLE_CLIP_RATE,
    SND_SAMPLE_CLIP_VOLUME,
    SND_SAMPLE_CLIP_PAN,
    SND_SAMPLE_CLIP_RETRIGGER,
    SND_SAMPLE_CLIP_STOP
};

typedef struct SndSampleEvent {
    uint32_t offset;
    uint32_t kind;
    uint32_t value;
} SndSampleEvent;

typedef struct SndSampleClip {
    SndSamplePlay play;
    const SndSampleEvent *events;
    uint32_t capacity;
    uint32_t count;
} SndSampleClip;

Cons32DeviceStatus snd_mod_load_begin(const char *path);
Cons32DeviceStatus snd_mod_load_step(uint32_t *omitted);
Cons32DeviceStatus snd_mod_load_cancel(void);
Cons32DeviceStatus snd_mod_play(void);
Cons32DeviceStatus snd_mod_pause(void);
Cons32DeviceStatus snd_mod_resume(void);
Cons32DeviceStatus snd_mod_stop(void);
Cons32DeviceStatus snd_mod_unload(void);
Cons32DeviceStatus snd_mod_jump(uint32_t order);
Cons32DeviceStatus snd_mod_position(SndModPosition *out);

/* Intended deadlines, in guest edges. Update does not block. */
Cons32DeviceStatus snd_time(SndEdge *out);
Cons32DeviceStatus snd_next_deadline(SndEdge *out);
Cons32DeviceStatus snd_wait(const SndEdge *deadline);
Cons32DeviceStatus snd_update(void);

Cons32DeviceStatus snd_effect_sample(const SndSamplePlay *play, uint32_t priority,
                                     uint32_t delay, uint32_t *out);
Cons32DeviceStatus snd_effect_sample_at(const SndSamplePlay *play, uint32_t priority,
                                       const SndEdge *deadline, uint32_t *out);
Cons32DeviceStatus snd_effect_synth(const SndVoiceSpec *voice, const SndEffectStep *steps,
                                    uint32_t count, uint32_t priority, uint32_t *out);
Cons32DeviceStatus snd_effect_synth_at(const SndVoiceSpec *voice, const SndEffectStep *steps,
                                       uint32_t count, uint32_t priority, const SndEdge *origin,
                                       uint32_t *out);
Cons32DeviceStatus snd_effect_cancel(uint32_t handle);

/* A clip starts with its voice gated on. Events change one field at positive, ordered
 * offsets in guest edges. The last event closes the gate. */
Cons32DeviceStatus snd_synth_clip_at(const SndSynthClip *clip, uint32_t priority,
                                    const SndEdge *origin, uint32_t *out);
Cons32DeviceStatus snd_synth_clip_cancel(uint32_t handle);

/* Starts the segment at origin. Positive offsets may tie in input order.
 * The final event stops the lane at its own offset. */
Cons32DeviceStatus snd_sample_clip_at(const SndSampleClip *clip, uint32_t priority,
                                     const SndEdge *origin, uint32_t *out);
Cons32DeviceStatus snd_sample_clip_cancel(uint32_t handle);
/* The session owner can poll an ended timed job before regular sound service. */
uint32_t snd_sample_clip_ended(void);

/* Initialize events and capacity before building. On success the builder sets voice and
 * count and writes count events. Errors leave the output intact. Arpeggio notes are MIDI
 * numbers from 0 through 127. Times are guest edges. Pitch, pulse and volume use the units
 * of SndVoiceSpec. */
Cons32DeviceStatus snd_clip_arpeggio(const SndVoiceSpec *voice, const uint32_t *notes,
                                    uint32_t note_count, uint32_t repeats,
                                    uint32_t tick_edges, SndSynthClip *out);
Cons32DeviceStatus snd_clip_vibrato(const SndVoiceSpec *voice, uint32_t depth,
                                   uint32_t cycles, uint32_t tick_edges, SndSynthClip *out);
Cons32DeviceStatus snd_clip_portamento(const SndVoiceSpec *voice, uint32_t target_frequency,
                                      uint32_t steps, uint32_t tick_edges, SndSynthClip *out);
Cons32DeviceStatus snd_clip_pulse_sweep(const SndVoiceSpec *voice, uint32_t target_width,
                                       uint32_t steps, uint32_t tick_edges, SndSynthClip *out);
Cons32DeviceStatus snd_clip_tremolo(const SndVoiceSpec *voice, uint32_t depth,
                                   uint32_t cycles, uint32_t tick_edges, SndSynthClip *out);
Cons32DeviceStatus snd_clip_tone_noise(const SndVoiceSpec *voice, uint32_t switch_edges,
                                      uint32_t duration_edges, SndSynthClip *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
