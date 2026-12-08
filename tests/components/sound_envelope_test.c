/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

static void envelope_attack_decay_sustain(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_ATTACK_DECAY, 0x10);
    set_word(state, VOICE(0) + V_SUSTAIN_RELEASE, 0x80);
    set_word(state, VOICE(0) + V_CONTROL, V_GATE);
    tick_frames(state, 0, 1);
    expect_word(state, VOICE(0) + V_ENV, 0);
    tick_frames(state, 1, 1);
    expect_word(state, VOICE(0) + V_ENV, 1);
    tick_frames(state, 2, 507);
    expect_word(state, VOICE(0) + V_ENV, 254);
    tick_frames(state, 509, 1);
    expect_word(state, VOICE(0) + V_ENV, 255);

    /* 255 to 136 takes 119 single-frame steps, all above level 128. */
    tick_frames(state, 510, 118);
    expect_word(state, VOICE(0) + V_ENV, 137);
    tick_frames(state, 628, 1);
    expect_word(state, VOICE(0) + V_ENV, 136);
    tick_frames(state, 629, 300);
    expect_word(state, VOICE(0) + V_ENV, 136);
    assert(cons32_devices_valid(state));
}

static void envelope_release_curve(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_SUSTAIN_RELEASE, 0xf0);
    set_word(state, VOICE(0) + V_CONTROL, V_GATE);
    tick_frames(state, 0, 255);
    expect_word(state, VOICE(0) + V_ENV, 255);
    set_word(state, VOICE(0) + V_CONTROL, 0);

    const struct {
        uint32_t release_frame;
        uint32_t level;
    } points[] = {
        {127, 128}, /* 127 steps, period 1 */
        {255, 64},  /* 64 steps, period 2 */
        {383, 32},  /* 32 steps, period 4 */
        {511, 16},  /* 16 steps, period 8 */
        {639, 8},   /* 8 steps, period 16 */
        {894, 1},   /* Just before the eighth step with period 32 */
        {895, 0},
    };
    uint32_t previous = 0;
    for (uint32_t i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
        tick_frames(state, 255 + previous, points[i].release_frame - previous);
        expect_word(state, VOICE(0) + V_ENV, points[i].level);
        previous = points[i].release_frame;
    }
    tick_frames(state, 1150, 300);
    expect_word(state, VOICE(0) + V_ENV, 0);
    assert(cons32_devices_valid(state));
}

static void envelope_retrigger(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_word(state, VOICE(0) + V_ATTACK_DECAY, 0x10);
    set_word(state, VOICE(0) + V_CONTROL, V_GATE);
    tick_frames(state, 0, 20);
    expect_word(state, VOICE(0) + V_ENV, 10);
    set_word(state, VOICE(0) + V_CONTROL, 0);
    tick_frames(state, 20, 17);
    expect_word(state, VOICE(0) + V_ENV, 9);
    set_word(state, VOICE(0) + V_CONTROL, V_GATE);
    tick_frames(state, 37, 1);
    expect_word(state, VOICE(0) + V_ENV, 9);
    tick_frames(state, 38, 1);
    expect_word(state, VOICE(0) + V_ENV, 10);
}

void test_sound_envelopes(uint8_t *state)
{
    envelope_attack_decay_sustain(state);
    envelope_release_curve(state);
    envelope_retrigger(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
