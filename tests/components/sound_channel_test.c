/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

static void load_ramp(uint8_t *state)
{
    set_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 0x04030201);
    set_word(state, SRAM_DATA, 0x08070605);
    set_word(state, SRAM_DATA, 0x0c0b0a09);
    set_word(state, SRAM_DATA, 0x100f0e0d);
}

static void start_channel(uint8_t *state, uint32_t length, uint32_t rate)
{
    set_word(state, CHANNEL(0) + CH_LENGTH, length);
    set_word(state, CHANNEL(0) + CH_RATE, rate);
    set_word(state, CHANNEL(0) + CH_VOLUME, 255);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
}

static void channel_one_shot(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    start_channel(state, 4, 0x10000);

    /* Point p becomes 256p, then floors to 255p, 254p and 253p at the three gains. */
    const int16_t left[] = {253, 506, 759, 1012, 0};
    for (uint32_t frame = 0; frame < 5; frame++) {
        expect_frame(state, left[frame], 0);
    }
    expect_word(state, CHANNEL(0) + CH_CONTROL, 0);
    expect_word(state, CHANNEL(0) + CH_POSITION, 4);
    assert(cons32_devices_valid(state));

    set_word(state, CHANNEL(0) + CH_LENGTH, 0);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
    expect_frame(state, 0, 0);
}

static void channel_rate_half(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    start_channel(state, 2, 0x8000);
    expect_frame(state, 253, 0);
    expect_frame(state, 253, 0);
    expect_frame(state, 506, 0);
    expect_frame(state, 506, 0);
    expect_frame(state, 0, 0);
    expect_word(state, CHANNEL(0) + CH_POSITION, 2);
}

static void channel_loop_wrap_overshoot(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    set_word(state, CHANNEL(0) + CH_LOOP_START, 8);
    set_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 8);
    start_channel(state, 16, 0x30000);
    const uint32_t positions[] = {0, 3, 6, 9, 12, 15, 10, 13, 8};
    const int16_t left[] = {253, 1012, 1771, 2530, 3289, 4048, 2783, 3542, 2277};
    for (uint32_t frame = 0; frame < 9; frame++) {
        expect_word(state, CHANNEL(0) + CH_POSITION, positions[frame]);
        expect_frame(state, left[frame], 0);
    }
    expect_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
}

static void channel_max_rate_tight_loop(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    set_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 8);
    start_channel(state, 16, 0x80000);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_IRQ);
    for (uint32_t frame = 0; frame < 4; frame++) {
        expect_word(state, CHANNEL(0) + CH_POSITION, 0);
        expect_word(state, SOUND_STATUS_REG, 0);
        expect_frame(state, 253, 0);
        expect_word(state, SOUND_STATUS_REG, 1);
        set_word(state, SOUND_STATUS_REG, 1);
    }
}

static void channel_pending_relatch(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    start_channel(state, 3, 0x28000);
    expect_frame(state, 253, 0);

    set_word(state, CHANNEL(0) + CH_START, 8);
    set_word(state, CHANNEL(0) + CH_LENGTH, 6);
    expect_word(state, CHANNEL(0) + CH_START, 8);
    expect_word(state, CHANNEL(0) + CH_LENGTH, 6);
    expect_frame(state, 759, 0);
    /* 2.5 + 2.5 reaches 5.0, two points past the old end. */
    expect_word(state, CHANNEL(0) + CH_POSITION, 2);
    expect_frame(state, 2783, 0);
    expect_frame(state, 3289, 0);
    expect_frame(state, 0, 0);
    expect_word(state, CHANNEL(0) + CH_POSITION, 6);
}

static void channel_retrigger_takes_pending(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    start_channel(state, 4, 0x10000);
    expect_frame(state, 253, 0);

    set_word(state, CHANNEL(0) + CH_START, 8);
    set_word(state, CHANNEL(0) + CH_LENGTH, 2);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
    expect_word(state, CHANNEL(0) + CH_POSITION, 0);
    expect_frame(state, 2277, 0);
    expect_frame(state, 2530, 0);
    expect_frame(state, 0, 0);
    expect_word(state, CHANNEL(0) + CH_CONTROL, 0);
}

static void channel_pending_short_sample(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    start_channel(state, 2, 0x80000);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_IRQ);
    set_word(state, CHANNEL(0) + CH_START, 8);
    set_word(state, CHANNEL(0) + CH_LENGTH, 4);
    expect_frame(state, 253, 0);
    /* The first event overshoots by six points, already past the replacement's end. */
    expect_word(state, CHANNEL(0) + CH_POSITION, 4);
    expect_word(state, CHANNEL(0) + CH_CONTROL, CH_IRQ);
    expect_word(state, SOUND_STATUS_REG, 1);
    set_word(state, IRQ_ACK_REG, SOUND_IRQ);
    set_word(state, SOUND_STATUS_REG, 1);
    expect_frame(state, 0, 0);
    expect_word(state, SOUND_STATUS_REG, 0);
    expect_word(state, IRQ_PENDING_REG, 0);
    assert(cons32_devices_valid(state));
}

static void channel_16bit_points(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 0x80007fff);
    set_word(state, SRAM_DATA, 0xff000100);
    set_word(state, CHANNEL(0) + CH_START, 1);
    set_word(state, CHANNEL(0) + CH_LENGTH, 4);
    set_word(state, CHANNEL(0) + CH_RATE, 0x10000);
    set_word(state, CHANNEL(0) + CH_VOLUME, 255);
    assert(write_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_PCM16) == FAILURE);
    expect_word(state, CHANNEL(0) + CH_CONTROL, 0);
    set_word(state, CHANNEL(0) + CH_START, 0);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_PCM16);

    /* Positive full scale floors 32767 -> 32639 -> 32511 -> 32384.
       Negative full scale floors -32768 -> -32640 -> -32513 -> -32386. */
    expect_frame(state, 32384, 0);
    expect_frame(state, -32386, 0);
    expect_frame(state, 253, 0);
    expect_frame(state, -255, 0);
    expect_frame(state, 0, 0);
}

static void channel_last_sample_word(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 0x1ffffc);
    set_word(state, SRAM_DATA, 0xff000000);
    set_word(state, CHANNEL(0) + CH_START, 0x1ffffe);
    set_word(state, CHANNEL(0) + CH_LENGTH, 1);
    set_word(state, CHANNEL(0) + CH_RATE, 0x10000);
    set_word(state, CHANNEL(0) + CH_VOLUME, 255);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_PCM16);
    expect_frame(state, -255, 0);
    expect_frame(state, 0, 0);
}

static void channel_validation(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    load_ramp(state);
    assert(write_word(state, CHANNEL(0) + CH_START, 0x200000) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_LENGTH, 0x200001) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_LOOP_START, 0x200001) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 0x200001) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_RATE, 0x80001) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_VOLUME, 256) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_PAN, 256) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_CONTROL, 0x10) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 4) == FAILURE);
    assert(write_word(state, CHANNEL(0) + CH_POSITION, 1) == FAILURE);
    assert(read_word(state, CHANNEL(0) + 0x24) == FAILURE);
    set_word(state, CHANNEL(0) + CH_LENGTH, 8);
    set_word(state, CHANNEL(0) + CH_LOOP_START, 1);
    set_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 8);
    assert(write_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY) == FAILURE);
    set_word(state, CHANNEL(0) + CH_LOOP_START, 0);
    set_word(state, CHANNEL(0) + CH_START, 0x1ffffc);
    assert(write_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY) == FAILURE);

    set_word(state, CHANNEL(0) + CH_START, 0);
    start_channel(state, 8, 0x80000);
    set_word(state, CHANNEL(0) + CH_LENGTH, 3);
    assert(cons32_devices_valid(state)); /* A guest can snapshot between pending register writes. */
    assert(write_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_IRQ) == FAILURE);
    expect_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY);
    expect_word(state, CHANNEL(0) + CH_LENGTH, 3);
    expect_frame(state, 253, 0);
    expect_word(state, CHANNEL(0) + CH_LENGTH, 8);
    expect_word(state, CHANNEL(0) + CH_POSITION, 0);
    expect_frame(state, 253, 0);
    assert(cons32_devices_valid(state));
}

static void sample_ram_write_precedes_frame(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, SRAM_ADDR, 0);
    set_word(state, SRAM_DATA, 1);
    set_word(state, SRAM_ADDR, 0);
    start_channel(state, 1, 0x10000);
    tick(state, 362);
    set_word(state, SRAM_DATA, 2);
    expect_frame(state, 506, 0);
}

void test_sound_channels(uint8_t *state)
{
    channel_one_shot(state);
    channel_rate_half(state);
    channel_loop_wrap_overshoot(state);
    channel_max_rate_tight_loop(state);
    channel_pending_relatch(state);
    channel_retrigger_takes_pending(state);
    channel_pending_short_sample(state);
    channel_16bit_points(state);
    channel_last_sample_word(state);
    channel_validation(state);
    sample_ram_write_precedes_frame(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
