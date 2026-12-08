/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

#include <stdlib.h>

uint32_t snd_mod_state;

static SndTrackerClock tracker;
static SndEdge paused_at;
static SndEdge next_tick;

void snd_mod_free(ModSong *song)
{
    if (song != NULL) {
        for (uint32_t index = 1; index <= MOD_INSTRUMENTS; index++) {
            if (song->instrument[index].sample != 0) {
                snd_sample_free(song->instrument[index].sample);
            }
        }
        free(song->patterns);
        free(song);
    }
}

void snd_mod_clear(void)
{
    snd_mod_free(snd_loaded_mod);
    snd_loaded_mod = NULL;
    snd_mod_state = 0;
}

static Cons32DeviceStatus own_song(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    return snd_loaded_mod == NULL ? CONS32_DEVICE_INVALID : CONS32_DEVICE_OK;
}

#if SND_SEQ_MOD
void snd_mod_quiesce(void)
{
    if (snd_loaded_mod != NULL) {
        snd_mod_seq_reconcile(snd_loaded_mod, &tracker, &next_tick);
    }
}
#endif

Cons32DeviceStatus snd_mod_play(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_loading() || snd_mod_state == SND_MOD_PLAYING || snd_mod_state == SND_MOD_PAUSED ||
        snd_session.music_count != 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (snd_loaded_mod == NULL) {
        return CONS32_DEVICE_INVALID;
    }
    status = snd_music_reserve(snd_loaded_mod->channels);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
#if SND_SEQ_MOD
    snd_mod_seq_reset();
#endif
    mod_reset(snd_loaded_mod, 0);
    snd_clock_sample(&next_tick);
    snd_tracker_start(&tracker, &next_tick);
    snd_mod_state = SND_MOD_PLAYING;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_mod_pause(void)
{
    Cons32DeviceStatus status = own_song();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_state != SND_MOD_PLAYING) {
        return CONS32_DEVICE_INVALID;
    }

#if SND_SEQ_MOD
    snd_mod_quiesce();
#endif
    snd_clock_sample(&paused_at);
    if (snd_edge_compare(&paused_at, &next_tick) > 0) {
        paused_at = next_tick;
    }
    mod_pause_channels(snd_loaded_mod);
    snd_mod_state = SND_MOD_PAUSED;
    return snd_loaded_mod->status;
}

Cons32DeviceStatus snd_mod_resume(void)
{
    Cons32DeviceStatus status = own_song();
    SndEdge now;
    SndEdge shift;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_state != SND_MOD_PAUSED) {
        return CONS32_DEVICE_INVALID;
    }
    snd_clock_sample(&now);
    snd_edge_subtract(&now, &paused_at, &shift);
    snd_edge_add(&tracker.origin, &shift, &tracker.origin);
    snd_edge_add(&next_tick, &shift, &next_tick);
    mod_resume_channels(snd_loaded_mod);
#if SND_SEQ_MOD
    snd_mod_seq_rearm();
#endif
    snd_mod_state = SND_MOD_PLAYING;
    return snd_loaded_mod->status;
}

Cons32DeviceStatus snd_mod_stop(void)
{
    Cons32DeviceStatus status = own_song();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_state != SND_MOD_STOPPED) {
        status = snd_music_release();
        if (status == CONS32_DEVICE_OK) {
            snd_mod_state = SND_MOD_STOPPED;
#if SND_SEQ_MOD
            snd_mod_seq_reset();
#endif
        }
    }
    return status;
}

Cons32DeviceStatus snd_mod_unload(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_mod_loading() || snd_mod_state == SND_MOD_PLAYING || snd_mod_state == SND_MOD_PAUSED) {
        return CONS32_DEVICE_BUSY;
    }
    snd_mod_clear();
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_mod_jump(uint32_t order)
{
    Cons32DeviceStatus status = own_song();
    uint32_t speed;
    uint32_t tempo;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (order >= snd_loaded_mod->order_count || snd_mod_state == SND_MOD_STOPPED) {
        return CONS32_DEVICE_INVALID;
    }

#if SND_SEQ_MOD
    snd_mod_quiesce();
#endif
    for (uint32_t channel = 0; channel < snd_loaded_mod->channels; channel++) {
        status = snd_music_stop(channel);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    speed = snd_loaded_mod->speed;
    tempo = snd_loaded_mod->tempo;
    mod_reset(snd_loaded_mod, order);
    snd_loaded_mod->speed = speed;
    snd_loaded_mod->tempo = tempo;
#if SND_SEQ_MOD
    snd_mod_seq_rearm();
#endif
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_mod_position(SndModPosition *out)
{
    Cons32DeviceStatus status = own_song();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    out->order = snd_loaded_mod->order;
    out->row = snd_loaded_mod->row;
    out->tick = snd_loaded_mod->tick;
    out->speed = snd_loaded_mod->speed;
    out->bpm = snd_loaded_mod->tempo;
    out->state = snd_mod_state;
    out->channels = snd_loaded_mod->channels;
    out->orders = snd_loaded_mod->order_count;
#if SND_SEQ_MOD
    snd_mod_seq_position(out);
#endif
    return CONS32_DEVICE_OK;
}

bool snd_mod_due(SndEdge *out)
{
    if (snd_mod_state != SND_MOD_PLAYING) {
        return false;
    }
#if SND_SEQ_MOD
    if (snd_mod_seq_due(out)) {
        return true;
    }
#endif
    *out = next_tick;
    return true;
}

#if SND_SEQ_MOD
static bool peer_service_due(void)
{
    SndEdge other;

    return (snd_effect_due(&other) >= 0 && snd_edge_compare(&other, &next_tick) <= 0) ||
           (snd_clip_due(&other) && snd_edge_compare(&other, &next_tick) <= 0);
}
#endif

Cons32DeviceStatus snd_mod_service(void)
{
#if SND_SEQ_MOD
    SndEdge active;
    if (snd_mod_seq_due(&active)) {
        bool complete = snd_mod_seq_reconcile(snd_loaded_mod, &tracker, &next_tick);
        Cons32DeviceStatus status = snd_loaded_mod->status;
        if (status != CONS32_DEVICE_OK) {
            snd_mod_stop();
            return status;
        }
        if (complete) {
            snd_mod_seq_queue(snd_loaded_mod, &tracker, &next_tick);
        }
        return CONS32_DEVICE_OK;
    }
    bool prepare = !peer_service_due();
#endif
    uint32_t duration = mod_tick(snd_loaded_mod);
    Cons32DeviceStatus status = snd_loaded_mod->status;

    if (status != CONS32_DEVICE_OK || duration == 0) {
        Cons32DeviceStatus stop = snd_mod_stop();
        return status == CONS32_DEVICE_OK ? stop : status;
    }
    snd_tracker_advance(&tracker, snd_loaded_mod->tempo);
    snd_tracker_deadline(&tracker, &next_tick);
#if SND_SEQ_MOD
    if (prepare) {
        snd_mod_seq_queue(snd_loaded_mod, &tracker, &next_tick);
    }
#endif
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
