/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "con_record.h"

#include "input.h"

#include <string.h>

/* ConResize (spec/abi/kernel-v6.md#console-size-and-cursor). A resize moves a console made by
 * ConCreate to a new run of pool pages, its grid and its input, and keeps the bottom rows that
 * fit, left-aligned: a console row y becomes row y + h - height, and the rest is blank.
 *
 * It takes the new run before it lets go of the old one, so a pool with no run for it leaves the
 * console as it was. The console holds the run as its spare while the resize lasts, and freeing
 * the console frees the spare too, so a resizer that is killed halfway leaks nothing.
 *
 * Nothing is copied in bulk with interrupts off. The new grid is blanked with interrupts on, since
 * nothing else can see it yet, the input's queue is copied a chunk under the lock at a time, and
 * the kept rows a row under the lock at a time. A pass of the rows that sees the console written
 * starts again, and so does one whose swap finds the change counter moved since the pass began.
 * After VCON_RESIZE_TRIES such passes the resize pauses the console's writers (vcon_writer) until
 * its swap, so a program printing without pause cannot hold a resize off. A writer the pause
 * cannot stop can, and after VCON_RESIZE_TRIES more passes the resize gives up with -6, the
 * console as it was. The swap itself only sets fields and moves at most a chunk of input
 * events, those posted since the input's last step.
 *
 * After the swap the console's change counter moves, its cursor follows its row and is clamped
 * into the grid, and a resize event, type 8 with the width in bits 7:0 and the height in bits
 * 15:8, is queued for its foreground task. */

typedef struct Resize {
    VConsole *c;
    int32_t width;  /* the new size */
    int32_t height;
    uint8_t *cells; /* the new grid, at the start of the spare run */
    uint8_t attr;   /* the attribute its blanks take */
    uint32_t seen;  /* writes() when the last pass started */
    uint32_t since; /* the input's posted count when its copy started */
} Resize;

/* A test kernel's hook, called after each pass of the rows that saw no write, before its swap.
 * Only the test kernel sets it; elsewhere it stays NULL and costs one test a pass. */
void (*vcon_resize_hook)(VConsole *c, int32_t pass);

/* Called, when not NULL, inside a swap with the console's record entry open, before its first
 * field changes: a test's look at what a host stopped there would see. */
void (*vcon_swap_hook)(VConsole *c);

/* The caller's console, for a write, called with the lock held through vcon_write_target. While a
 * resize has paused the console's writers, a caller that holds only its call's own lock sleeps a
 * tick at a time, as fs_enter waits, and looks again: the console may be another by then. A
 * caller deeper in the lock, a trap's message or a program inside ProgramLock, cannot sleep and
 * writes at once, which only makes the resize copy its rows again. */
VConsole *vcon_writer(void)
{
    VConsole *c = vcon_caller();

    while (c->resizing && kernel_lock_depth() == 1u) {
        TaskSleep(MS_PER_TICK);
        c = vcon_caller();
    }
    return c;
}

/* What a resize watches for a write to console c: its change counter and the steps of a clear,
 * which change cells before the clear counts in the counter. */
static uint32_t writes(const VConsole *c)
{
    return c->changes + c->clear_steps;
}

/* The first row of the new grid that holds a row of the old one. */
static int32_t first_kept(const Resize *r)
{
    int32_t shift = r->height - r->c->height;

    return shift > 0 ? shift : 0;
}

/* Copies the kept cells of new grid row y from the old grid's row y - shift. */
static void copy_row(const Resize *r, int32_t y)
{
    const VConsole *c = r->c;
    int32_t columns = c->width < r->width ? c->width : r->width;
    uint8_t *to = r->cells + VCON_CELL_BYTES * y * r->width;

    memcpy(to, vcon_row(c, y - (r->height - c->height)), (size_t)(VCON_CELL_BYTES * columns));
}

/* Takes a spare run for the new grid of console id, which the caller made, and fills in r.
 * Returns 0, -4, -1 or -3 as ConResize. */
static int32_t take_spare(int32_t id, Resize *r)
{
    VConsole *c = NULL;
    uint32_t pages = vcon_pages(r->width, r->height);
    int32_t result;

    kernel_lock();
    result = vcon_changeable(id, &c);
    if (result == 0 && vcon_is_pixels(c)) {
        result = KERR_INVALID; /* version 1 resizes no pixel console (ADR 0028 section 2) */
    }
    if (result == 0) {
        c->spare = PagesAlloc(pages);
        c->spare_pages = pages;
        result = c->spare != 0 ? 0 : KERR_NO_SPACE;
        r->c = c;
        r->cells = (uint8_t *)c->spare;
        r->attr = c->attr;
    }
    kernel_unlock();
    return result;
}

/* Blanks the new grid with interrupts on: no other task can reach it. */
static void blank_spare(const Resize *r)
{
    VConsole grid;
    int32_t row;

    memset(&grid, 0, sizeof grid);
    grid.width = r->width;
    grid.height = r->height;
    grid.cells = r->cells;
    grid.attr = r->attr;
    for (row = 0; row < r->height; row++) {
        vcon_blank_row(&grid, row);
    }
}

/* The new run's input, at the next word after the new grid. */
static ConsoleInput *spare_input(const Resize *r)
{
    return (ConsoleInput *)(r->cells + vcon_input_offset(r->width, r->height));
}

/* One pass of the kept rows, a row under the lock at a time, which stops at a write to the
 * console. Returns whether every row was copied with no write in between. */
static bool copy_pass(Resize *r)
{
    bool quiet = true;
    int32_t y;

    kernel_lock();
    r->seen = writes(r->c);
    kernel_unlock();
    for (y = first_kept(r); quiet && y < r->height; y++) {
        kernel_lock();
        quiet = writes(r->c) == r->seen;
        if (quiet) {
            copy_row(r, y);
        }
        kernel_unlock();
    }
    return quiet;
}

/* Moves the cursor down the rows the kept rows moved, into the new grid. */
static void place_cursor(VConsole *c, int32_t old_height)
{
    int32_t y = c->cursor_y + c->height - old_height;

    if (y < 0) {
        y = 0;
    } else if (y >= c->height) {
        y = c->height - 1;
    }
    c->cursor_x = c->cursor_x < c->width ? c->cursor_x : c->width - 1;
    c->cursor_y = y;
    vcon_aim(c);
}

/* Installs the new run, if the console is as the last pass left it and at most a chunk of input
 * events is left to move: finishes the input's move, sets the size, frees the old run, queues the
 * resize event and lets the writers go. Returns whether it did. */
static bool swap(Resize *r)
{
    VConsole *c = r->c;
    uint32_t old;
    uint32_t old_pages;
    int32_t old_height;
    bool ready;

    kernel_lock();
    ready = writes(c) == r->seen && input_move_ready(c->id, r->since);
    if (ready) {
        con_record_begin(c->id);
        if (vcon_swap_hook != NULL) {
            vcon_swap_hook(c);
        }
        old = (uint32_t)c->cells;
        old_pages = vcon_pages(c->width, c->height);
        old_height = c->height;
        input_move_finish(c->id, spare_input(r), r->since);
        c->cells = r->cells;
        c->width = r->width;
        c->height = r->height;
        c->top = 0;
        if (c->shown) {
            vcon_view_fit();
        }
        c->spare = 0;
        c->resizing = false;
        c->resizes++;
        c->changes++;
        place_cursor(c, old_height);
        input_console_post(c->id, (INPUT_EVENT_RESIZE << INPUT_EVENT_TYPE_SHIFT) |
                                      ((uint32_t)r->height << 8) | (uint32_t)r->width);
        if (c->shown) {
            vcon_repaint();
            vcon_present(c);
        }
        con_record_end(c->id);
        PagesFree(old, old_pages);
    }
    kernel_unlock();
    return ready;
}

/* Gives up a resize: frees the spare run and lets the writers go, leaving the console as it was. */
static void give_up(Resize *r)
{
    VConsole *c = r->c;

    kernel_lock();
    PagesFree(c->spare, c->spare_pages);
    c->spare = 0;
    c->resizing = false;
    kernel_unlock();
}

/* Copies the kept rows until a pass and its swap see no write between them, pausing the writers
 * once VCON_RESIZE_TRIES passes have not, and giving up after VCON_RESIZE_TRIES more: a writer the
 * pause cannot stop, one inside ProgramLock, may write in every pass. Before each try at the
 * swap it copies the input events posted since the last try. Returns whether it swapped. */
static bool copy_and_swap(Resize *r)
{
    int32_t pass;
    bool done = false;

    for (pass = 0; !done && pass < 2 * VCON_RESIZE_TRIES; pass++) {
        if (pass == VCON_RESIZE_TRIES) {
            kernel_lock();
            r->c->resizing = true;
            kernel_unlock();
        }
        if (copy_pass(r)) {
            r->since = input_move_catch_up(r->c->id, spare_input(r), r->since);
            if (vcon_resize_hook != NULL) {
                vcon_resize_hook(r->c, pass);
            }
            done = swap(r);
        }
    }
    if (!done) {
        give_up(r);
    }
    return done;
}

/* Resizes console id, which the caller made, to w x h cells. Returns 0, -4 for the system
 * console, a pixel console, an id that names no console or a size out of range, -1 for another
 * task's console, -3, changing nothing, when the pool has no run for the new grid and its input,
 * or -6, changing nothing, when writes to the console it cannot pause kept every pass from its
 * swap. */
int32_t ConResize(int32_t id, int32_t w, int32_t h)
{
    Resize r;
    int32_t result;

    if (id == VCON_SYSTEM || w < 1 || w > VCON_MAX_COLUMNS || h < 1 || h > VCON_MAX_ROWS) {
        return KERR_INVALID;
    }
    r.width = w;
    r.height = h;
    result = take_spare(id, &r);
    if (result != 0) {
        return result;
    }
    blank_spare(&r);
    r.since = input_move_prepare(id, spare_input(&r));
    result = copy_and_swap(&r) ? 0 : KERR_BUSY;
    vcon_settle();
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
