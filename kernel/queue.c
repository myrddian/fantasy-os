/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* The scheduler's lists (spec/abi/kernel-v1.md#scheduling): one FIFO ready queue per priority
 * and the sleep list, sorted by wake tick. The idle task is never on them. Every operation runs
 * with interrupts off. The interrupt handler's tick wakes sleepers onto the ready queues, so their
 * heads are __shared (docs/adr/0035-value-model.md#the-audit), and so is each link a walk reads. */

static Task *__shared ready_head[TASK_PRIORITIES];
static Task *__shared ready_tail[TASK_PRIORITIES];
static Task *__shared sleepers;

void sched_ready(Task *task)
{
    uint32_t level = task->entry->priority;

    if (task->ending) {
        return; /* a wake that comes in a window of its end (task.c) */
    }
    if (task->hold != NULL) {
        task->held_state = TASK_READY; /* task_hold.c: it runs once it is no longer held */
        return;
    }
    task->entry->state = TASK_READY;
    task->next = NULL;
    if (ready_tail[level] == NULL) {
        ready_head[level] = task;
    } else {
        ready_tail[level]->next = task;
    }
    ready_tail[level] = task;
}

/* Unlinks task from list, and returns the task before it, or NULL when it was first or absent. */
static Task *unlink(Task *__shared *list, Task *task)
{
    Task *before = NULL;
    Task *at = *list;

    while (at != NULL && at != task) {
        before = at;
        at = at->next;
    }
    if (at == NULL) {
        return NULL;
    }
    if (before == NULL) {
        *list = task->next;
    } else {
        before->next = task->next;
    }
    task->next = NULL;
    return before;
}

/* Takes task off its ready queue or the sleep list, whichever holds it. */
void sched_remove(Task *task)
{
    uint32_t level = task->entry->priority;

    if (task->entry->state == TASK_READY) {
        Task *before = unlink(&ready_head[level], task);

        if (ready_tail[level] == task) {
            ready_tail[level] = before;
        }
    } else if (task->entry->state == TASK_SLEEPING) {
        unlink(&sleepers, task);
    }
}

/* The first task of the highest non-empty ready queue, left in place, or NULL. */
Task *queue_first(void)
{
    uint32_t level;

    for (level = 0; level < TASK_PRIORITIES; level++) {
        if (ready_head[level] != NULL) {
            return ready_head[level];
        }
    }
    return NULL;
}

/* Takes the first task of the highest non-empty ready queue, or returns NULL. */
Task *queue_take(void)
{
    Task *task = queue_first();

    if (task != NULL) {
        uint32_t level = task->entry->priority;

        ready_head[level] = task->next;
        if (ready_head[level] == NULL) {
            ready_tail[level] = NULL;
        }
        task->next = NULL;
    }
    return task;
}

/* Puts task on the sleep list until wake_tick, after every sleeper due at or before it. */
void queue_sleep(Task *task, uint32_t wake_tick)
{
    Task *__shared *link = &sleepers;

    task->wake_tick = wake_tick;
    task->entry->state = TASK_SLEEPING;
    while (*link != NULL && (int32_t)((*link)->wake_tick - wake_tick) <= 0) {
        link = &(*link)->next;
    }
    task->next = *link;
    *link = task;
}

/* Makes every sleeper whose wake tick has come by ticks ready. */
void queue_wake(uint32_t ticks)
{
    while (sleepers != NULL && (int32_t)(ticks - sleepers->wake_tick) >= 0) {
        Task *task = sleepers;

        sleepers = task->next;
        sched_ready(task);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
