/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "vcon.h"

#include <string.h>

/* The full-screen console calls (spec/abi/kernel-v5.md#console-output). Each acts on the calling
 * task's console, whose cursor and attribute the console exports of console.c share, and holds
 * interrupts off around its change, as those do. A position off the console changes nothing. */

/* Moves the cursor, where the next console output goes. */
void ConGoto(int32_t x, int32_t y)
{
    VConsole *c;

    kernel_lock();
    c = vcon_write_target();
    vcon_goto(c, x, y);
    vcon_present(c);
    kernel_unlock();
}

/* The cells ConClear blanks under one lock: three rows of 80 columns, about as long with
 * interrupts off as a run of cons32_puts. */
#define CLEAR_CELLS 240

/* ConClear blanks the console with the current attribute and moves the cursor to 0, 0, a few
 * grid rows at a time with interrupts off for each step. On the shown console it blanks the
 * screen rows that show them with them. The clear counts in ConChanged with its last step, so a
 * ConCells copy taken in the middle of it is seen to be stale. Output from another task between
 * two steps may survive the clear. Homing the cursor is a step of its own, so no step is longer
 * than its rows. A step that finds the console resized since the last one starts the clear again
 * from that step, so no row of the old grid survives, and one that finds the caller on another
 * console, its own freed, ends it. vcon_clear_step takes one step of the clear that s, zeroed
 * before the first, describes, and returns whether another is due. */
bool vcon_clear_step(VConClear *s)
{
    VConsole *c;
    bool more;

    kernel_lock();
    c = vcon_write_target();
    if (s->first == NULL || (c == s->first && c->resizes != s->resizes)) {
        s->first = c;
        s->resizes = c->resizes;
        s->rows = c->width < CLEAR_CELLS ? CLEAR_CELLS / c->width : 1;
        s->row = 0;
        vcon_clear_start(c);
        vcon_present(c);
    } else if (c == s->first) {
        vcon_clear_rows(c, s->row, s->rows);
        s->row += s->rows;
    }
    more = c == s->first && s->row < c->height;
    kernel_unlock();
    return more;
}

void ConClear(void)
{
    VConClear step;

    memset(&step, 0, sizeof step);
    while (vcon_clear_step(&step)) {
    }
    if (VCON_REPAINT_PENDING()) {
        vcon_settle();
    }
}

/* ConPutAt, which programs call for every cell they draw, is in vcon_grid.c with the grid writes. */

/* Stores the console's width and height in columns and rows. A NULL pointer, or one whose word
 * is not in RAM, gets nothing. */
void ConSize(int32_t *w, int32_t *h)
{
    VConsole *c;
    int32_t width;
    int32_t height;

    kernel_lock();
    c = vcon_caller();
    width = c->width;
    height = c->height;
    kernel_unlock();
    if (w != NULL && fs_check_buffer(w, sizeof *w) == 0) {
        *w = width;
    }
    if (h != NULL && fs_check_buffer(h, sizeof *h) == 0) {
        *h = height;
    }
}

/* Stores the caller's cursor column at x and row at y. A NULL pointer gets nothing. Returns 0,
 * or -4, writing nothing, when a pointer's word is not in RAM. */
int32_t ConWhere(int32_t *x, int32_t *y)
{
    VConsole *c;
    int32_t cursor_x;
    int32_t cursor_y;

    if ((x != NULL && fs_check_buffer(x, sizeof *x) != 0) ||
        (y != NULL && fs_check_buffer(y, sizeof *y) != 0)) {
        return KERR_INVALID;
    }
    kernel_lock();
    c = vcon_caller();
    cursor_x = c->cursor_x;
    cursor_y = c->cursor_y;
    kernel_unlock();
    if (x != NULL) {
        *x = cursor_x;
    }
    if (y != NULL) {
        *y = cursor_y;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
