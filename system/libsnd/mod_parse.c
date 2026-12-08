/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod.h"

#include <string.h>

static uint32_t mod_word(const uint8_t *data)
{
    return ((uint32_t)data[0] << 8) | data[1];
}

static uint32_t mod_channel_count(const uint8_t *tag)
{
    if (memcmp(tag, "M.K.", 4) == 0 || memcmp(tag, "M!K!", 4) == 0 || memcmp(tag, "4CHN", 4) == 0) {
        return 4;
    }
    return memcmp(tag, "8CHN", 4) == 0 ? 8 : 0;
}

static void mod_read_instrument(ModInstrument *instrument, const uint8_t *record, uint32_t offset)
{
    instrument->file_offset = offset;
    instrument->length = 2 * mod_word(record + 22);
    instrument->finetune = record[24] & 15;
    instrument->volume = record[25] > 64 ? 64 : record[25];
    instrument->loop_start = 2 * mod_word(record + 26);
    instrument->loop_length = 2 * mod_word(record + 28);
    if (instrument->loop_start >= instrument->length) {
        instrument->loop_length = 0;
    } else if (instrument->loop_length > instrument->length - instrument->loop_start) {
        instrument->loop_length = instrument->length - instrument->loop_start;
    }
    // The device requires at least eight sample points in a loop.
    if (instrument->loop_length < 8) {
        instrument->loop_start = 0;
        instrument->loop_length = 0;
    }
}

bool mod_parse_header(ModSong *song, const uint8_t *header, uint32_t file_size)
{
    uint32_t pattern_count = 0;
    uint32_t offset;

    memset(song, 0, sizeof(*song));
    if (file_size < MOD_HEADER_BYTES) {
        return false;
    }
    song->channels = mod_channel_count(header + 1080);
    song->order_count = header[950];
    if (song->channels == 0 || song->order_count == 0 || song->order_count > MOD_ORDERS) {
        return false;
    }
    for (uint32_t index = 0; index < MOD_ORDERS; index++) {
        uint32_t pattern = header[952 + index];

        if (pattern >= MOD_ORDERS) {
            return false;
        }
        song->orders[index] = pattern;
        if (pattern >= pattern_count) {
            pattern_count = pattern + 1;
        }
    }
    song->pattern_bytes = pattern_count * MOD_ROWS * song->channels * 4;
    offset = MOD_HEADER_BYTES + song->pattern_bytes;
    for (uint32_t index = 1; index <= MOD_INSTRUMENTS; index++) {
        ModInstrument *instrument = &song->instrument[index];

        mod_read_instrument(instrument, header + 20 + 30 * (index - 1), offset);
        offset += instrument->length;
    }
    return offset <= file_size;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
