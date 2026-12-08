/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

#include "../../hardware/devices/sound_internal.h"

#include <stdlib.h>

static void frame_clock_spacing(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(CONS32_SAMPLE_RATE == 44100);
    int16_t pcm[2];
    uint32_t previous = 0;
    uint32_t frames = 0;
    for (uint32_t edge = 1; edge <= 16000000; edge++) {
        cons32_devices_tick(state);
        if (cons32_audio_read(state, pcm, 1) != 0) {
            if (frames == 0) {
                assert(edge == 363);
            }
            uint32_t gap = edge - previous;
            assert(gap == 362 || gap == 363);
            assert(pcm[0] == 0 && pcm[1] == 0);
            frames++;
            previous = edge;
        }
    }
    assert(frames == 44100);
    assert(previous == 16000000);
}

static void ring_drops_oldest(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(CONS32_SAMPLE_CAPACITY == 4096);
    set_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 0x030201);
    set_word(state, CHANNEL(0) + CH_LENGTH, 3);
    set_word(state, CHANNEL(0) + CH_RATE, 0x10000);
    set_word(state, CHANNEL(0) + CH_VOLUME, 255);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
    tick_frames(state, 0, CONS32_SAMPLE_CAPACITY + 1);

    int16_t frames[2 * CONS32_SAMPLE_CAPACITY];
    assert(cons32_audio_read(state, frames, 0) == 0);
    assert(cons32_audio_read(state, frames, CONS32_SAMPLE_CAPACITY) == CONS32_SAMPLE_CAPACITY);
    /* The first 8-bit point (1) was dropped. Each point p maps to left 253p for p = 1..3. */
    assert(frames[0] == 506 && frames[1] == 0);
    assert(frames[2] == 759 && frames[3] == 0);
    assert(frames[4] == 0 && frames[5] == 0);
    assert(cons32_audio_read(state, frames, 1) == 0);
}

static void sram_wrap_and_peek_no_side_effect(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 0x1ffffc);
    set_word(state, SRAM_DATA, 0x12345678);
    expect_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 0xa1b2c3d4);
    expect_word(state, SRAM_ADDR, 4);
    assert(write_word(state, SRAM_ADDR, 0x200000) == FAILURE);
    assert(write_word(state, SRAM_ADDR, 2) == FAILURE);
    expect_word(state, SRAM_ADDR, 4);

    set_word(state, SRAM_ADDR, 0x1ffffc);
    uint32_t value;
    for (uint32_t peek = 0; peek < 2; peek++) {
        assert(cons32_sound_peek(state, 4, &value) == 1);
        assert(value == 0x12345678);
        expect_word(state, SRAM_ADDR, 0x1ffffc);
    }
    assert(cons32_sound_peek(state, 0x1c, &value) == 0);
    assert(cons32_sound_peek(state, 5, &value) == 0);
    assert(cons32_sound_peek(state, 0x1000, &value) == 0);
    assert(cons32_sound_peek(state, 0xfffffffcu, &value) == 0);
    expect_frame(state, 0, 0);
    expect_word(state, SRAM_DATA, 0x12345678);
    expect_word(state, SRAM_ADDR, 0);
    expect_word(state, SRAM_DATA, 0xa1b2c3d4);
    expect_word(state, SRAM_ADDR, 4);
}

static void sram_preserved_by_reset(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 12);
    set_word(state, SRAM_DATA, 0x01020304);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    expect_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_ADDR, 12);
    expect_word(state, SRAM_DATA, 0x01020304);

    uint8_t *fresh = calloc(CONS32_DEVICE_BYTES, 1);
    assert(fresh != NULL);
    cons32_devices_reset(fresh, CONS32_RAM_BYTES);
    set_word(fresh, SRAM_ADDR, 12);
    expect_word(fresh, SRAM_DATA, 0);
    free(fresh);
}

static void globals_ranges(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    expect_word(state, MASTER_VOLUME, 0xffff);
    set_word(state, MASTER_VOLUME, 0x12345678);
    expect_word(state, MASTER_VOLUME, 0x5678);
    set_word(state, FILTER_CUTOFF, 2047);
    set_word(state, FILTER_RESONANCE, 15);
    set_word(state, FILTER_MODE, 7);
    assert(write_word(state, FILTER_CUTOFF, 2048) == FAILURE);
    assert(write_word(state, FILTER_RESONANCE, 16) == FAILURE);
    assert(write_word(state, FILTER_MODE, 8) == FAILURE);
    expect_word(state, FILTER_CUTOFF, 2047);
    expect_word(state, FILTER_RESONANCE, 15);
    expect_word(state, FILTER_MODE, 7);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, SOUND_BASE, 0, 3) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_WRITE, SOUND_BASE, 0, 7) == FAILURE);
    assert(read_word(state, SOUND_BASE + 1) == FAILURE);
    assert(read_word(state, SOUND_BASE + 0x1c) == FAILURE);
    assert(write_word(state, SOUND_BASE + 0xfc, 0) == FAILURE);
    assert(read_word(state, SOUND_BASE + 0xffc) == FAILURE);
    assert(read_word(state, 0xf0053000) == FAILURE);
    assert(write_word(state, 0xf005303c, 1) == FAILURE);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    expect_word(state, MASTER_VOLUME, 0xffff);
    expect_word(state, FILTER_CUTOFF, 0);
    expect_word(state, FILTER_RESONANCE, 0);
    expect_word(state, FILTER_MODE, 0);
}

static void mix_saturates(void)
{
    SoundMix positive = {0};
    SoundMix negative = {0};
    for (uint32_t source = 0; source < 16; source++) {
        sound_mix_add(&positive, 32767, 128, false);
        sound_mix_add(&negative, -32768, 128, false);
    }
    assert(sound_mix_side(positive.left, 255) == 32767);
    assert(sound_mix_side(positive.right, 255) == 32767);
    assert(sound_mix_side(negative.left, 255) == -32768);
    assert(sound_mix_side(negative.right, 255) == -32768);
}

void test_sound_output(uint8_t *state)
{
    frame_clock_spacing(state);
    ring_drops_oldest(state);
    sram_wrap_and_peek_no_side_effect(state);
    sram_preserved_by_reset(state);
    globals_ranges(state);
    mix_saturates();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
