/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "bass-score.h"
#include <cons32_snd.h>
#include <stdbool.h>

static uint32_t acid, sub, previous_tick;
static bool held, configured, delegated;

void rm_bass_start(void)
{
    previous_tick = 0xffffffffu;
    held = false;
    configured = false;
    delegated = false;
    rm_bass_seq_begin();
    snd_voice_reserve(6, &acid);
    snd_voice_reserve(7, &sub);
}

void rm_bass_stop(void)
{
    rm_bass_seq_close();
    if (acid) {
        snd_voice_stop(acid);
        acid = 0;
    }
    if (sub) {
        snd_voice_stop(sub);
        sub = 0;
    }
    held = false;
}

/* The tracker publishes its NEXT tick. Back up one tick to follow the audible
 * sample attacks, including row 63 crossing the order and the end-of-song jump. */
static bool heard_tick(SndModPosition *p)
{
    if (snd_mod_position(p) != CONS32_DEVICE_OK || p->state != SND_MOD_PLAYING || p->orders == 0 ||
        p->speed == 0) {
        return false;
    }
    if (p->tick != 0) {
        p->tick--;
    } else {
        p->tick = p->speed - 1;
        if (p->row == 0) {
            p->order = p->order == 0 ? p->orders - 1 : p->order - 1;
            p->row = 64;
        }
        p->row--;
    }
    return true;
}

static void release(void)
{
    if (held) {
        if (acid) {
            snd_voice_gate(acid, 0);
        }
        if (sub) {
            snd_voice_gate(sub, 0);
        }
        held = false;
    }
}

static void patch(enum RmScore score, const BassHit *hit, bool trigger)
{
    SndVoiceSpec body = {
        0, 1280 + hit->phase * 64, rm_bass_wave(score), 0x05, 0x63, 24 + hit->accent, 128, 1};
    SndVoiceSpec low = {0, 2048, SND_VOICE_TRIANGLE, 0x03, 0x92, 48 + hit->accent, 128, 0};
    snd_voice_freq_note(hit->note + 12, &body.frequency);
    snd_voice_freq_note(hit->note, &low.frequency);
    if (acid) {
        snd_voice_configure(acid, &body);
        snd_voice_gate(acid, trigger);
    }
    if (sub) {
        snd_voice_configure(sub, &low);
        snd_voice_gate(sub, trigger);
    }
    held = trigger;
}

void rm_bass_tick(enum RmScore score)
{
    SndModPosition p;
    if ((!acid && !sub) || !heard_tick(&p)) {
        return;
    }
    if (!configured) {
        const BassHit initial = {30, 0, 0, 3};
        patch(score, &initial, false);
        configured = true;
    }
    bool sequenced = acid && sub && rm_bass_seq_tick(score, &p);
    if (delegated && !sequenced) {
        /* A stopped list may have committed an attack without its release. */
        held = true;
        release();
        previous_tick = 0xffffffffu;
    }
    delegated = sequenced;
    uint32_t row = p.order * 64 + p.row;
    uint32_t stamp = row * 32 + p.tick;
    if (stamp == previous_tick) {
        return;
    }
    bool onset = (previous_tick >> 5) != row;
    previous_tick = stamp;
    BassHit hit;
    if (!rm_bass_note(score, p.order, p.row, &hit) || p.tick >= hit.length) {
        if (!sequenced) {
            release();
        }
        return;
    }
    /* Cutoff belongs to the shared filter. A voice-authorized list drives the
     * two oscillators; the player updates their filter envelope on the CPU. */
    if (acid) {
        snd_set_filter(rm_bass_cutoff(score, &hit, p.tick), score == RM_GLASS ? 5 : 9,
                       SND_FILTER_LOW);
    }
    if (onset && !sequenced) {
        release();
        patch(score, &hit, true);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
