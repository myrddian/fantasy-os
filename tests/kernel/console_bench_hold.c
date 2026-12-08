/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

/* The lending phases of the console benchmark (kernel-v6.md#lending-the-screen). The host records
 * each phase's clocks and its longest span with interrupts off; nothing is checked.
 *
 * - 14: GraphicsLend(1), which makes the HOLD task.
 * - 12: the hold key, pushed through the input routing as the input interrupt does, which only
 *   readies HOLD.
 * - 13: the save HOLD then makes of a borrower in direct mode, one page, a step at a time.
 * - 15: GraphicsResume of that borrower.
 * - 16 and 17: the same save and resume for a borrower that is a program of GROUP_TASKS threads,
 *   as a game with a music thread and workers is, so the hold walks the task table for them.
 * - 18: TaskKill of that borrower while it is held again, whose end drops the hold in one go.
 * - 19: TaskKill of one of its threads afterwards, a task end with no hold, to compare.
 *
 * The bench kernel loads no programs, and each of its tasks owns itself, so phase 13's borrower
 * is already a program apart from the lender's and its hold walks the whole table. For phase 16
 * the bench makes the borrower's threads by hand: it starts tasks and names the borrower their
 * owner, which is all the loader does for a thread that the hold looks at. */

#define GROUP_TASKS 8u /* the borrower and its threads */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F12 69u

typedef int32_t (*AcquireFn)(void);
typedef int32_t (*LendFn)(int32_t on);
typedef int32_t (*ResumeFn)(int32_t task);

static AcquireFn acquire_fn;
static volatile uint32_t spun;

static void spinning_borrower(void)
{
    if (acquire_fn() != 0) {
        return;
    }
    for (;;) {
        spun++;
    }
}

/* A thread of the borrower's program: every other one sleeps, and the rest are ready. */
static void spinner(void)
{
    for (;;) {
    }
}

static void sleeper(void)
{
    for (;;) {
        TaskSleep(10);
    }
}

static int32_t start_borrower(void)
{
    int32_t id;

    spun = 0;
    id = TaskSpawnFn(&spinning_borrower, "borrower", TASK_BACKGROUND, 1);
    while (spun == 0) {
        TaskSleep(10);
    }
    return id;
}

static void start_threads(int32_t borrower, int32_t *threads)
{
    for (uint32_t i = 0; i + 1u < GROUP_TASKS; i++) {
        threads[i] = TaskSpawnFn(i % 2u == 0 ? &sleeper : &spinner, "thread", TASK_BACKGROUND, 1);
        kernel_lock();
        task_get((uint32_t)threads[i])->owner = task_get((uint32_t)borrower);
        kernel_unlock();
    }
}

/* Ctrl+Alt+F12 in key_phase, then the save in save_phase until the lender owns the screen. */
static void hold(uint32_t key_phase, uint32_t save_phase)
{
    bench_phase(key_phase);
    kernel_lock();
    input_queue_put(KEY_PRESS | KEY_LCTRL);
    input_queue_put(KEY_PRESS | KEY_LALT);
    input_queue_put(KEY_PRESS | KEY_F12);
    input_queue_put(KEY_RELEASE | KEY_F12);
    input_queue_put(KEY_RELEASE | KEY_LALT);
    input_queue_put(KEY_RELEASE | KEY_LCTRL);
    kernel_unlock();
    bench_phase(save_phase);
    while (acquire_fn() != 0) {
        TaskSleep(10); /* -6 until HOLD gives the screen back */
    }
    bench_phase(0);
}

static void resume(ResumeFn resume_fn, int32_t borrower, uint32_t resume_phase)
{
    bench_phase(resume_phase);
    resume_fn(borrower);
    bench_phase(0);
}

static void end(int32_t task)
{
    TaskKill(task);
    TaskWait(task);
}

void bench_hold(void)
{
    LendFn lend_fn = (LendFn)bench_export("GraphicsLend");
    ResumeFn resume_fn = (ResumeFn)bench_export("GraphicsResume");
    int32_t threads[GROUP_TASKS];
    int32_t borrower;

    acquire_fn = (AcquireFn)bench_export("GraphicsAcquire");
    acquire_fn();
    bench_phase(14);
    lend_fn(1);
    bench_phase(0);

    borrower = start_borrower();
    hold(12, 13);
    resume(resume_fn, borrower, 15);
    end(borrower);

    borrower = start_borrower();
    start_threads(borrower, threads);
    hold(0, 16);
    resume(resume_fn, borrower, 17);
    hold(0, 0);
    bench_phase(18);
    TaskKill(borrower);
    bench_phase(0);
    TaskWait(borrower);
    bench_phase(19);
    TaskKill(threads[0]);
    bench_phase(0);
    TaskWait(threads[0]);
    for (uint32_t i = 1; i + 1u < GROUP_TASKS; i++) {
        end(threads[i]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
