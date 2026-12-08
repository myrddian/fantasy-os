/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#define OK CONS32_DEVICE_OK
#define BAD CONS32_DEVICE_INVALID
#define BUSY CONS32_DEVICE_BUSY

static bool check_rates(void)
{
    uint32_t value;

    CHECK(snd_voice_freq_hz(440, &value) == OK && value == 167392u);
    CHECK(snd_voice_freq_hz(44099, &value) == OK && value == 16776836u);
    CHECK(snd_voice_freq_hz(44100, &value) == BAD && value == 16776836u);
    CHECK(snd_voice_freq_note(69, &value) == OK && value == 167392u);
    CHECK(snd_voice_freq_note(0, &value) == OK && value == 3110u);
    CHECK(snd_voice_freq_note(128, &value) == BAD && value == 3110u);
    CHECK(snd_sample_rate_hz(440, &value) == OK && value == 654u);
    CHECK(snd_sample_rate_hz(352800, &value) == OK && value == SND_RATE_MAX);
    CHECK(snd_sample_rate_hz(352801, &value) == BAD && value == SND_RATE_MAX);
    CHECK(snd_sample_rate_note(81, 69, 65536u, &value) == OK && value == 131072u);
    CHECK(snd_sample_rate_note(57, 69, 65536u, &value) == OK && value == 32768u);
    CHECK(snd_sample_rate_note(76, 69, 65536u, &value) == OK && value == 98193u);
    CHECK(snd_sample_rate_note(0, 127, SND_RATE_MAX, &value) == OK && value == 342u);
    CHECK(snd_sample_rate_note(127, 0, SND_RATE_MAX, &value) == BAD && value == 342u);
    return true;
}

static bool check_voice_steal(uint32_t fixed, const SndVoiceSpec *spec)
{
    uint32_t active[7];
    uint32_t winner = 81;
    uint32_t reserved;
    SndVoiceState state;

    for (uint32_t index = 0; index < 7; index++) {
        CHECK(snd_voice_start(spec, 2, &active[index]) == OK);
    }
    CHECK(snd_voice_start(spec, 2, &winner) == BUSY && winner == 81);
    CHECK(snd_voice_start(spec, 3, &winner) == OK);
    CHECK(snd_voice_inspect(fixed, &state) == OK);
    CHECK(snd_voice_inspect(active[0], &state) == BAD);
    CHECK(snd_voice_inspect(winner, &state) == OK);
    TaskSleep(20);
    CHECK(snd_voice_gate(winner, 0) == OK);
    CHECK(snd_voice_inspect(winner, &state) == OK && state.envelope > 0);
    TaskSleep(100);
    CHECK(snd_voice_inspect(winner, &state) == BAD);
    CHECK(snd_voice_reserve(1, &reserved) == OK && reserved != winner);
    CHECK(snd_voice_stop(reserved) == OK);
    for (uint32_t index = 1; index < 7; index++) {
        CHECK(snd_voice_stop(active[index]) == OK);
    }
    return true;
}

bool check_voices(void)
{
    SndVoiceSpec spec = {167392u, 0x600u, SND_VOICE_PULSE, 0, 0xf0u, 91, 240, 0};
    SndVoiceState state = {73, 92};
    uint32_t fixed;

    CHECK(check_rates());
    CHECK(snd_voice_reserve(0, &fixed) == OK);
    CHECK(snd_voice_configure(fixed, &spec) == OK);
    CHECK(snd_voice_inspect(fixed, &state) == OK && state.envelope == 0);
    CHECK(*CONS32_VOICE_FREQ(0) == 167392u && *CONS32_VOICE_PULSE_WIDTH(0) == 0x600u);
    CHECK(*CONS32_VOICE_CONTROL(0) == SND_VOICE_PULSE);
    CHECK(*CONS32_VOICE_SUSTAIN_RELEASE(0) == 0xf0u && *CONS32_VOICE_PAN(0) == 240);
    spec.control = SND_VOICE_SAW | SND_VOICE_PULSE;
    CHECK(snd_voice_configure(fixed, &spec) == BAD && *CONS32_VOICE_CONTROL(0) == SND_VOICE_PULSE);
    spec.control = SND_VOICE_PULSE;
    CHECK(snd_voice_gate(fixed, 1) == OK);
    TaskSleep(20);
    CHECK(snd_voice_inspect(fixed, &state) == OK && state.envelope == 255);
    CHECK(state.oscillator == 0 || state.oscillator == 255);
    CHECK(check_voice_steal(fixed, &spec));
    CHECK(snd_voice_stop(fixed) == OK && *CONS32_VOICE_CONTROL(0) == 0);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
