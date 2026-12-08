/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../timing.h"

/* The head controls Timer 1. A blocked task belongs to exactly one wait queue,
 * so its scheduler link is also its alarm link. Hold the scheduler lock throughout. Timer 1's
 * handler takes alarms off, so the list's links are __shared (docs/adr/0035-value-model.md). */
static Task *__shared alarms;

/* Open deadlines lie less than half of the full counter range apart, including
 * when the high word wraps. The low words use ordinary order within an epoch. */
static bool before(const KEdge *a, const KEdge *b)
{
    if (a->hi != b->hi) {
        return (int32_t)(a->hi - b->hi) < 0;
    }
    return a->lo < b->lo;
}

static void refresh_alarm(void)
{
    KEdge now;

    *CONS32_TIMER_PERIOD(1) = 0;
    *CONS32_IRQ_ACK = IRQ_TIMER_1;
    if (alarms == NULL) {
        return;
    }

    clock_read(&now);
    while (alarms != NULL && !before(&now, &alarms->alarm)) {
        Task *task = alarms;

        alarms = task->next;
        sched_ready(task);
    }
    if (alarms != NULL) {
        timer_arm(alarms->alarm.lo);
    }
}

static void queue_alarm(Task *task, const KEdge *now, uint32_t delay)
{
    Task *__shared *at = &alarms;

    task->alarm.lo = now->lo + delay;
    task->alarm.hi = now->hi + (task->alarm.lo < now->lo);
    while (*at != NULL && !before(&task->alarm, &(*at)->alarm)) {
        at = &(*at)->next;
    }
    task->next = *at;
    *at = task;
    task->entry->state = TASK_BLOCKED;

    if (at == &alarms) {
        refresh_alarm();
    }
}

static int32_t sleep(uint32_t value, bool absolute)
{
    Task *task;
    KEdge now;
    uint32_t delay;
    const uint32_t half = 0x80000000u;
    int32_t result = 0;

    kernel_lock();
    task = sched_current();
    clock_read(&now);
    delay = absolute ? value - now.lo : value;
    /* Unsigned subtraction maps delays 1..half-1 to 0..half-2, including across clock wrap. */
    if (delay - 1u < half - 1u) {
        if (task->entry->id != 0) {
            queue_alarm(task, &now, delay);
            Schedule();
        }
    } else if (delay == half || (!absolute && delay != 0)) {
        result = KERR_INVALID;
    }
    kernel_unlock();
    return result;
}

int32_t SleepEdges(uint32_t edges)
{
    return edges == 0 ? 0 : sleep(edges, false);
}

int32_t SleepUntil(uint32_t deadline)
{
    return sleep(deadline, true);
}

void alarm_interrupt(void)
{
    refresh_alarm();
}

void alarm_task_end(Task *task)
{
    Task *__shared *at = &alarms;

    while (*at != NULL && *at != task) {
        at = &(*at)->next;
    }
    if (*at == task) {
        *at = task->next;
        task->next = NULL;
        if (at == &alarms) {
            refresh_alarm();
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
