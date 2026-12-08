/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SOUND_INTERNAL_H
#define CONS32_SOUND_INTERNAL_H

#include "internal.h"

enum sound_word {
    SOUND_SRAM_ADDR = 0,
    SOUND_MASTER,
    SOUND_STATUS,
    SOUND_CUTOFF,
    SOUND_RESONANCE,
    SOUND_FILTER_MODE,
    SOUND_ACCUMULATOR,
    SOUND_RING_HEAD,
    SOUND_RING_COUNT,
    SOUND_FILTER_LOW,
    SOUND_FILTER_BAND,
    SOUND_CHANNEL_BASE = 16,
    SOUND_CHANNEL_WORDS = 16,
    SOUND_VOICE_WORDS = 16,
    SOUND_VOICE_BASE = SOUND_CHANNEL_BASE + CONS32_SOUND_CHANNEL_COUNT * SOUND_CHANNEL_WORDS,
    SOUND_STATE_WORDS = SOUND_VOICE_BASE + CONS32_SOUND_VOICE_COUNT * SOUND_VOICE_WORDS
};

#define SOUND_STATE_OFFSET (REGISTER_OFFSET + 4 * REGISTER_WORDS)
#define SOUND_RING_OFFSET (SOUND_STATE_OFFSET + 4 * SOUND_STATE_WORDS)
#define SOUND_RAM_OFFSET (SOUND_RING_OFFSET + 4 * CONS32_SAMPLE_CAPACITY)
#define SOUND_CLOCK_RATE UINT32_C(16000000)
#define SOUND_PHASE_MASK UINT32_C(0xffffff)
#define SOUND_LFSR_MASK UINT32_C(0x7fffff)

enum sound_voice_word {
    VOICE_FREQ = 0,
    VOICE_PULSE_WIDTH,
    VOICE_CONTROL,
    VOICE_ATTACK_DECAY,
    VOICE_SUSTAIN_RELEASE,
    VOICE_VOLUME,
    VOICE_PAN,
    VOICE_ROUTE,
    VOICE_ENV,
    VOICE_OSC,
    VOICE_PHASE,
    VOICE_LFSR,
    VOICE_STAGE,
    VOICE_COUNTER,
    VOICE_RESERVED
};

enum sound_envelope_stage { ENVELOPE_RELEASE, ENVELOPE_ATTACK, ENVELOPE_DECAY, ENVELOPE_SUSTAIN };

#define VOICE_GATE UINT32_C(1)
#define VOICE_SYNC UINT32_C(2)
#define VOICE_RING UINT32_C(4)
#define VOICE_TEST UINT32_C(8)

typedef struct {
    int32_t left;
    int32_t right;
    int32_t filter_in;
} SoundMix;

static inline uint32_t sound_read(const uint8_t *state, uint32_t word)
{
    return le_read(state + SOUND_STATE_OFFSET + 4 * word);
}

static inline void sound_write(uint8_t *state, uint32_t word, uint32_t value)
{
    le_write(state + SOUND_STATE_OFFSET + 4 * word, value);
}

static inline uint32_t sound_voice_index(uint32_t voice)
{
    return SOUND_VOICE_BASE + voice * SOUND_VOICE_WORDS;
}

static inline int16_t sound_signed_i16(uint32_t bits)
{
    return (int16_t)(bits < 32768 ? (int32_t)bits : (int32_t)bits - 65536);
}

static inline int32_t sound_asr(int64_t value, uint32_t shift)
{
    int64_t divisor = (int64_t)1 << shift;
    return (int32_t)(value < 0 ? -1 - (-1 - value) / divisor : value / divisor);
}

static inline int16_t clamp_i16(int32_t value)
{
    if (value < INT16_MIN) {
        return INT16_MIN;
    }
    if (value > INT16_MAX) {
        return INT16_MAX;
    }
    return (int16_t)value;
}

static inline uint8_t sound_sram_byte(const uint8_t *state, uint32_t address)
{
    return state[SOUND_RAM_OFFSET + address];
}

void sound_reset(uint8_t *state);
uint32_t sound_valid(const uint8_t *state);
bool sound_register_mapped(uint32_t offset);
uint64_t sound_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data);
void sound_tick_ingress(uint8_t *state, uint32_t packed);
void sound_mix_add(SoundMix *mix, int32_t value, uint32_t pan, bool filtered);
int16_t sound_mix_side(int32_t sum, uint32_t master);

uint32_t sound_channel_read(const uint8_t *state, uint32_t channel, uint32_t reg);
bool sound_channel_word_valid(uint32_t reg, uint32_t value);
bool sound_channel_segment_valid(const uint32_t fields[4], uint32_t control);
bool sound_channel_write(uint8_t *state, uint32_t channel, uint32_t reg, uint32_t value);
bool sound_channel_batch_word_valid(uint32_t word, uint32_t lanes);
bool sound_channel_batch(uint8_t *state, const uint32_t *words, uint32_t count,
                         uint32_t *invalid);
uint32_t sound_channel_frame(uint8_t *state, SoundMix *mix);
uint32_t sound_channel_valid(const uint8_t *state);
uint32_t sound_voice_read(const uint8_t *state, uint32_t voice, uint32_t reg);
bool sound_voice_value_valid(uint32_t reg, uint32_t value);
bool sound_voice_write(uint8_t *state, uint32_t voice, uint32_t reg, uint32_t value);
void sound_voice_frame(uint8_t *state, SoundMix *mix);
uint32_t sound_voice_valid(const uint8_t *state);
void sound_envelope_gate(uint8_t *state, uint32_t index, uint32_t control);
void sound_envelope_rates(uint8_t *state, uint32_t index, uint32_t reg, uint32_t value);
uint32_t sound_envelope_step(uint8_t *state, uint32_t index);
bool sound_envelope_valid(const uint8_t *state, uint32_t index);
int32_t sound_filter_frame(uint8_t *state, int32_t input);
uint32_t sound_filter_valid(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
