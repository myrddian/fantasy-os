/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* The held state (spec/abi/kernel-v6.md#the-held-state): the hold key of a lent screen stops the
 * borrower being scheduled until GraphicsResume or its end. A held task is on no ready queue and
 * no sleep list, and its entry reads TASK_HELD, which TaskInfo, ps and MCP task_list show.
 * held_state keeps the state it resumes in. A wake while it is held, which reaches sched_ready,
 * only makes that state ready, so no wake is lost. A blocked task keeps its place on any wait
 * list (a frame, the Blitter, a pipe), whose waker then finds it held. Called with the lock held,
 * never on the running task. */

void task_hold(Task *task, struct GraphicsHold *hold)
{
    uint32_t state = task->entry->state;

    if (state == TASK_READY || state == TASK_SLEEPING) {
        sched_remove(task); /* a sleeper keeps its wake tick */
    }
    task->held_state = state;
    task->hold = hold;
    task->entry->state = TASK_HELD;
}

/* Puts task back where it was: on its ready queue, on the sleep list until its wake tick, which a
 * hold longer than the sleep has passed so the next tick wakes it, or blocked. */
void task_unhold(Task *task)
{
    uint32_t state = task->held_state;

    task->hold = NULL;
    if (state == TASK_READY) {
        sched_ready(task);
    } else if (state == TASK_SLEEPING) {
        queue_sleep(task, task->wake_tick);
    } else {
        task->entry->state = state;
    }
}

/* Whether task waits to be woken: blocked, or held while blocked. */
bool task_blocked(const Task *task)
{
    uint32_t state = task->entry->state;

    return state == TASK_BLOCKED || (state == TASK_HELD && task->held_state == TASK_BLOCKED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
