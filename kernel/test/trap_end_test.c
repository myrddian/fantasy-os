/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"

/* A trapped task's end (spec/abi/kernel-v6.md#interrupt-windows, final review M1, M3 and M4): the
 * end restarts the task with interrupts on, a fault in its TRAP line cannot loop, and the end of
 * HOLD, which only a trap can bring, leaves no hold that nobody serves. */

#define SPIN_LIMIT 2000000u /* loop turns, far more than a tick's 160,000 clocks */

static volatile uint32_t line_traps, ticked;

/* Faults each time the TRAP line is about to be printed, as a corrupt console would. */
static void faulting_line(void)
{
    line_traps++;
    if (line_traps < 4) {
        ((void (*)(void))0)();
    }
}

static void trapper(void)
{
    ((void (*)(void))0)();
}

/* M3: a fault in the TRAP line restarts the task's end once more, without the line, and the task
 * ends with -1 instead of trapping again and again. */
bool test_trap_line_trap(void)
{
    int32_t id;
    bool ok;

    line_traps = 0;
    trap_line_hook = &faulting_line;
    id = TaskSpawnFn(&trapper, "trapper", TASK_INTERACTIVE, 1);
    ok = id > 0 && TaskWait(id) == -1;
    trap_line_hook = NULL;
    return ok && line_traps == 1;
}

/* Spins, taking no lock, until a tick has come: only with interrupts on can one. */
static void waits_for_tick(void)
{
    uint32_t ticks = TimeMs();

    trap_line_hook = NULL;
    for (uint32_t i = 0; i < SPIN_LIMIT && TimeMs() == ticks; i++) {
    }
    ticked = TimeMs() != ticks;
}

/* M4: the trapped task's end starts with interrupts on, as a recovery does. */
bool test_trap_end_interrupts(void)
{
    int32_t id;

    ticked = 0;
    trap_line_hook = &waits_for_tick;
    id = TaskSpawnFn(&trapper, "trapper", TASK_INTERACTIVE, 1);
    return id > 0 && TaskWait(id) == -1 && ticked && trap_line_hook == NULL;
}

static volatile int32_t in_line, line_ran;

/* Sleeps in the TRAP line, as a line to a full pipe blocks, until the task is killed. */
static void blocking_line(void)
{
    in_line = (int32_t)sched_current()->entry->id;
    TaskSleep(100000);
}

static void recording_line(void)
{
    line_ran = (int32_t)sched_current()->entry->id;
}

static void quick(void)
{
}

/* Whether the next spawn takes slot target, as free_id picks it after slot last. */
static bool next_slot_is(uint32_t last, uint32_t target)
{
    for (uint32_t step = 1; step <= TASK_CAPACITY; step++) {
        uint32_t id = (last + step) % TASK_CAPACITY;

        if (id != 0 && kernel_task_table[id].state == TASK_FREE) {
            return id == target;
        }
    }
    return false;
}

/* Kills a trapper in its TRAP line, then spawns tasks until a trapper lands in its slot. */
static bool kill_in_line_then_reuse(void)
{
    int32_t first;
    int32_t last;
    int32_t second = 0;

    trap_line_hook = &blocking_line;
    first = TaskSpawnFn(&trapper, "trapper", TASK_INTERACTIVE, 1);
    for (uint32_t i = 0; i < 100 && in_line == 0; i++) {
        TaskSleep(10);
    }
    trap_line_hook = &recording_line;
    CHECK(first > 0 && in_line == first && TaskKill(first) == 0 && TaskWait(first) == -1);
    last = first;
    for (uint32_t i = 0; i < 2 * TASK_CAPACITY && second == 0; i++) {
        if (next_slot_is((uint32_t)last, (uint32_t)first)) {
            second = TaskSpawnFn(&trapper, "trapper", TASK_INTERACTIVE, 1);
        } else {
            last = TaskSpawnFn(&quick, "quick", TASK_INTERACTIVE, 1);
            CHECK(last > 0 && TaskWait(last) == 0);
        }
    }
    CHECK(second == first && TaskWait(second) == -1);
    return line_ran == first;
}

/* N1: a task killed while it prints its TRAP line leaves no mark on its slot, so the next task
 * there that traps prints its own line rather than ending quietly. */
bool test_trap_line_killed(void)
{
    bool ok;

    in_line = 0;
    line_ran = 0;
    ok = kill_in_line_then_reuse();
    trap_line_hook = NULL;
    return ok;
}

static volatile int32_t worker_gone, slot_free, hold_dropped, key_inert, child_code, remade;

/* Ends HOLD as its trap would, inside the lock that pressed the hold key, so its hold is still to
 * be saved: TaskKill refuses HOLD, and task_end is the path a trapped task's end takes. */
static void end_worker_with_hold(int32_t child)
{
    Task *w;
    int32_t id;

    kernel_lock();
    lend_fx_hold_key();
    w = hold_worker_task();
    id = w != NULL ? (int32_t)w->entry->id : 0;
    hold_dropped = hold_pending() != NULL && hold_of(task_get((uint32_t)child)) != NULL;
    if (w != NULL) {
        task_end(w, -1);
    }
    kernel_unlock();
    worker_gone = id > 0 && hold_worker_task() == NULL && !graphics_hold_worker(id);
    slot_free = id > 0 && kernel_task_table[id].state == TASK_FREE;
    hold_dropped =
        hold_dropped && hold_pending() == NULL && hold_of(task_get((uint32_t)child)) == NULL;
}

static void trapped_worker_lender(void)
{
    int32_t child = hold_fx_start_filler();
    uint32_t progress;

    end_worker_with_hold(child);
    progress = hold_fx_progress;
    lend_fx_hold_key(); /* no save task: the key holds nobody */
    TaskSleep(50);
    key_inert = hold_pending() == NULL && hold_fx_progress != progress;
    hold_fx_go = 1;
    child_code = TaskWait(child);
    lend_fx_event(1000); /* the returned event */
    remade = GraphicsLend(1) == 0 && hold_worker_task() != NULL && GraphicsLend(0) == 0;
    TaskExit(0);
}

/* M1: HOLD's end while a hold waits for it drops the hold, the borrower runs on, the hold key
 * then holds nobody rather than leave a save nobody makes, the entry is no longer refused to
 * TaskKill, and the next GraphicsLend makes HOLD again. */
bool test_hold_worker_trap(void)
{
    int32_t id;

    worker_gone = 0;
    slot_free = 0;
    hold_dropped = 0;
    key_inert = 0;
    child_code = 0;
    remade = 0;
    hold_fx_reset(false);
    lend_fx_console_display();
    id = TaskSpawnFn(&trapped_worker_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return worker_gone && slot_free && hold_dropped && key_inert && child_code == 7 && remade &&
           lend_fx_no_worker() && graphics_owner() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
