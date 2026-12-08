/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod.h"

#include <string.h>

void mod_reset(ModSong *song, uint32_t order)
{
    memset(song->track, 0, sizeof(song->track));
    song->order = order;
    song->row = 0;
    song->tick = 0;
    song->delay = 0;
    song->delayed = false;
    song->speed = 6;
    song->tempo = 125;
    song->finished = false;
    song->status = CONS32_DEVICE_OK;
}

static void mod_pattern_loop(ModSong *song, ModTrack *track, uint32_t count)
{
    if (count == 0) {
        track->loop_row = song->row;
        return;
    }
    if (track->loop_count == 0) {
        track->loop_count = count;
    } else {
        track->loop_count--;
    }
    if (track->loop_count != 0) {
        song->loop_row = track->loop_row;
    }
}

static void mod_flow_command(ModSong *song, ModTrack *track)
{
    uint32_t hi = track->param >> 4;
    uint32_t lo = track->param & 15;

    switch (track->effect) {
    case 0xB:
        song->jump_order = track->param;
        break;
    case 0xD:
        song->break_row = hi * 10 + lo;
        if (song->break_row >= MOD_ROWS) {
            song->break_row = 0;
        }
        break;
    case 0xE:
        if (hi == 6) {
            mod_pattern_loop(song, track, lo);
        } else if (hi == 0xE) {
            song->delay = lo;
        }
        break;
    }
}

static void mod_row_tempo(ModSong *song, const uint8_t *cell)
{
    uint32_t speed = song->speed;
    uint32_t tempo = song->tempo;

    for (uint32_t channel = 0; channel < song->channels; channel++, cell += 4) {
        if ((cell[2] & 15) == 0xF) {
            uint32_t param = cell[3];

            if (param == 0) {
                song->finished = true;
                return;
            }
            if (param < 32) {
                speed = param;
            } else {
                tempo = param;
            }
        }
    }
    song->speed = speed;
    song->tempo = tempo;
}

static void mod_read_row(ModSong *song)
{
    uint32_t pattern = song->orders[song->order];
    const uint8_t *cell = song->patterns + (pattern * MOD_ROWS + song->row) * song->channels * 4;

    mod_row_tempo(song, cell);
    if (song->finished) {
        return;
    }
    song->jump_order = -1;
    song->break_row = -1;
    song->loop_row = -1;
    for (uint32_t channel = 0; channel < song->channels; channel++) {
        mod_read_cell(song, channel, cell + channel * 4);
        mod_flow_command(song, &song->track[channel]);
    }
}

static void mod_next_row(ModSong *song)
{
    if (song->jump_order < 0 && song->break_row < 0) {
        if (song->loop_row >= 0) {
            song->row = song->loop_row;
            return;
        }
        song->row++;
        if (song->row < MOD_ROWS) {
            return;
        }
    }
    song->row = song->break_row >= 0 ? song->break_row : 0;
    song->order = song->jump_order >= 0 ? song->jump_order : song->order + 1;
    if (song->order >= song->order_count) {
        song->order = 0;
    }
    for (uint32_t channel = 0; channel < song->channels; channel++) {
        song->track[channel].loop_row = 0;
        song->track[channel].loop_count = 0;
    }
}

uint32_t mod_tick(ModSong *song)
{
    if (song->finished) {
        return 0;
    }
    if (song->tick == 0 && !song->delayed) {
        mod_read_row(song);
        if (song->finished) {
            return 0;
        }
    }
    for (uint32_t channel = 0; channel < song->channels; channel++) {
        mod_effect_tick(song, channel);
    }
    song->tick++;
    if (song->tick >= song->speed) {
        song->tick = 0;
        if (song->delay != 0) {
            song->delay--;
            song->delayed = true;
        } else {
            song->delayed = false;
            mod_next_row(song);
        }
    }
    return 40000000u / song->tempo;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
