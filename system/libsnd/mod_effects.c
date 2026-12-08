/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod.h"

static int32_t mod_clamp_volume(int32_t volume)
{
    if (volume < 0) {
        return 0;
    }
    return volume > 64 ? 64 : volume;
}

static void mod_note(ModSong *song, uint32_t channel, uint32_t instrument, uint32_t period)
{
    ModTrack *track = &song->track[channel];
    bool tone = track->effect == 3 || track->effect == 5;

    if (instrument != 0) {
        if (instrument != track->selected) {
            track->trigger_offset = 0;
        }
        track->selected = instrument;
        track->finetune = song->instrument[instrument].finetune;
        track->volume = song->instrument[instrument].volume;
        if (!period || (tone && track->period != 0)) {
            mod_stage_instrument(song, channel);
        }
    }
    if (!period) {
        return;
    }
    if (tone && track->period != 0) {
        track->target = mod_note_period(period, track->finetune);
        return;
    }
    track->period = mod_note_period(period, track->finetune);
    track->target = 0;
    track->vibrato_phase = 0;
    mod_trigger(song, channel, track->effect == 9 ? track->sample_offset : 0);
}

static void mod_extended_row(ModTrack *track, uint32_t effect, uint32_t amount)
{
    switch (effect) {
    case 1:
        if (track->period != 0) {
            track->period = mod_clamp_period(track->period - (int32_t)amount);
        }
        break;
    case 2:
        if (track->period != 0) {
            track->period = mod_clamp_period(track->period + (int32_t)amount);
        }
        break;
    case 0xA:
        track->volume = mod_clamp_volume(track->volume + (int32_t)amount);
        break;
    case 0xB:
        track->volume = mod_clamp_volume(track->volume - (int32_t)amount);
        break;
    case 0xC:
        if (amount == 0) {
            track->volume = 0;
        }
        break;
    }
}

static void mod_row_command(ModTrack *track)
{
    uint32_t hi = track->param >> 4;
    uint32_t lo = track->param & 15;

    switch (track->effect) {
    case 3:
        if (track->param != 0) {
            track->tone_speed = track->param;
        }
        break;
    case 4:
        if (hi != 0) {
            track->vibrato_speed = hi;
        }
        if (lo != 0) {
            track->vibrato_depth = lo;
        }
        break;
    case 0xC:
        track->volume = mod_clamp_volume(track->param);
        break;
    case 0xE:
        mod_extended_row(track, hi, lo);
        break;
    }
}

void mod_read_cell(ModSong *song, uint32_t channel, const uint8_t *cell)
{
    ModTrack *track = &song->track[channel];
    uint32_t instrument = (cell[0] & 0xF0) | (cell[2] >> 4);
    uint32_t period = ((cell[0] & 15) << 8) | cell[1];

    if (instrument > MOD_INSTRUMENTS) {
        instrument = 0;
    }
    track->effect = cell[2] & 15;
    track->param = cell[3];
    if (track->effect == 9 && track->param != 0) {
        track->sample_offset = track->param << 8;
    }
    if (track->effect == 0xE && (track->param >> 4) == 0xD && (track->param & 15) != 0) {
        track->delayed_instrument = instrument;
        track->delayed_period = period;
    } else {
        mod_note(song, channel, instrument, period);
    }
    if (track->effect == 0xE && (track->param >> 4) == 9 && (track->param & 15) != 0 &&
        period == 0 && track->period != 0) {
        mod_trigger(song, channel, track->trigger_offset);
    }
    mod_row_command(track);
}

static void mod_tone_slide(ModTrack *track)
{
    if (track->target == 0 || track->period == 0) {
        return;
    }
    if (track->period < track->target) {
        track->period += track->tone_speed;
        if (track->period > track->target) {
            track->period = track->target;
        }
    } else if (track->period > track->target) {
        track->period -= track->tone_speed;
        if (track->period < track->target) {
            track->period = track->target;
        }
    }
}

static void mod_slide_volume(ModTrack *track)
{
    int32_t up = track->param >> 4;
    int32_t down = track->param & 15;

    track->volume = mod_clamp_volume(track->volume + (up ? up : -down));
}

static int32_t mod_vibrato(ModTrack *track)
{
    static const uint8_t sine[32] = {
        0,   24,  49,  74,  97,  120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253,
        255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97,  74,  49,  24,
    };
    uint32_t phase = track->vibrato_phase;
    int32_t delta = (sine[phase & 31] * track->vibrato_depth) >> 7;

    track->vibrato_phase = (phase + track->vibrato_speed) & 63;
    return track->period + ((phase & 32) ? -delta : delta);
}

static void mod_extended_tick(ModSong *song, ModTrack *track, uint32_t channel)
{
    uint32_t effect = track->param >> 4;
    uint32_t amount = track->param & 15;

    if (effect == 9 && amount != 0 && song->tick % amount == 0 && track->period != 0) {
        mod_trigger(song, channel, track->trigger_offset);
    }
    if (!song->delayed && song->tick == amount) {
        if (effect == 0xC) {
            track->volume = 0;
        } else if (effect == 0xD) {
            mod_note(song, channel, track->delayed_instrument, track->delayed_period);
        }
    }
}

static void mod_slide(ModTrack *track)
{
    if (track->period != 0 && track->effect == 1) {
        track->period = mod_clamp_period(track->period - (int32_t)track->param);
    } else if (track->period != 0 && track->effect == 2) {
        track->period = mod_clamp_period(track->period + (int32_t)track->param);
    } else if (track->effect == 3 || track->effect == 5) {
        mod_tone_slide(track);
    }
    if (track->effect == 5 || track->effect == 6 || track->effect == 0xA) {
        mod_slide_volume(track);
    }
}

void mod_effect_tick(ModSong *song, uint32_t channel)
{
    ModTrack *track = &song->track[channel];
    bool ongoing = song->tick != 0 || song->delayed;
    int32_t output;

    if (ongoing) {
        mod_slide(track);
    }
    if (song->tick != 0 && track->effect == 0xE) {
        mod_extended_tick(song, track, channel);
    }
    output = track->period;
    if (output != 0 && ongoing) {
        if (track->effect == 0 && track->param != 0) {
            uint32_t step = song->tick % 3;
            uint32_t semitones =
                step == 1 ? track->param >> 4 : (step == 2 ? track->param & 15 : 0);

            output = mod_arpeggio(output, track->finetune, semitones);
        } else if (track->effect == 4 || track->effect == 6) {
            output = mod_vibrato(track);
        }
    }
    mod_tune(song, channel, mod_rate(output));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
