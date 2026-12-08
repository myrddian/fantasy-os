/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define SND_FRAME_RATE 44100u

/* A4 is 440 Hz. Both tables round the equal-tempered ratios to their nearest word. */
static const uint32_t note_frequency[128] = {
    3110u, 3295u, 3491u, 3699u, 3919u, 4152u, 4399u, 4660u,
    4937u, 5231u, 5542u, 5872u, 6221u, 6591u, 6983u, 7398u,
    7838u, 8304u, 8797u, 9321u, 9875u, 10462u, 11084u, 11743u,
    12441u, 13181u, 13965u, 14795u, 15675u, 16607u, 17595u, 18641u,
    19750u, 20924u, 22168u, 23486u, 24883u, 26363u, 27930u, 29591u,
    31351u, 33215u, 35190u, 37282u, 39499u, 41848u, 44336u, 46973u,
    49766u, 52725u, 55860u, 59182u, 62701u, 66429u, 70380u, 74565u,
    78998u, 83696u, 88673u, 93945u, 99532u, 105450u, 111721u, 118364u,
    125402u, 132859u, 140759u, 149129u, 157997u, 167392u, 177345u, 187891u,
    199063u, 210900u, 223441u, 236728u, 250804u, 265718u, 281518u, 298258u,
    315993u, 334783u, 354691u, 375782u, 398127u, 421801u, 446882u, 473455u,
    501608u, 531436u, 563036u, 596516u, 631987u, 669567u, 709381u, 751563u,
    796254u, 843601u, 893765u, 946911u, 1003217u, 1062871u, 1126073u, 1193033u,
    1263974u, 1339134u, 1418763u, 1503127u, 1592507u, 1687203u, 1787529u, 1893821u,
    2006434u, 2125742u, 2252146u, 2386065u, 2527948u, 2678268u, 2837526u, 3006254u,
    3185015u, 3374406u, 3575058u, 3787642u, 4012867u, 4251485u, 4504291u, 4772130u,
};

static const uint32_t semitone_scale[12] = {
    16777216u, 17774841u, 18831788u, 19951585u, 21137968u, 22394897u, 23726566u, 25137421u,
    26632170u, 28215802u, 29893600u, 31671166u,
};

static uint32_t phase_ratio(uint32_t hz, uint32_t bits)
{
    uint32_t result = hz / SND_FRAME_RATE;
    uint32_t remainder = hz % SND_FRAME_RATE;

    for (uint32_t bit = 0; bit < bits; bit++) {
        remainder <<= 1;
        result <<= 1;
        if (remainder >= SND_FRAME_RATE) {
            remainder -= SND_FRAME_RATE;
            result++;
        }
    }
    return result + (remainder >= SND_FRAME_RATE / 2u);
}

Cons32DeviceStatus snd_sample_rate_hz(uint32_t hz, uint32_t *out)
{
    if (hz > SND_FRAME_RATE * 8u || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    *out = phase_ratio(hz, 16);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_freq_hz(uint32_t hz, uint32_t *out)
{
    if (hz >= SND_FRAME_RATE || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    *out = phase_ratio(hz, 24);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_freq_note(uint32_t note, uint32_t *out)
{
    if (note >= 128 || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    *out = note_frequency[note];
    return CONS32_DEVICE_OK;
}

/* The bounded operands fit after splitting the product into two 32-bit words. */
static uint32_t scale_rate(uint32_t rate, uint32_t ratio, uint32_t shift)
{
    uint32_t bottom = (rate & 0xffffu) * (ratio & 0xffffu);
    uint32_t middle = (rate >> 16) * (ratio & 0xffffu) + (rate & 0xffffu) * (ratio >> 16);
    uint32_t low = bottom + (middle << 16);
    uint32_t high = (rate >> 16) * (ratio >> 16) + (middle >> 16) + (low < bottom);

    if (shift < 32) {
        uint32_t value = (high << (32u - shift)) | (low >> shift);

        return value + ((low >> (shift - 1u)) & 1u);
    }
    if (shift == 32) {
        return high + (low >> 31);
    }
    return (high >> (shift - 32u)) + ((high >> (shift - 33u)) & 1u);
}

Cons32DeviceStatus snd_sample_rate_note(uint32_t note, uint32_t root_note, uint32_t root_rate,
                                       uint32_t *out)
{
    int32_t delta;
    int32_t octave;
    int32_t step;
    uint32_t rate;

    if (note >= 128 || root_note >= 128 || root_rate > SND_RATE_MAX ||
        !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    delta = (int32_t)note - (int32_t)root_note;
    octave = delta / 12;
    step = delta % 12;
    if (step < 0) {
        step += 12;
        octave--;
    }
    rate = scale_rate(root_rate, semitone_scale[step], (uint32_t)(24 - octave));
    if (rate > SND_RATE_MAX) {
        return CONS32_DEVICE_INVALID;
    }
    *out = rate;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
