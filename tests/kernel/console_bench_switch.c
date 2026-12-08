/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

#include "../../kernel/vcon.h"

/* The console switching phases of the console benchmark (kernel-v6.md#console-switching), run
 * while the bench task owns graphics in raster 1. Each key is pushed through the input routing
 * as the input interrupt does, with Ctrl, Alt and the releases drained in the same go, and each
 * phase but 23 lasts 40 ms, so it holds the timer ticks that take the key's later steps. The host
 * records each phase's clocks and its longest span with interrupts off; nothing is checked.
 *
 * - 20: Ctrl+Alt+F1 with the owner on a console of its own, which is shown, as a GUI's is: the
 *   key ends the owner's graphics jobs, keeps its display, sets text mode and shows console 1.
 * - 21: Ctrl+Alt+F12, which gives the display back and shows the owner's console again.
 * - 22: Ctrl+Alt+F1 while a borrower on a third console has the screen.
 * - 24: Ctrl+Alt+F2 while text is shown over the owner, from console 1 to another console.
 * - 25: Ctrl+Alt+F1 with no graphics owner, from another console to console 1: the rescue key of
 *   a text-only session, which shows at the next tick (ruling G1-R28).
 * - 23: Ctrl+Alt+F12 over that borrower: the display back and the hold key, which readies HOLD.
 *   This phase holds the key alone: HOLD, at system priority, runs as the interrupt ends, and its
 *   save is phase 13's. The tick that shows the console is as phase 21's. */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u
#define KEY_F12 69u

typedef int32_t (*AcquireFn)(void);

static AcquireFn acquire_fn;
static volatile uint32_t spun;

static void console_key(uint32_t scancode, uint32_t phase, uint32_t later_ms)
{
    bench_phase(phase);
    kernel_lock();
    input_queue_put(KEY_PRESS | KEY_LCTRL);
    input_queue_put(KEY_PRESS | KEY_LALT);
    input_queue_put(KEY_PRESS | scancode);
    input_queue_put(KEY_RELEASE | scancode);
    input_queue_put(KEY_RELEASE | KEY_LALT);
    input_queue_put(KEY_RELEASE | KEY_LCTRL);
    kernel_unlock();
    TaskSleep(later_ms); /* the ticks that take the key's later steps */
    bench_phase(0);
    vcon_settle();
}

/* Moves the bench task to console id and shows it. */
static void own_console(int32_t id)
{
    kernel_lock();
    sched_current()->vcon = vcon_get(id);
    kernel_unlock();
    ConShow(id);
}

static void spinning_borrower(void)
{
    if (acquire_fn() != 0) {
        return;
    }
    for (;;) {
        spun++;
    }
}

/* A borrower on a console of its own, which its borrow shows. */
static int32_t start_borrower(void)
{
    int32_t console = ConCreate(0, 0);
    int32_t id;

    ConChildren(console);
    id = TaskSpawnFn(&spinning_borrower, "borrower", TASK_BACKGROUND, 1);
    ConChildren(0);
    while (spun == 0) {
        TaskSleep(10);
    }
    return id;
}

void bench_switch(void)
{
    VConsole *home = sched_current()->vcon;
    int32_t borrower;

    acquire_fn = (AcquireFn)bench_export("GraphicsAcquire");
    if (acquire_fn == NULL || acquire_fn() != 0) {
        return;
    }
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    own_console(ConCreate(0, 0));
    console_key(KEY_F1, 20, 40);
    console_key(KEY_F1 + (uint32_t)vcon_of_task(sched_current())->id - 1u, 24, 40);
    console_key(KEY_F12, 21, 40);
    borrower = start_borrower();
    console_key(KEY_F1, 22, 40);
    console_key(KEY_F12, 23, 0);
    while (acquire_fn() != 0) {
        TaskSleep(10); /* -6 until HOLD gives the screen back */
    }
    TaskKill(borrower);
    TaskWait(borrower);
    kernel_lock();
    sched_current()->vcon = home;
    kernel_unlock();
}

/* Phase 25, before the bench task takes graphics: no owner, so the next tick shows. */
void bench_switch_text_only(int32_t from)
{
    ConShow(from);
    vcon_settle();
    console_key(KEY_F1, 25, 40);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
