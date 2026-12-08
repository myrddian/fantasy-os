/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../vcon.h"

/* The other windowed paths (spec/abi/kernel-v6.md#interrupt-windows), each driven with
 * kernel_window_hook (window_fx_run): a task's making, ConFree of a console a task is on, a held
 * borrower's kill, whose hold is dropped in steps, and a trap inside a window. */

static volatile int32_t settled;
static int32_t made;
static int32_t console_id;

static void sitter(void)
{
    settled = 1;
    for (;;) {
        TaskSleep(1000);
    }
}

static bool spawn_sitter(void)
{
    made = TaskSpawnFn(&sitter, "sitter", TASK_BACKGROUND, 2);
    return made > 0 && kernel_task_table[made].state == TASK_READY;
}

/* A task's making opens its three windows while its entry is still free. */
bool test_window_spawn(void)
{
    uint32_t used = memory_pages_used();
    bool ok = window_fx_run(&spawn_sitter, NULL, 3);

    ok = ok && lend_fx_wait(&settled, 1000) && TaskKill(made) == 0 && TaskWait(made) == -1;
    settled = 0;
    return ok && memory_pages_used() == used;
}

static bool free_console(void)
{
    return ConFree(console_id) == 0;
}

/* ConFree of a console a task is on moves the task 16 entries a step, the console still open. */
bool test_window_con_free(void)
{
    uint32_t used = memory_pages_used();
    bool ok;

    console_id = ConCreate(0, 0);
    CHECK(console_id > VCON_SYSTEM);
    settled = 0;
    ConChildren(console_id);
    made = TaskSpawnFn(&sitter, "sitter", TASK_BACKGROUND, 1);
    ConChildren(0);
    CHECK(made > 0 && lend_fx_wait(&settled, 1000));
    ok = window_fx_run(&free_console, NULL, 4);
    ok = ok && vcon_get(console_id) == NULL && task_get((uint32_t)made)->vcon->id == VCON_SYSTEM;
    ok = ok && TaskKill(made) == 0 && TaskWait(made) == -1;
    settled = 0;
    return ok && memory_pages_used() == used;
}

static volatile int32_t drop_ok;
static int32_t held_child;

static bool kill_held(void)
{
    return TaskKill(held_child) == 0;
}

/* The lender kills its held borrower with the hook in place: the hold's tasks go back and its
 * runs are freed a step at a time, and no window sees a held task off the held state. */
static void drop_lender(void)
{
    uint32_t before;

    held_child = hold_fx_start_filler();
    before = lend_fx_pool_used();
    lend_fx_hold_key();
    if (lend_fx_event(3000) == LEND_EVENT(LEND_HELD, held_child) && lend_fx_pool_used() > before) {
        drop_ok = window_fx_run(&kill_held, task_get((uint32_t)held_child), 6) &&
                  TaskWait(held_child) == -1 && lend_fx_pool_used() == before - 1u;
    }
    TaskExit(0);
}

bool test_window_hold_drop(void)
{
    int32_t id;

    drop_ok = 0;
    hold_fx_reset(false);
    lend_fx_console_display();
    id = TaskSpawnFn(&drop_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return drop_ok && graphics_owner() == NULL;
}

/* Traps inside a window's stand-in interrupt, once. */
static void trapping_window(void)
{
    kernel_window_hook = NULL;
    ((void (*)(void))0)();
}

static volatile int32_t later_ran;

static void later(void)
{
    later_ran = 1;
}

/* Spawns a task with a hook that traps in the spawn's first window. */
static void trap_in_window(void)
{
    kernel_window_hook = &trapping_window;
    TaskSpawnFn(&later, "never", TASK_BACKGROUND, 0);
    TaskExit(0); /* not reached: the trap ends this task */
}

/* A trap inside a window ends its task, and the scheduler runs on: the window does not stay
 * open across the trapped task's end. */
bool test_window_trap(void)
{
    uint32_t used = memory_pages_used();
    int32_t id = TaskSpawnFn(&trap_in_window, "trapper", TASK_INTERACTIVE, 1);
    int32_t next;
    bool ok;

    CHECK(id > 0);
    ok = TaskWait(id) == -1 && kernel_window_hook == NULL;
    later_ran = 0;
    next = TaskSpawnFn(&later, "later", TASK_INTERACTIVE, 0);
    ok = ok && next > 0 && TaskWait(next) == 0 && later_ran;
    return ok && memory_pages_used() == used;
}

static volatile uint32_t trap_at, windows_seen;

/* Traps in the trap_at'th window of a spawn, once. */
static void counting_trap(void)
{
    if (++windows_seen == trap_at) {
        kernel_window_hook = NULL;
        ((void (*)(void))0)();
    }
}

static void trap_in_later_window(void)
{
    kernel_window_hook = &counting_trap;
    TaskSpawnFn(&later, "never", TASK_BACKGROUND, 2);
    TaskExit(0); /* not reached */
}

/* Final review M2: a trap in a spawn's second or third window, after the new task's heap run was
 * taken, ends the caller and gives that run back: the pool's use is as before, and the entry can
 * be made again. */
bool test_window_trap_later(void)
{
    uint32_t used = memory_pages_used();
    bool ok = true;

    for (trap_at = 2; trap_at <= 3 && ok; trap_at++) {
        int32_t id;

        windows_seen = 0;
        id = TaskSpawnFn(&trap_in_later_window, "trapper", TASK_INTERACTIVE, 1);
        ok = id > 0 && TaskWait(id) == -1 && kernel_window_hook == NULL &&
             windows_seen == trap_at && memory_pages_used() == used;
    }
    later_ran = 0;
    for (uint32_t i = 0; i < 2 && ok; i++) {
        int32_t next = TaskSpawnFn(&later, "later", TASK_INTERACTIVE, 2);

        ok = next > 0 && TaskWait(next) == 0 && later_ran;
    }
    return ok && memory_pages_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
