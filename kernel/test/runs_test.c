/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* PagesTake and PagesGive (spec/abi/kernel-v2.md#page-runs): a task's own runs of pool pages, at
 * most 64 with its heap's, each freed when the task ends. The workers report through their exit
 * codes and the statics below. */

#define RUN_LIMIT 64u
#define HELD_RUNS 10u

static volatile uint32_t foreign_base;
static volatile uint32_t held;

static void sleep_forever(void)
{
    for (;;) {
        TaskSleep(1000);
    }
}

/* Takes 1-page runs until PagesTake gives 0, one more than the limit at most, gives them all back
 * and exits with their count. */
static void count_runs(void)
{
    uint32_t bases[RUN_LIMIT + 1u];
    uint32_t count = 0;
    uint32_t i;
    uint32_t base;

    while (count <= RUN_LIMIT && (base = PagesTake(1)) != 0) {
        bases[count++] = base;
    }
    for (i = 0; i < count; i++) {
        PagesGive(bases[i]);
    }
    TaskExit((int32_t)count);
}

static void give_foreign(void)
{
    PagesGive(foreign_base);
    TaskExit(0);
}

static void give_own_heap(void)
{
    PagesGive(sched_current()->heap_base);
    TaskExit(0);
}

static void give_twice(void)
{
    uint32_t base = PagesTake(2);

    PagesGive(base);
    PagesGive(base);
    TaskExit(0);
}

static void hold_runs(void)
{
    uint32_t i;

    for (i = 0; i < HELD_RUNS; i++) {
        if (PagesTake(i + 1u) == 0) {
            TaskExit(1);
        }
    }
    held = HELD_RUNS;
    sleep_forever();
}

/* More pages than the largest free run: PagesTake gives 0, and the task lives on to exit 0. */
static void take_too_many(void)
{
    if (PagesTake(pool_largest_run() + 1u) != 0) {
        TaskExit(1);
    }
    TaskExit(0);
}

/* PagesTake(0) gives 0 and a run comes from the high end, as heaps do. */
bool test_pages_take(void)
{
    uint32_t used = memory_pages_used();
    uint32_t high;
    uint32_t base;

    CHECK(PagesTake(0) == 0 && memory_pages_used() == used);
    CHECK(TaskWait(TaskSpawnFn(&take_too_many, "toomany", TASK_SYSTEM, 1)) == 0);
    CHECK(memory_pages_used() == used);
    kernel_lock();
    high = pool_take_high(3);
    PagesFree(high, 3);
    kernel_unlock();
    base = PagesTake(3);
    CHECK(base == high && memory_pages_used() == used + 3u);
    PagesGive(base);
    CHECK(memory_pages_used() == used);
    return true;
}

/* A task with no heap takes 64 runs and the 65th gives 0. A task's heap run counts, so a task with
 * a heap takes 63. */
bool test_pages_run_limit(void)
{
    uint32_t used = memory_pages_used();

    CHECK(TaskWait(task_spawn(&count_runs, "count", TASK_SYSTEM, 0)) == (int32_t)RUN_LIMIT);
    CHECK(TaskWait(TaskSpawnFn(&count_runs, "count", TASK_SYSTEM, 1)) == (int32_t)RUN_LIMIT - 1);
    CHECK(memory_pages_used() == used);
    return true;
}

/* A base that is not one of the caller's PagesTake runs ends it with -11: another task's run, its
 * own heap's run, a run already given back, 0, and GIVEARGS's argument run. The other task's run
 * stays taken. */
bool test_pages_give_bad(void)
{
    uint32_t used = memory_pages_used();

    foreign_base = PagesTake(1);
    CHECK(foreign_base != 0);
    CHECK(TaskWait(TaskSpawnFn(&give_foreign, "foreign", TASK_SYSTEM, 1)) == KERR_BAD_RUN);
    CHECK(memory_pages_used() == used + 1u);
    PagesGive(foreign_base);
    CHECK(TaskWait(TaskSpawnFn(&give_own_heap, "ownheap", TASK_SYSTEM, 1)) == KERR_BAD_RUN);
    CHECK(TaskWait(TaskSpawnFn(&give_twice, "twice", TASK_SYSTEM, 1)) == KERR_BAD_RUN);
    CHECK(TaskWait(TaskRun("/BIN/TST/GIVEARGS", TASK_INTERACTIVE)) == KERR_BAD_RUN);
    foreign_base = 0;
    CHECK(TaskWait(TaskSpawnFn(&give_foreign, "zero", TASK_SYSTEM, 1)) == KERR_BAD_RUN);
    CHECK(memory_pages_used() == used);
    return true;
}

/* A task killed while it holds 10 runs and its heap returns every page. */
bool test_pages_kill(void)
{
    uint32_t used = memory_pages_used();
    int32_t id;

    held = 0;
    id = TaskSpawnFn(&hold_runs, "holder", TASK_BACKGROUND, 2);
    CHECK(id > 0);
    while (held != HELD_RUNS) {
        TaskSleep(MS_PER_TICK);
    }
    CHECK(memory_pages_used() == used + 2u + HELD_RUNS * (HELD_RUNS + 1u) / 2u);
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    CHECK(memory_pages_used() == used);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
