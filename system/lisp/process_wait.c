/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "device_bridge.h"

#include <kernel.h>
#if __CONS32_PROFILE__ && defined(LISP_DEVICE_BRIDGE)
#include <cons32_snd.h>
#endif

/* The clocks one scan reads: each at most once, and only when a process waits on it. */
typedef struct WakeClock {
    bool has_ms, has_edge;
    uint32_t ms, edge;
} WakeClock;

/* Whether a waiting process may run again. */
static bool due(LispWorld *world, const LispProcess *process, WakeClock *clock)
{
    switch (process->state) {
    case LISP_WAIT_TIME:
        if (!clock->has_ms) {
            clock->ms = TimeMs();
            clock->has_ms = true;
        }
        return (int32_t)(clock->ms - process->wake) >= 0;
    case LISP_WAIT_JOIN: {
        const LispProcess *worker = lisp_find_process(world, process->join_id);
        return worker != NULL && worker->state == LISP_DONE;
    }
    case LISP_WAIT_EVENT:
        return EventAvail();
    case LISP_WAIT_CONSOLE:
        return KeyAvail();
#if __CONS32_PROFILE__ && defined(LISP_DEVICE_BRIDGE)
    case LISP_WAIT_SOUND:
    case LISP_WAIT_EDGE:
        if (process->state == LISP_WAIT_SOUND && snd_sample_clip_ended()) {
            return true;
        }
        if (!clock->has_edge) {
            clock->edge = TimeEdges();
            clock->has_edge = true;
        }
        return (int32_t)(clock->edge - process->wake) >= 0;
#endif
    default:
        return false;
    }
}

static bool waiting(LispProcessState state)
{
    return state != LISP_FREE && state != LISP_READY && state != LISP_RUNNING && state != LISP_DONE;
}

/* Requeues every waiting process that is due. Processes only start waiting inside a quantum,
 * which sets execution->waiting, so the scan is skipped while no process waits. */
void lisp_wake_waiters(LispWorld *world)
{
    LispExecution *execution = world->execution;
    if (!execution->waiting) {
        return;
    }
    WakeClock clock = {false, false, 0, 0};
    bool still_waiting = false;
    for (uint32_t i = 0; i < LISP_PROCESS_LIMIT; i++) {
        LispProcess *process = &execution->processes[i];
        if (!waiting(process->state)) {
            continue;
        }
        if (due(world, process, &clock)) {
            process->state = LISP_READY;
            lisp_enqueue(execution, i);
        } else {
            still_waiting = true;
        }
    }
    execution->waiting = still_waiting;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
