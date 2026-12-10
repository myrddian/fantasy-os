/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "sound_pcm.h"

#include "sound_internal.h"

#include <string.h>

enum pcm_word { PCM_SAMPLE, PCM_SLOT, PCM_COUNT, PCM_UNDERRUN, PCM_DATA };

_Static_assert(SOUND_PCM_OFFSET + 4 * (PCM_DATA + SOUND_PCM_WORDS) <= CONS32_DEVICE_BYTES,
               "PCM ingress fits the v19 device suffix");

static uint32_t pcm_read(const uint8_t *state, uint32_t word)
{
    return le_read(state + graphics_layout(state)->seq_device + 4 * word);
}

static void pcm_write(uint8_t *state, uint32_t word, uint32_t value)
{
    le_write(state + graphics_layout(state)->seq_device + 4 * word, value);
}

uint32_t sound_pcm_sample(const uint8_t *state)
{
    return pcm_read(state, PCM_SAMPLE);
}

uint32_t sound_pcm_occupancy(const uint8_t *state)
{
    return pcm_read(state, PCM_COUNT);
}

uint32_t sound_pcm_underruns(const uint8_t *state)
{
    return pcm_read(state, PCM_UNDERRUN);
}

bool sound_pcm_due(const uint8_t *state)
{
    return sound_read(state, SOUND_ACCUMULATOR) >= SOUND_CLOCK_RATE - CONS32_SAMPLE_RATE;
}

bool sound_pcm_push(uint8_t *state, uint32_t packed)
{
    uint32_t count = sound_pcm_occupancy(state);
    if (count == SOUND_PCM_WORDS) {
        return false;
    }
    uint32_t slot = (pcm_read(state, PCM_SLOT) + count) % SOUND_PCM_WORDS;
    pcm_write(state, PCM_DATA + slot, packed);
    pcm_write(state, PCM_COUNT, count + 1);
    return true;
}

uint32_t sound_pcm_pop(uint8_t *state)
{
    uint32_t count = sound_pcm_occupancy(state);
    if (count == 0) {
        return 0;
    }
    uint32_t slot = pcm_read(state, PCM_SLOT);
    uint32_t packed = pcm_read(state, PCM_DATA + slot);
    pcm_write(state, PCM_DATA + slot, 0);
    pcm_write(state, PCM_SLOT, (slot + 1) % SOUND_PCM_WORDS);
    pcm_write(state, PCM_COUNT, count - 1);
    return packed;
}

void sound_pcm_miss(uint8_t *state)
{
    uint32_t misses = sound_pcm_underruns(state);
    pcm_write(state, PCM_UNDERRUN, misses + (misses != UINT32_MAX));
}

void sound_pcm_clear(uint8_t *state)
{
    uint8_t *words = state + graphics_layout(state)->seq_device;
    memset(words + 4 * PCM_SLOT, 0, 4 * (PCM_DATA + SOUND_PCM_WORDS - PCM_SLOT));
}

void sound_pcm_advance(uint8_t *state)
{
    if (sound_pcm_due(state)) {
        pcm_write(state, PCM_SAMPLE, sound_pcm_sample(state) + 1);
    }
}

bool sound_pcm_state_valid(const uint8_t *state, bool stream_bound)
{
    uint32_t head = pcm_read(state, PCM_SLOT);
    uint32_t count = pcm_read(state, PCM_COUNT);
    if (head >= SOUND_PCM_WORDS || count > SOUND_PCM_WORDS || (!stream_bound && count != 0)) {
        return false;
    }
    for (uint32_t i = count; i < SOUND_PCM_WORDS; i++) {
        if (pcm_read(state, PCM_DATA + (head + i) % SOUND_PCM_WORDS) != 0) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
