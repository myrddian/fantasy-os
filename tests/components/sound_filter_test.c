/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

#include "../../hardware/devices/sound_internal.h"

#define LOW_WORD 9
#define BAND_WORD 10

static void filter_step_fixture(uint8_t *state)
{
    const struct {
        uint32_t low;
        uint32_t band;
        int32_t high;
    } expected[] = {
        {0, 8200, 16384},    /* 0 + floor(32800 * 16384 / 65536) = 8200 */
        {4104, 10241, 4080}, /* 16384 - 4104 - 8200 = 4080 */
        {9229, 8696, -3086}, /* Negative band increment floors to -1545 */
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, FILTER_CUTOFF, 1023);
    set_word(state, FILTER_MODE, 4);
    for (uint32_t frame = 0; frame < 3; frame++) {
        assert(sound_filter_frame(state, 16384) == expected[frame].high);
        assert(snapshot_read_word(snapshot_sound_word(state, LOW_WORD)) == expected[frame].low);
        assert(snapshot_read_word(snapshot_sound_word(state, BAND_WORD)) == expected[frame].band);
    }
}

static void filter_modes_sum(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, FILTER_CUTOFF, 1023);
    set_word(state, FILTER_MODE, 7);
    /* First fixture step: low 0 + band 8200 + high 16384. */
    assert(sound_filter_frame(state, 16384) == 24584);
    assert(sound_filter_frame(state, 16384) == 18425);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, FILTER_CUTOFF, 1023);
    set_word(state, FILTER_MODE, 7);
    assert(sound_filter_frame(state, 50000) == 32767);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, FILTER_CUTOFF, 1023);
    set_word(state, FILTER_MODE, 7);
    assert(sound_filter_frame(state, -50000) == -32768);
}

static bool filter_state_in_range(const uint8_t *word)
{
    uint32_t value = snapshot_read_word(word);
    return value <= 0x100000 || value >= 0xfff00000;
}

static void filter_saturation(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, FILTER_CUTOFF, 2047);
    set_word(state, FILTER_RESONANCE, 15);
    set_word(state, FILTER_MODE, 7);
    uint8_t *low = snapshot_sound_word(state, LOW_WORD);
    uint8_t *band = snapshot_sound_word(state, BAND_WORD);

    /* Starting at the upper limits, a positive band attempts to push low over its limit. */
    snapshot_write_word(low, 0x100000);
    snapshot_write_word(band, 0x100000);
    sound_filter_frame(state, 0);
    assert(snapshot_read_word(low) == 0x100000);
    assert(filter_state_in_range(band));

    /* With low deeply negative and small f, high is positive and pushes band over its limit. */
    set_word(state, FILTER_CUTOFF, 0);
    snapshot_write_word(low, 0xfff00000);
    snapshot_write_word(band, 0x100000);
    sound_filter_frame(state, 32767);
    assert(snapshot_read_word(band) == 0x100000);
    assert(filter_state_in_range(low));

    set_word(state, FILTER_CUTOFF, 2047);
    for (uint32_t frame = 0; frame < 256; frame++) {
        sound_filter_frame(state, frame % 8 < 4 ? 32767 : -32768);
        assert(filter_state_in_range(low) && filter_state_in_range(band));
    }
}

static void channel_routed_to_filter(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 64);
    set_word(state, CHANNEL(0) + CH_LENGTH, 1);
    set_word(state, CHANNEL(0) + CH_VOLUME, 128);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_FILTER);
    set_word(state, FILTER_MODE, 4);

    /* The first high-pass frame is 8192 (64*256 scaled by volume), scaled to 8160 by master. */
    expect_frame(state, 8160, 8160);
    set_word(state, CHANNEL(0) + CH_PAN, 255);
    /* On frame two, low is still 0 and prior band feedback is 8, so the high pass is 8184. */
    expect_frame(state, 8152, 8152);

    set_word(state, FILTER_MODE, 0);
    expect_frame(state, 0, 0);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
    set_word(state, CHANNEL(0) + CH_PAN, 64);
    set_word(state, MASTER_VOLUME, 0x4080);
    /* Without the filter, pan gives L 6112 and R 2048; master scales to 3056 and 512. */
    expect_frame(state, 3056, 512);
}

void test_sound_filter(uint8_t *state)
{
    filter_step_fixture(state);
    filter_modes_sum(state);
    filter_saturation(state);
    channel_routed_to_filter(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
