/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"

/* The windows of a task's end (task_end.c, kernel_window in sched.c): a kill that frees a
 * console, a pixel console's orphan surface and the task's page runs serves interrupts between
 * its steps. kernel_window_hook stands in for an interrupt in each window. It wakes the ending
 * task, as an interrupt's wake would, which must be dropped; asks for a switch, which must wait;
 * and takes and frees a page, an allocation racing the stepped frees, which must find the pool
 * consistent and only ever shrinking in use. */

#define SMALL_W 64
#define SMALL_H 64
#define RIVAL_ATTEMPTS 8

static volatile int32_t made_console;
static volatile bool settled;
static Task *ending;
static Task *killer;
static volatile bool rival_ran;
static volatile bool fixture_locked; /* handed to the operation in its first window */
static uint32_t windows;
static uint32_t last_used;
static bool window_ok;

/* Makes a console of its own and sleeps, to be killed. */
static void console_maker(void)
{
    made_console = ConCreate(0, 0);
    settled = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* Sleeps on the console it was started on, to be killed. */
static void sitter(void)
{
    settled = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* A task of the caller's priority, ready during the operation: a switch in a window would run
 * it. It then sleeps, so it opens no window of its own, until it is killed. A preemption between
 * its spawn and the operation may run it first, which no window sees. */
static void rival(void)
{
    rival_ran = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* Whether every live task is on a live console and every held task is off the queues: what the
 * windowed paths keep true between their steps. */
static bool consistent(void)
{
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        const Task *t = task_get(i);

        if (t->entry->state != TASK_FREE && t->vcon->id == 0) {
            return false;
        }
        if (t->hold != NULL && t->entry->state != TASK_HELD) {
            return false;
        }
    }
    return true;
}

static void in_window(void)
{
    uint32_t used;
    uint32_t page;

    if (sched_current() != killer) {
        return; /* a task can run once op releases its own lock */
    }
    if (fixture_locked) {
        if (kernel_lock_depth() < 2) {
            window_ok = false; /* the operation must have acquired its own lock */
            return;
        }
        fixture_locked = false;
        kernel_unlock(); /* at depth >= 2 this cannot enable interrupts or perform a switch */
    }
    used = memory_pages_used();

    windows++;
    if (ending != NULL) {
        sched_ready(ending);
        window_ok = window_ok && ending->entry->state != TASK_READY && used <= last_used;
    }
    Schedule();
    page = PagesAlloc(1);
    window_ok = window_ok && sched_current() == killer && !rival_ran && consistent();
    window_ok = window_ok && page != 0;
    if (page != 0) {
        PagesFree(page, 1);
    }
    last_used = used;
}

/* Return with the scheduler lock held so a ready rival stays ready up to the first window.
 * TaskSpawnFn may let a timer interrupt run the rival before we acquire the lock. Reap it
 * and try again before invoking the operation, which can destroy its input. */
static int32_t ready_rival(void)
{
    int32_t priority = (int32_t)sched_current()->entry->priority;
    int attempt;

    for (attempt = 0; attempt < RIVAL_ATTEMPTS; attempt++) {
        int32_t id;

        rival_ran = false;
        id = TaskSpawnFn(&rival, "rival", priority, 0);
        if (id <= 0) {
            return -1;
        }
        kernel_lock();
        if (!rival_ran) {
            return id;
        }
        kernel_unlock();
        if (TaskKill(id) != 0 || TaskWait(id) != -1) {
            return -1;
        }
    }
    return -1;
}

/* Runs op with the hook in each window and a rival of the caller's priority ready, and returns
 * whether op and every window found what they should, with at least min windows. A window wakes
 * ending, when not NULL, and checks that the pool's use only shrinks. */
bool window_fx_run(bool (*op)(void), Task *task, uint32_t min)
{
    int32_t other;
    bool ok;

    other = ready_rival();
    if (other <= 0) {
        return false;
    }
    ending = task;
    killer = sched_current();
    windows = 0;
    last_used = memory_pages_used();
    window_ok = true;
    fixture_locked = true;
    kernel_window_hook = &in_window;
    ok = op();
    kernel_window_hook = NULL;
    if (fixture_locked && kernel_lock_depth() > 0) {
        kernel_unlock(); /* op returned before it reached a window */
    }
    fixture_locked = false;
    for (uint32_t i = 0; i < TASK_CAPACITY && !rival_ran; i++) {
        TaskYield();
    }
    if (TaskKill(other) != 0 || TaskWait(other) != -1) {
        return false;
    }
    ok = ok && rival_ran;
    return ok && window_ok && windows >= min;
}

static int32_t victim;

static bool kill_victim(void)
{
    return TaskKill(victim) == 0;
}

/* Kills task id with the hook in place, as window_fx_run. */
static bool kill_in_windows(int32_t id, uint32_t min)
{
    victim = id;
    return window_fx_run(&kill_victim, task_get((uint32_t)id), min) &&
           kernel_task_table[id].state == TASK_FREE;
}

static void wait_settled(void)
{
    while (!settled) {
        TaskSleep(10);
    }
}

/* A task that made a console, killed: its console and runs go back, a window after each step. */
bool test_task_end_windows(void)
{
    uint32_t used = memory_pages_used();
    int32_t id;
    bool ok;

    settled = false;
    made_console = 0;
    id = TaskSpawnFn(&console_maker, "maker", TASK_BACKGROUND, 2);
    CHECK(id > 0);
    wait_settled();
    CHECK(made_console > VCON_SYSTEM);
    ok = kill_in_windows(id, 8);
    return ok && vcon_get(made_console) == NULL && memory_pages_used() == used;
}

/* A task that holds a freed pixel console's surface, killed: the orphan's free is one more
 * stepped free. */
bool test_task_end_orphan_window(void)
{
    uint32_t used = memory_pages_used();
    int32_t console = ConCreatePixels(SMALL_W, SMALL_H);
    int32_t id;
    uint32_t held;
    bool ok;

    CHECK(console > VCON_SYSTEM);
    settled = false;
    ConChildren(console);
    id = TaskSpawnFn(&sitter, "sitter", TASK_BACKGROUND, 1);
    ConChildren(0);
    CHECK(id > 0);
    wait_settled();
    CHECK(ConFree(console) == 0);
    held = memory_pages_used();
    ok = held > used && kill_in_windows(id, 8);
    return ok && memory_pages_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
