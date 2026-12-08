/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../../kernel/seq_abi.h"
#include "bass-score.h"

#include <cons32.h>
#include <kernel.h>
#include <stddef.h>

/* One bar, two reserved oscillators. Sample batches occupy a different bus-unit
 * channel. The filter is intentionally outside both lists' authority. */
#define WAIT_EDGE 0x20000000u
#define WAIT_TIMED 0x20000005u
#define MOVE 0x10000000u
#define ARM_AHEAD 8192u
#define TICK_NUMERATOR 40000000u
#define PAIRS_PER_NOTE 14u
#define BAR_TICKS 96u

static struct {
    int32_t (*open)(const SeqConfig *);
    int32_t (*close)(uint32_t);
    int32_t (*status)(uint32_t, SeqStatusInfo *);
    uint32_t job, start, remainder, bar, rest_until;
    bool available, resting;
} seq;

static uint32_t words[2 * (16 * PAIRS_PER_NOTE + 1)], used;

static void pair(uint32_t command, uint32_t argument)
{
    words[used++] = command;
    words[used++] = argument;
}

static void move(volatile uint32_t *reg, uint32_t value)
{
    pair(MOVE | ((uint32_t)reg & 0x0fffffffu), value);
}

static void write_note(enum RmScore score, const BassHit *hit, uint32_t on, uint32_t off)
{
    uint32_t main_freq, sub_freq;
    snd_voice_freq_note(hit->note + 12, &main_freq);
    snd_voice_freq_note(hit->note, &sub_freq);
    uint32_t wave = rm_bass_wave(score);
    /* Stage the patch through idle bus grants, then time the first gate write.
     * The dry sub follows on the next MOVE and shares the same audio frame
     * except when that MOVE straddles a mixer edge. */
    pair(WAIT_EDGE, on - ARM_AHEAD);
    move(CONS32_VOICE_FREQ(6), main_freq);
    move(CONS32_VOICE_FREQ(7), sub_freq);
    move(CONS32_VOICE_PULSE_WIDTH(6), 1280 + hit->phase * 64);
    move(CONS32_VOICE_VOLUME(6), 24 + hit->accent);
    move(CONS32_VOICE_VOLUME(7), 48 + hit->accent);
    pair(WAIT_TIMED, on);
    move(CONS32_VOICE_CONTROL(6), wave | 1u);
    move(CONS32_VOICE_CONTROL(7), SND_VOICE_TRIANGLE | 1u);
    pair(WAIT_EDGE, off - ARM_AHEAD);
    pair(WAIT_TIMED, off);
    move(CONS32_VOICE_CONTROL(6), wave);
    move(CONS32_VOICE_CONTROL(7), SND_VOICE_TRIANGLE);
}

void rm_bass_seq_begin(void)
{
    seq.available = false;
    seq.resting = false;
#if __CONS32_PROFILE__
    SndEdge epoch;
    if ((*CONS32_IRQ_ENABLE & (1u << 8)) == 0 || snd_time(&epoch) != CONS32_DEVICE_OK) {
        return;
    }
    seq.open = (int32_t (*)(const SeqConfig *))SymLookup("SeqOpen");
    seq.close = (int32_t (*)(uint32_t))SymLookup("SeqClose");
    seq.status = (int32_t (*)(uint32_t, SeqStatusInfo *))SymLookup("SeqStatus");
    seq.available = seq.open != NULL && seq.close != NULL && seq.status != NULL;
    seq.start = epoch.low;
    seq.remainder = 0;
    seq.bar = 0;
#endif
}

void rm_bass_seq_close(void)
{
    if (seq.job != 0) {
        seq.close(seq.job);
        seq.job = 0;
    }
    seq.available = false;
}

static uint32_t deadline(uint32_t tick, uint32_t bpm)
{
    /* 96 ticks x 40,000,000 edges fits a word. Carry the exact fractional
     * remainder between bars and across arrangement loops, as LIBSND does. */
    return seq.start + (TICK_NUMERATOR * tick + seq.remainder + bpm - 1u) / bpm;
}

static void next_bar(uint32_t bpm, uint32_t orders)
{
    uint32_t numerator = TICK_NUMERATOR * BAR_TICKS + seq.remainder;
    seq.start += numerator / bpm;
    seq.remainder = numerator % bpm;
    seq.bar = (seq.bar + 1u) % (orders * 4u);
}

static bool queue_bar(enum RmScore score, const SndModPosition *p)
{
    SndEdge now;
    snd_time(&now);
    if (seq.resting && (int32_t)(seq.rest_until - now.low) > 0) {
        return true;
    }
    seq.resting = false;
    /* After a scheduler delay, do not issue stale attacks. */
    while ((int32_t)(deadline(BAR_TICKS, p->bpm) - now.low) <= 0) {
        next_bar(p->bpm, p->orders);
    }
    used = 0;
    for (uint32_t step = 0; step < 16; step++) {
        BassHit hit;
        if (rm_bass_note(score, seq.bar / 4u, (seq.bar % 4u) * 16u + step, &hit)) {
            uint32_t on = deadline(step * 6u, p->bpm);
            if ((int32_t)(on - now.low) > (int32_t)ARM_AHEAD) {
                write_note(score, &hit, on, deadline(step * 6u + hit.length, p->bpm));
            }
        }
    }
    if (used == 0) {
        /* Keep quiet for a rest bar. Do not run ahead through the whole breakdown. */
        seq.rest_until = deadline(BAR_TICKS, p->bpm) - 1000000u;
        seq.resting = true;
        next_bar(p->bpm, p->orders);
        return true;
    }
    pair(0, 0);
    SeqConfig config = {words, used / 2u, NULL, 0, 0, SEQ_AUTH_SOUND | (0xc0u << 8), 0, 0};
    int32_t job = seq.open(&config);
    if (job <= 0) {
        return false;
    }
    seq.job = (uint32_t)job;
    next_bar(p->bpm, p->orders);
    return true;
}

bool rm_bass_seq_tick(enum RmScore score, const SndModPosition *p)
{
    if (!seq.available || p->speed != 6 || p->bpm < 32 || p->bpm > 255) {
        return false;
    }
    if (seq.job != 0) {
        SeqStatusInfo status;
        if (seq.status(seq.job, &status) != 0 || status.error || status.state == 10) {
            rm_bass_seq_close();
            return false;
        }
        if (status.state != 9) {
            return true;
        }
        seq.close(seq.job);
        seq.job = 0;
    }
    seq.available = queue_bar(score, p);
    return seq.available;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
