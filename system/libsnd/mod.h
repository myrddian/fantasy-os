/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_MOD_H
#define CONS32_SND_MOD_H

#include <stdbool.h>
#include <cons32_snd.h>

#define MOD_HEADER_BYTES 1084u
#define MOD_ORDERS 128u
#define MOD_ROWS 64u
#define MOD_CHANNELS 8u
#define MOD_INSTRUMENTS 31u

typedef struct ModInstrument {
    uint32_t file_offset;
    uint32_t length;
    uint32_t loop_start;
    uint32_t loop_length;
    uint32_t volume;
    uint32_t finetune;
    uint32_t sample;
} ModInstrument;

typedef struct ModTrack {
    uint32_t selected;
    uint32_t playing;
    int32_t period;
    int32_t target;
    int32_t volume;
    uint32_t effect;
    uint32_t param;
    uint32_t finetune;
    uint32_t sample_offset;
    uint32_t trigger_offset;
    uint32_t playing_offset;
    int32_t tone_speed;
    uint32_t vibrato_speed;
    uint32_t vibrato_depth;
    uint32_t vibrato_phase;
    uint32_t delayed_period;
    uint32_t delayed_instrument;
    uint32_t loop_row;
    uint32_t loop_count;
    uint32_t rate;
    uint32_t output_volume;
    bool tuned;
    bool paused;
} ModTrack;

typedef struct ModOutput {
    Cons32DeviceStatus (*start)(uint32_t, const SndSamplePlay *);
    Cons32DeviceStatus (*stage)(uint32_t, const SndSamplePlay *);
    Cons32DeviceStatus (*tune)(uint32_t, uint32_t, uint32_t, uint32_t);
    Cons32DeviceStatus (*stop)(uint32_t);
} ModOutput;

typedef struct ModSong {
    ModInstrument instrument[MOD_INSTRUMENTS + 1];
    ModTrack track[MOD_CHANNELS];
    uint8_t orders[MOD_ORDERS];
    uint8_t *patterns;
    const ModOutput *output;
    uint32_t pattern_bytes;
    uint32_t channels;
    uint32_t order_count;
    uint32_t order;
    uint32_t row;
    uint32_t tick;
    uint32_t speed;
    uint32_t tempo;
    uint32_t delay;
    bool delayed;
    bool finished;
    int32_t jump_order;
    int32_t break_row;
    int32_t loop_row;
    Cons32DeviceStatus status;
} ModSong;

bool mod_parse_header(ModSong *song, const uint8_t *header, uint32_t file_size);
int32_t mod_note_period(uint32_t period, uint32_t finetune);
int32_t mod_arpeggio(int32_t period, uint32_t finetune, uint32_t semitones);
uint32_t mod_rate(int32_t period);
int32_t mod_clamp_period(int32_t period);
void mod_read_cell(ModSong *song, uint32_t channel, const uint8_t *cell);
void mod_effect_tick(ModSong *song, uint32_t channel);
void mod_reset(ModSong *song, uint32_t order);
uint32_t mod_tick(ModSong *song);
void mod_trigger(ModSong *song, uint32_t channel, uint32_t offset);
void mod_stage_instrument(ModSong *song, uint32_t channel);
void mod_tune(ModSong *song, uint32_t channel, uint32_t rate);
void mod_pause_channels(ModSong *song);
void mod_resume_channels(ModSong *song);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
