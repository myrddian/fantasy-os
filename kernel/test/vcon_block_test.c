/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"

#include <string.h>

/* The console's block path (ADR 0028 Amendment 1 §A5): text RAM that refuses part of a MOVEW or
 * FILLW, as a flagged device refusal does, still ends a copy of the grid, since the presenter
 * finishes the words left with its loop. vcon_refusal_hook stands in for the refusals: it refuses
 * most of every block operation of the console's, and the rest goes through the block path. */

#define CLEAR_ATTR 0x3C
#define ODD_W 51 /* odd rows of this grid start a half word off the screen row's alignment */
#define ODD_H 20 /* screen rows 20 to 29 are blank */

static uint32_t refusals;

static uint32_t refuse_most(uint32_t n)
{
    refusals++;
    return n - n / 3u;
}

/* Text RAM shows console c's top-left cells, blank cells beyond it, and c's cursor. */
static bool screen_shows(const VConsole *c)
{
    const uint8_t *screen = (const uint8_t *)CONS32_TEXT_RAM;
    bool same = true;
    int32_t x;
    int32_t y;

    kernel_lock();
    same = !VCON_REPAINT_PENDING();
    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        for (x = 0; x < CONS32_TEXT_COLUMNS; x++) {
            const uint8_t *cell = screen + VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + x);
            bool inside = x < c->width && y < c->height;
            const uint8_t *grid = inside ? vcon_row(c, y) + VCON_CELL_BYTES * x : NULL;

            same = same && cell[0] == (inside ? grid[0] : VCON_BLANK);
            same = same && cell[1] == (inside ? grid[1] : VCON_DEFAULT_ATTR);
        }
    }
    kernel_unlock();
    return same && *CONS32_CURSOR == ((uint32_t)c->cursor_x | ((uint32_t)c->cursor_y << 8));
}

/* Spoils every cell of text RAM and repaints the screen a row under the lock at a time, with the
 * presenter's own step, as a call that settles without the sequencer does. */
static void spoil_and_repaint(void)
{
    uint8_t *screen = (uint8_t *)CONS32_TEXT_RAM;
    int32_t i;

    kernel_lock();
    for (i = 0; i < CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS * VCON_CELL_BYTES; i++) {
        screen[i] ^= 0x5A;
    }
    vcon_repaint();
    kernel_unlock();
    while (VCON_REPAINT_PENDING()) {
        kernel_lock();
        vcon_repaint_step();
        kernel_unlock();
    }
}

/* Writes, repaints, scrolls and clears console id, shown as the caller's, checking the screen
 * after each. The writes start on odd and even columns, and one wraps. */
static bool exercise(int32_t id)
{
    VConsole *c = vcon_get(id);
    bool ok = c != NULL && ConShow(id) == 0;

    sched_current()->vcon = c;
    ConGoto(3, 1);
    cons32_puts("odd column, and a run long enough to need words");
    ok = ok && screen_shows(c);
    ConGoto(c->width - 4, 2);
    cons32_puts("wraps onto the next row");
    ok = ok && screen_shows(c);
    spoil_and_repaint();
    ok = ok && screen_shows(c);
    ConGoto(0, c->height - 1);
    Print("%s %d\n", "scrolls", id);
    spoil_and_repaint();
    ok = ok && screen_shows(c);
    cons32_set_attr(CLEAR_ATTR);
    ConClear();
    cons32_set_attr(VCON_DEFAULT_ATTR);
    return ok && screen_shows(c);
}

bool test_vcon_block_refused(void)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    int32_t odd = ConCreate(ODD_W, ODD_H);
    int32_t full = ConCreate(0, 0);
    bool ok;

    refusals = 0;
    vcon_refusal_hook = &refuse_most;
    ok = odd > VCON_SYSTEM && full > VCON_SYSTEM;
    ok = ok && exercise(odd);
    ok = ok && exercise(full);
    vcon_refusal_hook = NULL;
    self->vcon = saved;
    CHECK(ConShow(VCON_SYSTEM) == 0 && ConFree(odd) == 0 && ConFree(full) == 0);
    return ok && refusals > 0u && vcon_test_screen_now(saved);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
