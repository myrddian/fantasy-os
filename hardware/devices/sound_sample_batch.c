/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

enum { BATCH_SEGMENT_WORDS = 4, BATCH_CONTROL = 7, BATCH_PLAY = 1 };

static uint32_t batch_lane(uint32_t word)
{
    return (word >> 25) & 7;
}

static uint32_t batch_register(uint32_t word)
{
    return (word >> 22) & 7;
}

static uint32_t batch_value(uint32_t word)
{
    return word & 0x003fffffu;
}

bool sound_channel_batch_word_valid(uint32_t word, uint32_t lanes)
{
    if (!(lanes & (1u << batch_lane(word)))) {
        return false;
    }
    switch (word >> 28) {
    case 10: return sound_channel_word_valid(batch_register(word), batch_value(word));
    case 11: return !(word & 0x01ffffffu);
    default: return false;
    }
}

bool sound_channel_batch(uint8_t *state, const uint32_t *words, uint32_t count, uint32_t *invalid)
{
    uint32_t staged[CONS32_SOUND_CHANNEL_COUNT][BATCH_SEGMENT_WORDS];
    uint32_t lanes = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t word = words[i];
        uint32_t lane = batch_lane(word);
        uint32_t reg = batch_register(word);
        uint32_t value = batch_value(word);
        if ((word >> 28) == 11) {
            continue;
        }
        if (!(lanes & (1u << lane))) {
            for (uint32_t field = 0; field < BATCH_SEGMENT_WORDS; field++) {
                staged[lane][field] = sound_channel_read(state, lane, field);
            }
            lanes |= 1u << lane;
        }
        if (reg < BATCH_SEGMENT_WORDS) {
            staged[lane][reg] = value;
        } else if (reg == BATCH_CONTROL && (value & BATCH_PLAY) &&
                   !sound_channel_segment_valid(staged[lane], value)) {
            *invalid = i;
            return false;
        }
    }
    /* Only PLAY can fail a statically validated operation. Its staged inputs were
     * checked in order above, before any channel or sticky status can change. */
    for (uint32_t i = 0; i < count; i++) {
        uint32_t word = words[i];
        uint32_t lane = batch_lane(word);
        if ((word >> 28) == 11) {
            uint32_t status = sound_read(state, SOUND_STATUS);
            sound_write(state, SOUND_STATUS, status & ~(1u << lane));
        } else {
            sound_channel_write(state, lane, batch_register(word), batch_value(word));
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
