/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

static void voice_saw_and_osc(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_FREQ, 0x100000);
    set_word(state, VOICE(0) + V_CONTROL, V_SAW);
    expect_word(state, VOICE(0) + V_OSC, 0);
    for (uint32_t frame = 1; frame <= 17; frame++) {
        tick_frames(state, frame - 1, 1);
        expect_word(state, VOICE(0) + V_OSC, (16 * frame) & 0xff);
    }
}

static void voice_triangle_pulse(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_FREQ, 0x400000);
    set_word(state, VOICE(0) + V_CONTROL, V_TRIANGLE);
    set_word(state, VOICE(1) + V_FREQ, 0x400000);
    set_word(state, VOICE(1) + V_CONTROL, V_PULSE);
    set_word(state, VOICE(1) + V_PULSE_WIDTH, 0x800);

    /* The phases are 400000, 800000, c00000, 000000. */
    const uint32_t triangle[] = {0x80, 0xff, 0x7f, 0};
    const uint32_t pulse[] = {0, 0xff, 0xff, 0};
    for (uint32_t frame = 0; frame < 4; frame++) {
        tick_frames(state, frame, 1);
        expect_word(state, VOICE(0) + V_OSC, triangle[frame]);
        expect_word(state, VOICE(1) + V_OSC, pulse[frame]);
    }
}

static void voice_noise_lfsr(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_FREQ, 0x080000);
    set_word(state, VOICE(0) + V_CONTROL, V_NOISE | V_TEST);
    tick_frames(state, 0, 2);
    expect_word(state, VOICE(0) + V_OSC, 0xff);
    set_word(state, VOICE(0) + V_CONTROL, V_NOISE);

    /* Starting with all ones, taps 22 and 17 agree for the first 18 shifts. */
    const uint32_t bits[] = {
        0x7ffffe, 0x7ffffc, 0x7ffff8, 0x7ffff0, 0x7fffe0, 0x7fffc0, 0x7fff80, 0x7fff00,
    };
    uint8_t *lfsr = snapshot_sound_word(state, 144 + 11);
    for (uint32_t shift = 0; shift < 8; shift++) {
        tick_frames(state, 2 + 2 * shift, 1);
        assert(snapshot_read_word(lfsr) == bits[shift]);
        expect_word(state, VOICE(0) + V_OSC, 0xff);
        tick_frames(state, 3 + 2 * shift, 1);
        assert(snapshot_read_word(lfsr) == bits[shift]);
    }
    /* Shift 16 is the first zero to reach the top eight output bits. */
    tick_frames(state, 18, 15);
    expect_word(state, VOICE(0) + V_OSC, 0xfe);
    set_word(state, VOICE(0) + V_CONTROL, V_NOISE | V_TEST);
    tick_frames(state, 33, 1);
    assert(snapshot_read_word(lfsr) == 0x7fffff);
    expect_word(state, VOICE(0) + V_OSC, 0xff);
}

static void voice_sync_ring(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(7) + V_FREQ, 0x800000);
    set_word(state, VOICE(0) + V_FREQ, 0x800000);
    set_word(state, VOICE(0) + V_CONTROL, V_SAW | V_SYNC);
    set_word(state, VOICE(1) + V_FREQ, 0x100000);
    set_word(state, VOICE(1) + V_CONTROL, V_SAW | V_SYNC);

    /* Voice 7 resets voice 0 and the pre-sync rise on voice 0 resets voice 1. */
    tick_frames(state, 0, 1);
    expect_word(state, VOICE(0) + V_OSC, 0);
    expect_word(state, VOICE(1) + V_OSC, 0);
    tick_frames(state, 1, 1);
    expect_word(state, VOICE(0) + V_OSC, 0x80);
    expect_word(state, VOICE(1) + V_OSC, 0);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_FREQ, 0x800000);
    set_word(state, VOICE(1) + V_FREQ, 0x100000);
    set_word(state, VOICE(1) + V_CONTROL, V_TRIANGLE | V_RING);
    tick_frames(state, 0, 1);
    /* The previous voice MSB inverts 0x200 to 0xdff. */
    expect_word(state, VOICE(1) + V_OSC, 0xdf);
    tick_frames(state, 1, 1);
    expect_word(state, VOICE(1) + V_OSC, 0x40);
}

static void voice_bad_waveform_silent(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_FREQ, 0x200000);
    set_word(state, VOICE(0) + V_CONTROL, V_GATE);
    set_word(state, VOICE(0) + V_VOLUME, 255);
    expect_frame(state, 0, 0);
    expect_word(state, VOICE(0) + V_OSC, 0);
    expect_word(state, VOICE(0) + V_ENV, 1);

    set_word(state, VOICE(0) + V_CONTROL, V_GATE | V_TRIANGLE | V_SAW);
    expect_frame(state, 0, 0);
    expect_word(state, VOICE(0) + V_OSC, 0);
    expect_word(state, VOICE(0) + V_ENV, 2);
}

static void voice_validation(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(write_word(state, VOICE(7) + V_FREQ, 0x1000000) == FAILURE);
    assert(write_word(state, VOICE(7) + V_PULSE_WIDTH, 0x1000) == FAILURE);
    assert(write_word(state, VOICE(7) + V_CONTROL, 256) == FAILURE);
    assert(write_word(state, VOICE(7) + V_ATTACK_DECAY, 256) == FAILURE);
    assert(write_word(state, VOICE(7) + V_SUSTAIN_RELEASE, 256) == FAILURE);
    assert(write_word(state, VOICE(7) + V_VOLUME, 256) == FAILURE);
    assert(write_word(state, VOICE(7) + V_PAN, 256) == FAILURE);
    assert(write_word(state, VOICE(7) + V_ROUTE, 2) == FAILURE);
    assert(write_word(state, VOICE(7) + V_ENV, 1) == FAILURE);
    assert(write_word(state, VOICE(7) + V_OSC, 1) == FAILURE);
    assert(read_word(state, VOICE(7) + 0x28) == FAILURE);
    expect_word(state, VOICE(7) + V_FREQ, 0);
    expect_word(state, VOICE(7) + V_CONTROL, 0);
    assert(cons32_devices_valid(state));
}

static void voice_mix_saturates(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t voice = 0; voice < 8; voice++) {
        set_word(state, VOICE(voice) + V_CONTROL, V_GATE | V_PULSE);
        set_word(state, VOICE(voice) + V_PULSE_WIDTH, 0);
        set_word(state, VOICE(voice) + V_SUSTAIN_RELEASE, 0xf0);
        set_word(state, VOICE(voice) + V_VOLUME, 255);
        set_word(state, VOICE(voice) + V_PAN, 128);
    }
    tick_frames(state, 0, 255);
    int16_t pcm[2 * 255];
    assert(cons32_audio_read(state, pcm, 255) == 255);
    assert(pcm[508] == 32767 && pcm[509] == 32767);
    for (uint32_t voice = 0; voice < 8; voice++) {
        expect_word(state, VOICE(voice) + V_ENV, 255);
        set_word(state, VOICE(voice) + V_PULSE_WIDTH, 0xfff);
    }
    expect_frame(state, -32768, -32768);
}

void test_sound_voices(uint8_t *state)
{
    voice_saw_and_osc(state);
    voice_triangle_pulse(state);
    voice_noise_lfsr(state);
    voice_sync_ring(state);
    voice_bad_waveform_silent(state);
    voice_validation(state);
    voice_mix_saturates(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
