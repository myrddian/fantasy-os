/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// with: ../../../kernel/timing/alarms.c
#include "../../../kernel/timing.h"

/* Hold the clock still to test the exact half-range absolute deadline. The real timing
 * kernels also run these entry points against the advancing clock in both fetch layouts. */
static const KEdge now = {0xfffffff0u, 7};
static Task task;
static KTaskEntry entry;
static int schedules, arms, failures;

void kernel_lock(void)
{
}

void kernel_unlock(void)
{
}

Task *sched_current(void)
{
    return &task;
}

void clock_read(KEdge *edge)
{
    *edge = now;
}

void timer_arm(uint32_t deadline)
{
    if (deadline != task.alarm.lo) {
        failures++;
    }
    arms++;
}

void Schedule(void)
{
    schedules++;
}

void sched_ready(Task *ready)
{
    (void)ready;
    failures++;
}

static void check_delay(uint32_t delay, int absolute, int32_t result, int queued)
{
    int32_t actual;

    arms = 0;
    schedules = 0;
    actual = absolute ? SleepUntil(now.lo + delay) : SleepEdges(delay);
    if (actual != result || schedules != queued || arms != queued) {
        failures++;
    }
    if (queued && (task.alarm.lo != now.lo + delay ||
                   task.alarm.hi != now.hi + (task.alarm.lo < now.lo))) {
        failures++;
    }
    alarm_task_end(&task);
}

int main(void)
{
    int id;
    int absolute;

    task.entry = &entry;
    for (id = 0; id <= 1; id++) {
        entry.id = id;
        for (absolute = 0; absolute <= 1; absolute++) {
            check_delay(0, absolute, 0, 0);
            check_delay(1, absolute, 0, id);
            check_delay(16, absolute, 0, id);
            check_delay(0x7fffffffu, absolute, 0, id);
            check_delay(0x80000000u, absolute, KERR_INVALID, 0);
            check_delay(0x80000001u, absolute, absolute ? 0 : KERR_INVALID, 0);
            check_delay(0xffffffffu, absolute, absolute ? 0 : KERR_INVALID, 0);
        }
    }
    return failures == 0 ? 0x600d : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
