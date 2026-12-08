/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

#define FILTER_LIMIT INT32_C(1048576)

static int32_t filter_state(const uint8_t *state, uint32_t word)
{
    uint32_t bits = sound_read(state, word);
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
}

static int32_t clamp_filter(int32_t value)
{
    if (value < -FILTER_LIMIT) {
        return -FILTER_LIMIT;
    }
    if (value > FILTER_LIMIT) {
        return FILTER_LIMIT;
    }
    return value;
}

int32_t sound_filter_frame(uint8_t *state, int32_t input)
{
    int32_t low = filter_state(state, SOUND_FILTER_LOW);
    int32_t band = filter_state(state, SOUND_FILTER_BAND);
    /* Q16 products need more than 32 bits before flooring and saturating. */
    int64_t f = 64 + 32 * sound_read(state, SOUND_CUTOFF);
    int64_t q = 65536 - 3840 * sound_read(state, SOUND_RESONANCE);
    low = clamp_filter(low + sound_asr(f * band, 16));
    int32_t high = input - low - sound_asr(q * band, 16);
    band = clamp_filter(band + sound_asr(f * high, 16));
    sound_write(state, SOUND_FILTER_LOW, (uint32_t)low);
    sound_write(state, SOUND_FILTER_BAND, (uint32_t)band);

    uint32_t mode = sound_read(state, SOUND_FILTER_MODE);
    int32_t result = (mode & 1u ? low : 0) + (mode & 2u ? band : 0) + (mode & 4u ? high : 0);
    return clamp_i16(result);
}

uint32_t sound_filter_valid(const uint8_t *state)
{
    int32_t low = filter_state(state, SOUND_FILTER_LOW);
    int32_t band = filter_state(state, SOUND_FILTER_BAND);
    return low >= -FILTER_LIMIT && low <= FILTER_LIMIT && band >= -FILTER_LIMIT &&
           band <= FILTER_LIMIT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
