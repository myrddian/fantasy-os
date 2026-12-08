/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../device_bridge.h"

#if __CONS32_PROFILE__
#include <cons32_snd.h>
#include <kernel.h>

#define MAX_EDGE_DELAY 0x7fffffffu
#define IDLE_CHECKPOINT_EDGES 16000u

static void park_edge(LispProcess *process, uint32_t deadline, LispProcessState state)
{
    process->wake = deadline;
    process->state = state;
    process->yield = true;
}

void lisp_device_wait_hardware(LispProcess *process)
{
    park_edge(process, TimeEdges() + IDLE_CHECKPOINT_EDGES, LISP_WAIT_EDGE);
}

/* First compare full clock words, then lift at most one low-word half range.
 * A far deadline keeps its original words in the Lisp frame for the next check. */
bool lisp_device_wait_sound(LispProcess *process, uint32_t lo, uint32_t hi)
{
    if (snd_sample_clip_ended()) {
        return false;
    }
    uint32_t now_lo;
    uint32_t now_hi;
    TimeEdges64(&now_hi, &now_lo);
    if (hi < now_hi || (hi == now_hi && lo <= now_lo)) {
        return false;
    }
    uint32_t delta = lo - now_lo;
    uint32_t high = hi - now_hi - (lo < now_lo);
    if (high != 0 || delta > MAX_EDGE_DELAY) {
        lo = now_lo + MAX_EDGE_DELAY;
    }
    park_edge(process, lo, LISP_WAIT_SOUND);
    return true;
}

/* The dispatcher calls this with an empty ready queue. A short checkpoint
 * gives the REPL input service the same opportunity when no deadline is near. */
void lisp_device_idle(LispWorld *world)
{
    if (lisp_gc_pending(world)) {
        lisp_gc_poll(world);
        return;
    }
    uint32_t delay = IDLE_CHECKPOINT_EDGES;
    uint32_t now = TimeEdges();
    for (uint32_t i = 0; i < LISP_PROCESS_LIMIT; i++) {
        const LispProcess *process = &world->execution->processes[i];
        if (process->state == LISP_WAIT_EDGE || process->state == LISP_WAIT_SOUND) {
            int32_t left = (int32_t)(process->wake - now);
            if (left <= 0) {
                return;
            }
            if ((uint32_t)left < delay) {
                delay = (uint32_t)left;
            }
        }
    }
    SleepEdges(delay);
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
