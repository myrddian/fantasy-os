/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "mod.h"

#include <stddef.h>

static uint32_t mod_pan(uint32_t channel)
{
    uint32_t side = channel % 4;
    return side == 0 || side == 3 ? 64 : 192;
}

static void mod_check(ModSong *song, Cons32DeviceStatus status)
{
    if (song->status == CONS32_DEVICE_OK) {
        song->status = status;
    }
}

static Cons32DeviceStatus write_stage(ModSong *song, uint32_t channel, const SndSamplePlay *play)
{
    if (song->output != NULL) {
        return song->output->stage(channel, play);
    }
    return play == NULL ? snd_music_stage_empty(channel) : snd_music_stage(channel, play);
}

static Cons32DeviceStatus write_start(ModSong *song, uint32_t channel, const SndSamplePlay *play)
{
    return song->output == NULL ? snd_music_start(channel, play) : song->output->start(channel, play);
}

static Cons32DeviceStatus write_stop(ModSong *song, uint32_t channel)
{
    return song->output == NULL ? snd_music_stop(channel) : song->output->stop(channel);
}

static void segment(const ModInstrument *instrument, const ModTrack *track, uint32_t channel,
                    SndSamplePlay *play)
{
    play->sample = instrument->sample;
    play->offset = 0;
    play->length = instrument->length;
    play->loop_start = instrument->loop_start;
    play->loop_length = instrument->loop_length;
    play->rate = track->rate;
    play->volume = (uint32_t)track->volume * 255 / 64;
    play->pan = mod_pan(channel);
    play->flags = 0;
}

void mod_stage_instrument(ModSong *song, uint32_t channel)
{
    ModTrack *track = &song->track[channel];
    ModInstrument *instrument = &song->instrument[track->selected];
    SndSamplePlay play;

    if (song->status != CONS32_DEVICE_OK) {
        return;
    }
    if (instrument->sample == 0) {
        mod_check(song, write_stage(song, channel, NULL));
    } else {
        segment(instrument, track, channel, &play);
        mod_check(song, write_stage(song, channel, &play));
    }
    track->playing = track->selected;
    track->playing_offset = 0;
}

static void start_note(ModSong *song, uint32_t channel, uint32_t instrument_index, uint32_t offset)
{
    ModTrack *track = &song->track[channel];
    const ModInstrument *instrument = &song->instrument[instrument_index];
    uint32_t loop = instrument->loop_length;
    uint32_t loop_start = instrument->loop_start;
    uint32_t end = loop == 0 ? instrument->length : loop_start + loop;
    SndSamplePlay play;

    if (song->status != CONS32_DEVICE_OK) {
        return;
    }
    track->tuned = false;
    if (instrument->sample == 0 || offset >= end) {
        mod_check(song, write_stop(song, channel));
        return;
    }
    segment(instrument, track, channel, &play);
    play.offset = offset;
    play.length -= offset;
    if (loop != 0 && offset > loop_start) {
        /* Latch the short tail first, with rate zero until the full loop is staged. */
        play.rate = 0;
        play.length = end - offset;
        play.loop_start = 0;
        play.loop_length = 0;
        mod_check(song, write_start(song, channel, &play));
        play.offset = loop_start;
        play.length = loop;
        play.loop_length = loop;
        if (song->status == CONS32_DEVICE_OK) {
            mod_check(song, write_stage(song, channel, &play));
        }
        mod_tune(song, channel, track->rate);
    } else {
        play.loop_start = loop == 0 ? 0 : loop_start - offset;
        mod_check(song, write_start(song, channel, &play));
        track->output_volume = play.volume;
        track->tuned = song->status == CONS32_DEVICE_OK;
    }
}

void mod_trigger(ModSong *song, uint32_t channel, uint32_t offset)
{
    ModTrack *track = &song->track[channel];

    track->trigger_offset = offset;
    track->playing = track->selected;
    track->playing_offset = offset;
    track->rate = mod_rate(track->period);
    start_note(song, channel, track->playing, offset);
}

void mod_tune(ModSong *song, uint32_t channel, uint32_t rate)
{
    ModTrack *track = &song->track[channel];

    uint32_t volume = (uint32_t)track->volume * 255 / 64;

    if (song->status == CONS32_DEVICE_OK &&
        (!track->tuned || track->rate != rate || track->output_volume != volume)) {
        uint32_t pan = mod_pan(channel);
        Cons32DeviceStatus status = song->output == NULL ? snd_music_tune(channel, rate, volume, pan) :
                                   song->output->tune(channel, rate, volume, pan);
        mod_check(song, status);
        track->rate = rate;
        track->output_volume = volume;
        track->tuned = song->status == CONS32_DEVICE_OK;
    }
}

void mod_pause_channels(ModSong *song)
{
    for (uint32_t channel = 0; channel < song->channels; channel++) {
        song->track[channel].paused = snd_backend_channel_playing(channel);
        mod_check(song, snd_music_stop(channel));
    }
}

void mod_resume_channels(ModSong *song)
{
    for (uint32_t channel = 0; channel < song->channels; channel++) {
        ModTrack *track = &song->track[channel];

        if (track->paused) {
            start_note(song, channel, track->playing, track->playing_offset);
            track->paused = false;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
