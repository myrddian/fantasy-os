/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

static const uint32_t RATE_FRAMES[] = {1,  2,  3,  5,  8,   12,  17,  24,
                                       34, 48, 68, 96, 136, 272, 692, 1384};

static uint32_t exponential_factor(uint32_t level)
{
    uint32_t factor = 1;
    for (uint32_t threshold = 128; threshold >= 8 && level <= threshold; threshold /= 2) {
        factor *= 2;
    }
    return factor;
}

static uint32_t sustain_level(const uint8_t *state, uint32_t index)
{
    return 17 * (sound_read(state, index + VOICE_SUSTAIN_RELEASE) >> 4);
}

static uint32_t envelope_period(const uint8_t *state, uint32_t index, uint32_t stage,
                                uint32_t level)
{
    uint32_t attack_decay = sound_read(state, index + VOICE_ATTACK_DECAY);
    switch (stage) {
    case ENVELOPE_ATTACK:
        return RATE_FRAMES[attack_decay >> 4];
    case ENVELOPE_DECAY:
        return RATE_FRAMES[attack_decay & 15] * exponential_factor(level);
    case ENVELOPE_RELEASE:
        return RATE_FRAMES[sound_read(state, index + VOICE_SUSTAIN_RELEASE) & 15] *
               exponential_factor(level);
    default:
        return 1;
    }
}

static void enter_stage(uint8_t *state, uint32_t index, uint32_t stage)
{
    sound_write(state, index + VOICE_STAGE, stage);
    sound_write(state, index + VOICE_COUNTER, 0);
}

void sound_envelope_gate(uint8_t *state, uint32_t index, uint32_t control)
{
    uint32_t previous = sound_read(state, index + VOICE_CONTROL);
    if ((control ^ previous) & VOICE_GATE) {
        uint32_t stage = ENVELOPE_RELEASE;
        if (control & VOICE_GATE) {
            stage = sound_read(state, index + VOICE_ENV) == 255 ? ENVELOPE_DECAY : ENVELOPE_ATTACK;
        }
        enter_stage(state, index, stage);
    }
    sound_write(state, index + VOICE_CONTROL, control);
}

void sound_envelope_rates(uint8_t *state, uint32_t index, uint32_t reg, uint32_t value)
{
    uint32_t stage = sound_read(state, index + VOICE_STAGE);
    uint32_t level = sound_read(state, index + VOICE_ENV);
    uint32_t period = envelope_period(state, index, stage, level);
    sound_write(state, index + reg, value);

    uint32_t sustain = sustain_level(state, index);
    if (stage == ENVELOPE_SUSTAIN && level > sustain) {
        enter_stage(state, index, ENVELOPE_DECAY);
    } else if (stage == ENVELOPE_DECAY && level <= sustain) {
        enter_stage(state, index, ENVELOPE_SUSTAIN);
    } else if (period != envelope_period(state, index, stage, level)) {
        sound_write(state, index + VOICE_COUNTER, 0);
    }
}

uint32_t sound_envelope_step(uint8_t *state, uint32_t index)
{
    uint32_t stage = sound_read(state, index + VOICE_STAGE);
    uint32_t level = sound_read(state, index + VOICE_ENV);
    if (stage == ENVELOPE_SUSTAIN || (stage == ENVELOPE_RELEASE && level == 0)) {
        return level;
    }
    uint32_t sustain = sustain_level(state, index);
    if (stage == ENVELOPE_DECAY && level <= sustain) {
        enter_stage(state, index, ENVELOPE_SUSTAIN);
        return level;
    }

    uint32_t counter = sound_read(state, index + VOICE_COUNTER) + 1;
    if (counter < envelope_period(state, index, stage, level)) {
        sound_write(state, index + VOICE_COUNTER, counter);
        return level;
    }
    if (stage == ENVELOPE_ATTACK) {
        level++;
        if (level == 255) {
            stage = ENVELOPE_DECAY;
        }
    } else {
        level--;
        if (stage == ENVELOPE_DECAY && level == sustain) {
            stage = ENVELOPE_SUSTAIN;
        }
    }
    sound_write(state, index + VOICE_ENV, level);
    enter_stage(state, index, stage);
    return level;
}

bool sound_envelope_valid(const uint8_t *state, uint32_t index)
{
    uint32_t stage = sound_read(state, index + VOICE_STAGE);
    uint32_t level = sound_read(state, index + VOICE_ENV);
    uint32_t counter = sound_read(state, index + VOICE_COUNTER);
    bool gate = (sound_read(state, index + VOICE_CONTROL) & VOICE_GATE) != 0;
    if (stage > ENVELOPE_SUSTAIN || level > 255 || gate != (stage != ENVELOPE_RELEASE)) {
        return false;
    }
    if ((stage == ENVELOPE_RELEASE && level == 0) || stage == ENVELOPE_SUSTAIN) {
        return counter == 0 && (stage != ENVELOPE_SUSTAIN || level <= sustain_level(state, index));
    }
    if (stage == ENVELOPE_DECAY && level <= sustain_level(state, index)) {
        /* A full attack reaches decay before it settles at maximum sustain. */
        return level == 255 && counter == 0;
    }
    return (stage != ENVELOPE_ATTACK || level < 255) &&
           counter < envelope_period(state, index, stage, level);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
