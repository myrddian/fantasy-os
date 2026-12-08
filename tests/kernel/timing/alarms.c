/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

static uint32_t deadline, order[3], order_count;
static uint32_t blocked_target, release_edge, preempted_edge;

static void clock_checks(void)
{
    uint32_t hi = 123, lo = 456;
    uint32_t low;

    CHECK(TimeEdges64(&hi, (uint32_t *)0) == KERR_INVALID && hi == 123);
    CHECK(TimeEdges64(&hi, &hi) == KERR_INVALID && hi == 123);
    CHECK(TimeEdges64((uint32_t *)1, &lo) == KERR_INVALID && lo == 456);
    CHECK(SleepEdges(0) == 0 && SleepEdges(0x80000000u) == KERR_INVALID);
    CHECK(SleepEdges(0xffffffffu) == KERR_INVALID && SleepUntil(TimeEdges() - 1) == 0);
    __builtin_wrctx(17, 0x11223344u);
    __builtin_di();
    low = TimeEdges();
    CHECK(TimeEdges64(&hi, &lo) == 0 && (int32_t)(lo - low) >= 0);
    CHECK(__builtin_rdctx(17) == 0x11223344u && __builtin_rdctx(7) == 0);
    __builtin_ei();
}

void clock_and_alarm_edges(void)
{
    clock_checks();
    uint32_t hi, lo;
    uint32_t requested;

    CHECK(TimeEdges64(&hi, &lo) == 0);
    requested = lo + 18000u;
    RESULT[0] = requested;
    RESULT[1] = hi + (requested < lo);
    CHECK(SleepUntil(requested) == 0);
    CHECK(TimeEdges64(&hi, &lo) == 0);
    RESULT[2] = lo;
    RESULT[3] = hi;
    CHECK(hi == RESULT[1] && lo >= requested);

    /* This already-due or short relative case must also return after its requested delay. */
    RESULT[4] = TimeEdges();
    CHECK(SleepEdges(460) == 0);
    RESULT[5] = TimeEdges();
    CHECK(RESULT[5] - RESULT[4] >= 460u);
}

static void ordered_wait(uint32_t index, uint32_t at)
{
    CHECK(SleepUntil(at) == 0);
    order[order_count] = index;
    order_count++;
}

static void tied_first(void)
{
    ordered_wait(0, deadline);
}

static void tied_second(void)
{
    ordered_wait(1, deadline);
}

static void earlier(void)
{
    ordered_wait(2, deadline - 30000u);
}

static void doomed_alarm(void)
{
    CHECK(SleepEdges(20000) == 0);
    CHECK(false);
}

static void expect_order(void)
{
    int32_t first, second, early, doomed;

    CHECK((doomed = TaskSpawnFn(doomed_alarm, "doomed-alarm", TASK_SYSTEM, 1)) > 1);
    TaskYield();
    CHECK(*CONS32_TIMER_PERIOD(1) > 1);
    CHECK(TaskKill(doomed) == 0 && *CONS32_TIMER_PERIOD(1) == 0);
    CHECK((*CONS32_IRQ_PENDING & 2u) == 0);

    /* From a tick, so the tied wake lands 70,000 clocks into a slice whatever the code's layout:
     * a slice that ends as the two wake would put the first behind the second. */
    for (uint32_t ms = TimeMs(); TimeMs() == ms;) {
    }
    deadline = TimeEdges() + 230000u;
    CHECK((first = TaskSpawnFn(tied_first, "first-alarm", TASK_SYSTEM, 1)) > 1);
    CHECK((second = TaskSpawnFn(tied_second, "second-alarm", TASK_SYSTEM, 1)) > 1);
    CHECK((early = TaskSpawnFn(earlier, "early-alarm", TASK_SYSTEM, 1)) > 1);
    CHECK(TaskWait(first) == 0 && TaskWait(second) == 0 && TaskWait(early) == 0);
    RESULT[11] = order[0];
    RESULT[12] = order[1];
    RESULT[13] = order[2];
    CHECK(order_count == 3 && order[0] == 2 && order[1] == 0 && order[2] == 1);
    CHECK(*CONS32_TIMER_PERIOD(1) == 0);
}

static void high_waiter(void)
{
    CHECK(SleepUntil(blocked_target) == 0);
    preempted_edge = TimeEdges();
}

static void masking_runner(void)
{
    __builtin_di();
    while ((int32_t)(TimeEdges() - (blocked_target + 3000u)) < 0) {
    }
    CHECK(preempted_edge == 0);
    release_edge = TimeEdges();
    CHECK((*CONS32_IRQ_PENDING & 2u) != 0);
    __builtin_ei();
}

static void late_preemption(void)
{
    blocked_target = TimeEdges() + 160000u;
    int32_t high = TaskSpawnFn(high_waiter, "precise-high", TASK_INTERACTIVE, 1);
    int32_t runner = TaskSpawnFn(masking_runner, "precise-low", TASK_BACKGROUND, 1);

    CHECK(high > 1 && runner > 1 && TaskWait(high) == 0 && TaskWait(runner) == 0);
    CHECK((int32_t)(preempted_edge - release_edge) >= 0);
    CHECK((int32_t)(preempted_edge - blocked_target) >= 3000);
    RESULT[6] = blocked_target;
    RESULT[7] = release_edge;
    RESULT[8] = preempted_edge;
}

void alarm_order_and_cleanup(void)
{
    expect_order();
    late_preemption();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
