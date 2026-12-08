/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

#define SYNC_BIT UINT32_C(0x800000)
#define NOISE_BIT UINT32_C(0x080000)

enum waveform { TRIANGLE = 1, SAW = 2, PULSE = 4, NOISE = 8 };

static const uint32_t VOICE_LIMITS[] = {
    SOUND_PHASE_MASK, 0xfff, 255, 255, 255, 255, 255, 1, 255, 255,
};

uint32_t sound_voice_read(const uint8_t *state, uint32_t voice, uint32_t reg)
{
    return sound_read(state, sound_voice_index(voice) + reg);
}

bool sound_voice_value_valid(uint32_t reg, uint32_t value)
{
    return reg <= VOICE_OSC && value <= VOICE_LIMITS[reg];
}

bool sound_voice_write(uint8_t *state, uint32_t voice, uint32_t reg, uint32_t value)
{
    if (!sound_voice_value_valid(reg, value)) {
        return false;
    }
    uint32_t index = sound_voice_index(voice);
    switch (reg) {
    case VOICE_CONTROL:
        sound_envelope_gate(state, index, value);
        break;
    case VOICE_ATTACK_DECAY:
    case VOICE_SUSTAIN_RELEASE:
        sound_envelope_rates(state, index, reg, value);
        break;
    default:
        sound_write(state, index + reg, value);
        break;
    }
    return true;
}

static bool advance_phase(uint8_t *state, uint32_t index, uint32_t control)
{
    if (control & VOICE_TEST) {
        sound_write(state, index + VOICE_PHASE, 0);
        sound_write(state, index + VOICE_LFSR, SOUND_LFSR_MASK);
        return false;
    }

    uint32_t previous = sound_read(state, index + VOICE_PHASE);
    uint32_t phase = (previous + sound_read(state, index + VOICE_FREQ)) & SOUND_PHASE_MASK;
    sound_write(state, index + VOICE_PHASE, phase);
    uint32_t edges = ~previous & phase;
    if (edges & NOISE_BIT) {
        uint32_t noise = sound_read(state, index + VOICE_LFSR);
        uint32_t feedback = ((noise >> 22) ^ (noise >> 17)) & 1;
        sound_write(state, index + VOICE_LFSR, ((noise << 1) | feedback) & SOUND_LFSR_MASK);
    }
    return (edges & SYNC_BIT) != 0;
}

static int32_t waveform(const uint8_t *state, uint32_t index, uint32_t control,
                        uint32_t predecessor_phase)
{
    uint32_t phase = sound_read(state, index + VOICE_PHASE);
    switch (control >> 4) {
    case TRIANGLE: {
        uint32_t fold = phase ^ ((control & VOICE_RING) ? predecessor_phase : 0);
        return (int32_t)(((phase >> 11) & 0xfff) ^ ((fold & SYNC_BIT) ? 0xfff : 0));
    }
    case SAW:
        return (int32_t)(phase >> 12);
    case PULSE:
        return (phase >> 12) >= sound_read(state, index + VOICE_PULSE_WIDTH) ? 0xfff : 0;
    case NOISE:
        return (int32_t)(sound_read(state, index + VOICE_LFSR) >> 11);
    default:
        return -1;
    }
}

static uint32_t predecessor(uint32_t voice)
{
    return (voice + CONS32_SOUND_VOICE_COUNT - 1) % CONS32_SOUND_VOICE_COUNT;
}

void sound_voice_frame(uint8_t *state, SoundMix *mix)
{
    uint32_t control[CONS32_SOUND_VOICE_COUNT];
    bool rising[CONS32_SOUND_VOICE_COUNT];
    for (uint32_t voice = 0; voice < CONS32_SOUND_VOICE_COUNT; voice++) {
        uint32_t index = sound_voice_index(voice);
        control[voice] = sound_read(state, index + VOICE_CONTROL);
        rising[voice] = advance_phase(state, index, control[voice]);
    }
    /* Hard sync sees all original rises. Ring modulation uses the resulting phases. */
    for (uint32_t voice = 0; voice < CONS32_SOUND_VOICE_COUNT; voice++) {
        if ((control[voice] & VOICE_SYNC) && rising[predecessor(voice)]) {
            sound_write(state, sound_voice_index(voice) + VOICE_PHASE, 0);
        }
    }
    for (uint32_t voice = 0; voice < CONS32_SOUND_VOICE_COUNT; voice++) {
        uint32_t index = sound_voice_index(voice);
        uint32_t previous_index = sound_voice_index(predecessor(voice));
        int32_t wave =
            waveform(state, index, control[voice], sound_read(state, previous_index + VOICE_PHASE));
        int32_t level = (int32_t)sound_envelope_step(state, index);
        if (wave < 0) {
            sound_write(state, index + VOICE_OSC, 0);
            continue;
        }
        sound_write(state, index + VOICE_OSC, (uint32_t)wave >> 4);
        int32_t shaped = sound_asr((wave - 2048) * 16 * level, 8);
        int32_t volume = (int32_t)sound_read(state, index + VOICE_VOLUME);
        sound_mix_add(mix, sound_asr(shaped * volume, 8), sound_read(state, index + VOICE_PAN),
                      sound_read(state, index + VOICE_ROUTE) != 0);
    }
}

static bool voice_valid(const uint8_t *state, uint32_t index)
{
    for (uint32_t reg = VOICE_FREQ; reg <= VOICE_OSC; reg++) {
        if (!sound_voice_value_valid(reg, sound_read(state, index + reg))) {
            return false;
        }
    }
    uint32_t noise = sound_read(state, index + VOICE_LFSR);
    return sound_read(state, index + VOICE_PHASE) <= SOUND_PHASE_MASK && noise != 0 &&
           noise <= SOUND_LFSR_MASK && sound_envelope_valid(state, index) &&
           sound_read(state, index + VOICE_RESERVED) == 0 &&
           sound_read(state, index + VOICE_RESERVED + 1) == 0;
}

uint32_t sound_voice_valid(const uint8_t *state)
{
    for (uint32_t voice = 0; voice < CONS32_SOUND_VOICE_COUNT; voice++) {
        if (!voice_valid(state, sound_voice_index(voice))) {
            return 0;
        }
    }
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
