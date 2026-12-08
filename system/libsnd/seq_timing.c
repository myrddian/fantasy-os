/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "effect_queue.h"
#include "seq_backend.h"

#include <cons32.h>

enum { WAIT_AT_EDGE = 0x20000005u, MOVE = 0x10000000u, END = 0 };

static bool one_voice_change(const SndEffect *effect, uint32_t index, uint32_t *address,
                             uint32_t *value)
{
    const SndEffectStep *before = &effect->steps[effect->cursor];
    const SndEffectStep *after = before + 1;
    uint32_t change = (before->frequency != after->frequency ? 1u : 0u) |
                      (before->volume != after->volume ? 2u : 0u) |
                      (before->gate != after->gate ? 4u : 0u);

    switch (change) {
    case 1:
        *address = (uint32_t)CONS32_VOICE_FREQ(index);
        *value = after->frequency;
        return true;
    case 2:
        *address = (uint32_t)CONS32_VOICE_VOLUME(index);
        *value = after->volume;
        return true;
    case 4:
        *address = (uint32_t)CONS32_VOICE_CONTROL(index);
        *value = effect->voice.control | after->gate;
        return true;
    default:
        return false;
    }
}

void snd_timed_voice_next(SndEffect *effect, uint32_t index)
{
    uint32_t address;
    uint32_t value;
    SndEdge deadline = effect->origin;
    SndEdge now;
    SndEdge distance;

    if (effect->cursor + 1 >= effect->count ||
        !one_voice_change(effect, index, &address, &value) || !snd_seq_available()) {
        return;
    }
    snd_edge_add_word(&deadline, effect->steps[effect->cursor + 1].offset);
    snd_clock_sample(&now);
    snd_edge_subtract(&deadline, &now, &distance);
    if (distance.high != 0 || distance.low == 0 || distance.low > 0x7fffffffu) {
        return;
    }

    uint32_t list[6] = {WAIT_AT_EDGE, deadline.low, MOVE | (address & 0x0fffffffu), value, END, 0};
    SeqConfig config = {list, 3, 0, 0, 0, SEQ_AUTH_SOUND | (1u << (8 + index)), 0, 0};
    effect->seq_job = snd_seq_open(&config);
}

bool snd_timed_voice_complete(SndEffect *effect)
{
    SeqStatusInfo status;
    /* After MOVE, PC is 2 even if the normal bus has yet to fetch END. */
    bool committed = snd_seq_status(effect->seq_job, &status) && status.pc >= 2;

    snd_seq_close(effect->seq_job);
    effect->seq_job = 0;
    return committed;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
