/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

#if SND_SEQ_MOD
#include "seq_backend.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>

#define MOD_SEQ_TICKS 16u
#define MOD_SEQ_FINISH 128u
#define MOD_SEQ_EDGES_PER_MS 16000u
/* Reserve two milliseconds for admission and allow four more for another tracker tick. */
#define MOD_SEQ_OPEN_LEAD (2u * MOD_SEQ_EDGES_PER_MS)
#define MOD_SEQ_PLAN_LEAD (6u * MOD_SEQ_EDGES_PER_MS)
#define MOD_SEQ_ERROR_LATE 4u
#define MOD_SEQ_WORDS (MOD_SEQ_TICKS * (4u + SEQ_SAMPLE_MAX_WRITES) + 2u)
#define SEQ_FEATURES ((const __device uint32_t *)0xf005e018u)
#define SEQ_FEATURE_TIMED_SAMPLE 4u
#define SEQ_WAIT_EDGE 0x20000005u
#define SEQ_STATE(handle) ((const __device uint32_t *)(0xf005e128u + 0x80u * ((handle) & 3u)))

typedef int32_t (*StopStatusFn)(uint32_t, SeqStatusInfo *);

typedef struct ModSequence {
    ModSong planned;
    SndTrackerClock clock;
    SndEdge next, service;
    SndModPosition position[MOD_SEQ_TICKS];
    uint32_t words[MOD_SEQ_WORDS];
    uint32_t ticks, used, written, handle;
    bool pinned, checkpoint_valid;
} ModSequence;

static ModSequence *sequence;
static StopStatusFn stop_status;
static bool enabled, record;

static void emit(uint32_t word)
{
    if (record && sequence->written++ < SEQ_SAMPLE_MAX_WRITES) {
        sequence->words[sequence->used++] = word;
    }
}

static void store(uint32_t channel, uint32_t reg, uint32_t value)
{
    emit(SEQ_SAMPLE_STORE | (channel << 25) | (reg << 22) | value);
}

static void segment(uint32_t channel, uint32_t address, const SndSamplePlay *play)
{
    store(channel, 0, address);
    store(channel, 1, play->length);
    store(channel, 2, play->loop_start);
    store(channel, 3, play->loop_length);
}

static Cons32DeviceStatus tune(uint32_t channel, uint32_t rate, uint32_t volume, uint32_t pan)
{
    store(channel, 4, rate);
    store(channel, 5, volume);
    store(channel, 6, pan);
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus stop(uint32_t channel)
{
    store(channel, 7, 0);
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus start(uint32_t channel, const SndSamplePlay *play)
{
    SndChannelSetup setup;
    Cons32DeviceStatus status = snd_prepare_channel(play, &setup);

    if (status == CONS32_DEVICE_OK) {
        stop(channel);
#if __CONS32_PROFILE__
        emit(SEQ_SAMPLE_CLEAR | (channel << 25));
#endif
        segment(channel, setup.address, play);
        tune(channel, play->rate, play->volume, play->pan);
        store(channel, 7, setup.control | CONS32_CHANNEL_PLAY);
    }
    return status;
}

static Cons32DeviceStatus stage(uint32_t channel, const SndSamplePlay *play)
{
    SndChannelSetup setup;
    const SndSamplePlay empty = {0};

    if (play == NULL) {
        segment(channel, 0, &empty);
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = snd_prepare_channel(play, &setup);
    if (status == CONS32_DEVICE_OK && setup.control != 0) {
        return CONS32_DEVICE_INVALID;
    }
    if (status == CONS32_DEVICE_OK) {
        /* Atomic staging needs neither transient RATE=0 nor a RATE restoration. */
        segment(channel, setup.address, play);
    }
    return status;
}

static const ModOutput output = {start, stage, tune, stop};

static void advance(ModSong *song, SndTrackerClock *clock, SndEdge *next)
{
    snd_tracker_advance(clock, song->tempo);
    snd_tracker_deadline(clock, next);
}

static void position(const ModSong *song, SndModPosition *out)
{
    out->order = song->order;
    out->row = song->row;
    out->tick = song->tick;
    out->speed = song->speed;
    out->bpm = song->tempo;
}

static bool prepare_tick(void)
{
    uint32_t pair = sequence->used;
    sequence->used += 4;
    sequence->written = 0;
    record = true;
    uint32_t duration = mod_tick(&sequence->planned);
    record = false;
    if (duration == 0 || sequence->planned.status != CONS32_DEVICE_OK ||
        sequence->written > SEQ_SAMPLE_MAX_WRITES) {
        sequence->used = pair;
        return false;
    }

    sequence->words[pair] = SEQ_WAIT_EDGE;
    sequence->words[pair + 1] = sequence->next.low;
    sequence->words[pair + 2] = SEQ_SAMPLE_BATCH | sequence->written;
    sequence->words[pair + 3] = 0;
    if (sequence->used & 1u) {
        sequence->words[sequence->used++] = 0;
    }
    sequence->service = sequence->next;
    advance(&sequence->planned, &sequence->clock, &sequence->next);
    position(&sequence->planned, &sequence->position[sequence->ticks++]);
    return true;
}

static bool has_lead(const SndEdge *deadline, uint32_t edges)
{
    SndEdge now;

    snd_clock_sample(&now);
    snd_edge_add_word(&now, edges);
    return snd_edge_compare(&now, deadline) < 0;
}

static bool prepare(const ModSong *song, const SndTrackerClock *clock, const SndEdge *next)
{
    sequence->planned = *song;
    sequence->planned.output = &output;
    sequence->clock = *clock;
    sequence->next = *next;
    sequence->used = 0;
    sequence->ticks = 0;
    sequence->checkpoint_valid = true;
    do {
        if (!prepare_tick()) {
            /* A rejected tick may have advanced the speculative interpreter. */
            sequence->checkpoint_valid = false;
            break;
        }
    } while (sequence->ticks < MOD_SEQ_TICKS && has_lead(next, MOD_SEQ_PLAN_LEAD));
    if (sequence->ticks == 0) {
        return false;
    }
    sequence->words[sequence->used++] = 0;
    sequence->words[sequence->used++] = 0;
    snd_edge_add_word(&sequence->service, MOD_SEQ_FINISH);
    return true;
}

static void pin_instruments(const ModSong *song, bool pin)
{
    for (uint32_t i = 1; i <= MOD_INSTRUMENTS; i++) {
        uint32_t sample = song->instrument[i].sample;
        if (sample != 0) {
            uint32_t *refs = &snd_session.pending_sample_refs[sample & 63u];
            *refs += pin ? 1u : 0xffffffffu;
        }
    }
}

static bool supported(void)
{
#if __CONS32_PROFILE__
    if (enabled && snd_seq_available()) {
        if (stop_status == NULL) {
            stop_status = (StopStatusFn)SymLookup("SeqStopStatus");
        }
        uint32_t features;
        return stop_status != NULL && __builtin_mmio_read32(SEQ_FEATURES, &features) == 0 &&
               (features & SEQ_FEATURE_TIMED_SAMPLE) != 0;
    }
#endif
    return false;
}

bool snd_mod_seq_queue(const ModSong *song, const SndTrackerClock *clock, const SndEdge *next)
{
    if (!supported()) {
        enabled = false;
        return false;
    }
    /* Keep catch-up scalar when the first timed batch is already near or overdue. */
    if (!has_lead(next, MOD_SEQ_PLAN_LEAD)) {
        return false;
    }
    if (sequence == NULL) {
        sequence = calloc(1, sizeof(*sequence));
    }
    if (sequence == NULL || !prepare(song, clock, next)) {
        enabled = false;
        return false;
    }
    /* SeqOpen copies the list and the device then fetches the first packet. */
    if (!has_lead(next, MOD_SEQ_OPEN_LEAD)) {
        return false;
    }
    uint32_t mask = (1u << song->channels) - 1u;
    const SeqConfig config = {sequence->words, sequence->used / 2, NULL, 0, 0,
                            SEQ_AUTH_SOUND | (mask << SEQ_AUTH_SAMPLE_SHIFT), 0, 0};
    sequence->handle = snd_seq_open(&config);
    if (sequence->handle == 0) {
        enabled = false;
        return false;
    }
    if (!sequence->pinned) {
        pin_instruments(song, true);
        sequence->pinned = true;
    }
    return true;
}

bool snd_mod_seq_due(SndEdge *out)
{
    if (sequence == NULL || sequence->handle == 0) {
        return false;
    }
    *out = sequence->service;
    return true;
}

uint32_t snd_mod_seq_job(void)
{
    return sequence == NULL ? 0 : sequence->handle;
}

bool snd_mod_seq_wait(const SndEdge *deadline, const SndEdge *distance)
{
#if __CONS32_PROFILE__
    if (sequence != NULL && sequence->handle != 0 &&
        snd_edge_compare(&sequence->service, deadline) == 0 &&
        snd_seq_wait_terminal(sequence->handle, distance->low / MOD_SEQ_EDGES_PER_MS + 12u)) {
        snd_clock_sample(&sequence->service);
        return true;
    }
#else
    (void)deadline;
    (void)distance;
#endif
    return false;
}

void snd_mod_seq_refresh(const SndEdge *now)
{
    if (sequence != NULL && sequence->handle != 0 &&
        (*SEQ_STATE(sequence->handle) & 0xffu) >= 9u &&
        snd_edge_compare(now, &sequence->service) < 0) {
        sequence->service = *now;
    }
}

bool snd_mod_seq_reconcile(ModSong *song, SndTrackerClock *clock, SndEdge *next)
{
    SeqStatusInfo status;

    if (sequence == NULL || sequence->handle == 0) {
        return false;
    }
    bool known = stop_status(sequence->handle, &status) == 0 && status.progress <= sequence->ticks;
    if (!known) {
        snd_seq_close(sequence->handle);
    }
    sequence->handle = 0;
    uint32_t ticks = known ? status.progress : 0;
    bool complete = ticks == sequence->ticks;
    if (complete && sequence->checkpoint_valid) {
        *song = sequence->planned;
        song->output = NULL;
        *clock = sequence->clock;
        *next = sequence->next;
        return true;
    }

    song->output = &output;
    for (uint32_t tick = 0; tick < ticks; tick++) {
        mod_tick(song);
        advance(song, clock, next);
    }
    song->output = NULL;
    if (!known) {
        song->status = CONS32_DEVICE_REFUSED;
    }
    /* Contention can delay admission past the first edge. Replay only the committed
     * prefix and let a later scalar tick submit a fresh list on the original clock. */
    enabled = complete || (known && status.error == MOD_SEQ_ERROR_LATE);
    return complete;
}

void snd_mod_seq_position(SndModPosition *out)
{
    SeqStatusInfo status;

    if (sequence == NULL || !snd_seq_status(sequence->handle, &status) ||
        status.progress == 0 || status.progress > sequence->ticks) {
        return;
    }
    const SndModPosition *position = &sequence->position[status.progress - 1];
    out->order = position->order;
    out->row = position->row;
    out->tick = position->tick;
    out->speed = position->speed;
    out->bpm = position->bpm;
}

void snd_mod_seq_rearm(void)
{
    enabled = true;
}

void snd_mod_seq_reset(void)
{
    if (sequence != NULL) {
        snd_seq_close(sequence->handle);
        if (sequence->pinned) {
            pin_instruments(snd_loaded_mod, false);
        }
        free(sequence);
        sequence = NULL;
    }
    enabled = true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
