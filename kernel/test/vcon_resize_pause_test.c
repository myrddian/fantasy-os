/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../input.h"

#include <string.h>

/* A resize's retries, its pause of the writers, its giving up and its move of a burst of input
 * (spec/abi/kernel-v6.md#console-size-and-cursor), driven by the test kernel's hook between a
 * quiet pass of the kept rows and its swap, so each path runs on every run, whatever the timing.
 * Last, a ConClear step by step across a resize. */

static volatile int32_t hook_pass;
static volatile bool paused_quiet;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Writes ch at x, y of console c, as a write the copy has already passed. */
static void write_cell(VConsole *c, int32_t x, int32_t y, uint8_t ch)
{
    kernel_lock();
    vcon_goto(c, x, y);
    vcon_put(c, ch);
    kernel_unlock();
}

/* Writes a Z after the first pass, once. */
static void write_once(VConsole *c, int32_t pass)
{
    hook_pass = pass;
    vcon_resize_hook = NULL;
    write_cell(c, 5, 29, 'Z');
}

/* A write between a pass that saw none and the swap is in the grid the resize installs. */
bool test_vcon_resize_retry(void)
{
    uint8_t cells[40 * 10 * VCON_CELL_BYTES];
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);

    CHECK(id > VCON_SYSTEM);
    write_cell(vcon_get(id), 0, 29, 'L');
    hook_pass = -1;
    vcon_resize_hook = &write_once;
    CHECK(ConResize(id, 40, 10) == 0 && hook_pass == 0 && vcon_resize_hook == NULL);
    CHECK(ConCells(id, cells, sizeof cells) == (int32_t)sizeof cells);
    CHECK(cells[VCON_CELL_BYTES * 9 * 40] == 'L' && cells[VCON_CELL_BYTES * (9 * 40 + 5)] == 'Z');
    CHECK(ConFree(id) == 0);
    return pool_used() == used;
}

/* Prints lines on its console until it is killed. */
static void pause_printer(void)
{
    for (;;) {
        cons32_puts("paused?\n");
    }
}

/* Writes after each of the first VCON_RESIZE_TRIES passes, so none can swap. On the next, the
 * writers are paused: the printer, ready to run, writes nothing while the hook sleeps. */
static void write_until_paused(VConsole *c, int32_t pass)
{
    uint32_t before;

    hook_pass = pass;
    if (pass < VCON_RESIZE_TRIES) {
        write_cell(c, 0, 0, 'W');
        return;
    }
    vcon_resize_hook = NULL;
    before = c->changes;
    TaskSleep(3 * MS_PER_TICK);
    paused_quiet = c->resizing && c->changes == before;
}

bool test_vcon_resize_pause(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);
    uint32_t after;
    int32_t task;
    bool ok;

    CHECK(id > VCON_SYSTEM && ConChildren(id) == 0);
    task = TaskSpawnFn(&pause_printer, "pauser", TASK_SYSTEM, 1);
    CHECK(ConChildren(0) == 0 && task > 0);
    TaskSleep(MS_PER_TICK);
    hook_pass = -1;
    paused_quiet = false;
    vcon_resize_hook = &write_until_paused;
    ok = ConResize(id, 60, 20) == 0 && hook_pass == VCON_RESIZE_TRIES && paused_quiet;
    vcon_resize_hook = NULL;
    after = ConChanged(id);
    TaskSleep(2 * MS_PER_TICK);
    ok = ok && !vcon_get(id)->resizing && ConChanged(id) != after;
    ok = TaskKill(task) == 0 && TaskWait(task) == -1 && ok;
    CHECK(ConFree(id) == 0 && ok);
    return pool_used() == used;
}

/* Writes after every pass, as a writer the pause cannot stop would. */
static void write_always(VConsole *c, int32_t pass)
{
    hook_pass = pass;
    write_cell(c, 1, 29, 'A');
}

/* A resize kept from every swap gives up after twice VCON_RESIZE_TRIES passes with -6, the
 * console as it was, its writers let go, no event queued and no pages kept. */
bool test_vcon_resize_busy(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);
    VConsole *c = vcon_get(id);
    int32_t result;

    CHECK(id > VCON_SYSTEM);
    kernel_lock();
    input_set_foreground(id, TaskId());
    kernel_unlock();
    hook_pass = -1;
    vcon_resize_hook = &write_always;
    result = ConResize(id, 40, 10);
    vcon_resize_hook = NULL;
    CHECK(result == KERR_BUSY && hook_pass == 2 * VCON_RESIZE_TRIES - 1);
    CHECK(c->width == 80 && c->height == 30 && !c->resizing && c->spare == 0);
    CHECK(vcon_row(c, 29)[VCON_CELL_BYTES] == 'A' && input_pending(id) == 0u);
    CHECK(ConFree(id) == 0);
    return pool_used() == used;
}

#define BURST 250u

/* Posts BURST character events on the console after the first pass, once, so the swap has more
 * than a chunk of them left to move and must wait for the next pass's catch-up. */
static void post_burst(VConsole *c, int32_t pass)
{
    uint32_t i;

    hook_pass = pass;
    vcon_resize_hook = NULL;
    kernel_lock();
    for (i = 0; i < BURST; i++) {
        input_console_post(c->id, 0x07000000u | (i & 0xFFFFu));
    }
    kernel_unlock();
}

/* A burst of input during a resize reaches the new run whole and in order, before the resize
 * event. */
bool test_vcon_resize_input_burst(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);
    bool ok = true;
    uint32_t i;

    CHECK(id > VCON_SYSTEM);
    kernel_lock();
    input_set_foreground(id, TaskId());
    input_console_post(id, 0x07000041u);
    kernel_unlock();
    hook_pass = -1;
    vcon_resize_hook = &post_burst;
    CHECK(ConResize(id, 128, 63) == 0 && hook_pass == 0);
    kernel_lock();
    ok = input_pending(id) == BURST + 2u && input_take(id) == 0x07000041u;
    for (i = 0; ok && i < BURST; i++) {
        ok = input_take(id) == (0x07000000u | i);
    }
    ok = ok && input_take(id) == 0x08003F80u;
    kernel_unlock();
    CHECK(ok && ConFree(id) == 0);
    return pool_used() == used;
}

/* A clear whose console shrinks between two of its steps starts again on the new grid: rows the
 * resize moved up past the clear's place are blanked too. */
bool test_vcon_clear_resized(void)
{
    uint32_t used = pool_used();
    VConsole *saved = sched_current()->vcon;
    int32_t id = ConCreate(0, 0);
    VConClear step;
    VConsole *c;
    int32_t y;

    CHECK(id > VCON_SYSTEM);
    c = vcon_get(id);
    for (y = 0; y < 30; y++) {
        write_cell(c, 0, y, 'T');
    }
    sched_current()->vcon = c;
    memset(&step, 0, sizeof step);
    CHECK(vcon_clear_step(&step) && vcon_clear_step(&step) && step.row == 3);
    CHECK(ConResize(id, 80, 10) == 0 && vcon_row(c, 3)[0] == 'T');
    while (vcon_clear_step(&step)) {
    }
    sched_current()->vcon = saved;
    for (y = 0; y < 10; y++) {
        CHECK(vcon_row(c, y)[0] == ' ');
    }
    CHECK(c->cursor_x == 0 && c->cursor_y == 0 && ConFree(id) == 0);
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
