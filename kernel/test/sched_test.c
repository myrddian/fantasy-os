/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* Preemption, priorities, sleep and a switch stress test (spec/abi/kernel-v1.md#scheduling).
 * The tests run in the kernel task at system priority, so a background task runs only while the
 * test sleeps or waits. Every test kills or waits for the tasks it spawned. */

#define COUNTERS 3
#define STRESS_TASKS 10
#define STRESS_ROUNDS 300
#define STRESS_PERIOD 4000u /* edges per tick while the stress test runs */
#define CANARY 0xC0DE0000u

static volatile uint32_t counters[COUNTERS];
static volatile uint32_t spins;
static volatile uint32_t spins_before;
static volatile uint32_t spins_after;

/* Counts the slices it gets: it sees TimeMs change once each time it runs again. */
static void count_slices(volatile uint32_t *counter)
{
    uint32_t last = TimeMs();

    for (;;) {
        uint32_t now = TimeMs();

        if (now != last) {
            last = now;
            (*counter)++;
        }
    }
}

static void counter_0(void)
{
    count_slices(&counters[0]);
}

static void counter_1(void)
{
    count_slices(&counters[1]);
}

static void counter_2(void)
{
    count_slices(&counters[2]);
}

/* Three busy background tasks all make progress in 2 s, so the timer preempts them. */
bool test_sched_preemption(void)
{
    void (*const fns[COUNTERS])(void) = { &counter_0, &counter_1, &counter_2 };
    int32_t ids[COUNTERS];
    bool ok = true;
    int i;

    for (i = 0; i < COUNTERS; i++) {
        counters[i] = 0;
        ids[i] = TaskSpawnFn(fns[i], "counter", TASK_BACKGROUND, 1);
        ok = ok && ids[i] > 0;
    }
    TaskSleep(2000);
    for (i = 0; i < COUNTERS; i++) {
        ok = ok && counters[i] >= 10 && TaskKill(ids[i]) == 0;
    }
    return ok;
}

static void spin(void)
{
    for (;;) {
        spins++;
    }
}

static void system_loop(void)
{
    uint32_t start = TimeMs();

    spins_before = spins;
    while (TimeMs() - start < 50) {
    }
    spins_after = spins;
}

/* A system task that loops for 50 ms runs to its end before a ready background task gets
 * another slice. */
bool test_sched_priority(void)
{
    int32_t spinner;
    int32_t looper;
    bool ok;

    spins = 0;
    spinner = TaskSpawnFn(&spin, "spinner", TASK_BACKGROUND, 1);
    TaskSleep(50);
    looper = TaskSpawnFn(&system_loop, "looper", TASK_SYSTEM, 1);
    ok = spinner > 0 && looper > 0 && TaskWait(looper) == 0;
    ok = ok && spins_before > 0 && spins_after == spins_before;
    return TaskKill(spinner) == 0 && ok;
}

/* TaskSleep(100) returns once TimeMs has advanced by 100 and, with nothing else to run, soon
 * after. TaskSleep(0) only yields. */
bool test_sched_sleep(void)
{
    uint32_t start = TimeMs();
    uint32_t slept;
    uint32_t again;

    TaskSleep(100);
    slept = TimeMs() - start;
    again = TimeMs();
    TaskSleep(0);
    return slept >= 100 && slept <= 120 && TimeMs() - again <= 10;
}

/* Yields and one-tick sleeps in a tight loop. Each round keeps a value on the data stack across
 * the call and checks it afterwards, and the frame's canary at the end. */
static void stress(void)
{
    int32_t id = TaskId();
    uint32_t canary = CANARY | (uint32_t)id;
    uint32_t bad = 0;
    uint32_t i;

    for (i = 0; i < STRESS_ROUNDS; i++) {
        uint32_t held = (canary ^ i) + (i % 2 == 0 ? (TaskYield(), 0u) : (TaskSleep(10), 0u));

        if (held != (canary ^ i) || TaskId() != id) {
            bad++;
        }
    }
    TaskExit(bad == 0 && canary == (CANARY | (uint32_t)id) ? 0 : 1);
}

/* Ten tasks yield and sleep under a short timer period, so ticks land inside the kernel calls
 * and the switch. No context is corrupted and every task ends cleanly. */
bool test_sched_stress(void)
{
    int32_t ids[STRESS_TASKS];
    bool ok = true;
    int i;

    sched_set_period(STRESS_PERIOD);
    for (i = 0; i < STRESS_TASKS; i++) {
        ids[i] = TaskSpawnFn(&stress, "stress", i % 2 == 0 ? TASK_BACKGROUND : TASK_INTERACTIVE, 1);
        ok = ok && ids[i] > 0;
    }
    for (i = 0; i < STRESS_TASKS; i++) {
        ok = ok && TaskWait(ids[i]) == 0;
    }
    sched_set_period(TIMER_PERIOD_EDGES);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
