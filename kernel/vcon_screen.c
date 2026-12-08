/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "con_record.h"

/* The presenter (spec/abi/kernel-v5.md#the-shown-console): the text screen shows one console,
 * and text RAM and the CURSOR register are kept a copy of it. A console's top left 80 x 30 cells
 * fill the screen, or its bottom left 80 x 30 when a console key showed it (vcon_show_bottom),
 * and screen cells beyond a smaller console are blank. vcon_view_top is the console row on
 * screen row 0, and every writer of the screen maps rows through it. A cell write goes through
 * to text RAM at once (vcon_grid.c). A scroll, a clear or vcon_show asks for a repaint instead,
 * which copies the screen a row at a time, each row with interrupts off on its own: text RAM has
 * no ring, so a scroll of the shown console still moves the whole screen, but never in one span.
 *
 * vcon_repaint_row is the next screen row a repaint copies, and CONS32_TEXT_ROWS when none is
 * pending. A new request starts again at row 0, so a scroll in the middle of a repaint is
 * covered. Writes in the middle of one stay right, since they reach the grid and text RAM both,
 * and every row is copied from the grid after the request. The console calls finish the repaint
 * before they return (vcon_settle). So do the idle task, before it waits for an interrupt, and the
 * timer tick a row at a time, for a repaint that no call made, such as the rescue key's. The rows
 * and runs of cells reach text RAM by the console's block path (vcon_block.c). */

#define ROW_WORDS (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES / 4)

__shared int32_t vcon_repaint_row = CONS32_TEXT_ROWS;
__shared int32_t vcon_view_top;
static VConsole *__shared shown;  /* NULL only before the first vcon_show */
static __shared bool view_bottom; /* shown by a console key, so its bottom rows are on the screen */
static __shared int32_t unshown_id; /* a console a key's show stopped showing, whose entry waits */

static uint32_t *screen_row(int32_t y)
{
    return (uint32_t *)CONS32_TEXT_RAM + ROW_WORDS * y;
}

/* Adopt the boot stage's text screen without discarding its progress messages. */
void vcon_screen_init(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    uint32_t cursor = *CONS32_CURSOR;
    int32_t x = (int32_t)(cursor & 0xFFu);
    int32_t y = (int32_t)((cursor >> 8) & 0xFFu);

    vcon_move_words((uint32_t *)c->cells, screen_row(0), ROW_WORDS * CONS32_TEXT_ROWS);
    vcon_goto(c, x, y);
    *CONS32_MODE = 1;
    vcon_show(c);
    vcon_repaint_row = CONS32_TEXT_ROWS; /* the grid already matches the screen */
}

int32_t vcon_shown(void)
{
    return shown != NULL ? shown->id : 0;
}

/* Asks for a repaint of the whole screen from the shown console. */
void vcon_repaint(void)
{
#if __CONS32_PROFILE__
    vcon_seq_cancel();
#endif
    vcon_repaint_row = 0;
}

/* Copies the next row of a pending repaint: the shown console's row, as much of it as is on the
 * screen, with one MOVEW (vcon_copy_cells), and blanks the rest with one FILLW. Does nothing when
 * no repaint is pending. */
void vcon_repaint_step(void)
{
    VConsole *c = shown;
    int32_t y = vcon_repaint_row;
    int32_t columns = 0;

    if (y >= CONS32_TEXT_ROWS
#if __CONS32_PROFILE__
        || vcon_seq_row >= 0
#endif
    ) {
        return;
    }
    vcon_repaint_row = y + 1;
    if (y + vcon_view_top < c->height) {
        columns = c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS;
        vcon_copy_cells((uint8_t *)screen_row(y), vcon_row(c, y + vcon_view_top), columns);
    }
    if (columns < CONS32_TEXT_COLUMNS) {
        vcon_blank_cells((uint8_t *)screen_row(y) + VCON_CELL_BYTES * columns, VCON_DEFAULT_ATTR,
                         CONS32_TEXT_COLUMNS - columns);
    }
}

/* Finishes a pending repaint, a row under the lock at a time. Called without the lock. */
void vcon_settle(void)
{
#if __CONS32_PROFILE__
    bool use_seq = vcon_seq_available();
#endif
    while (VCON_REPAINT_PENDING()) {
        kernel_lock();
#if __CONS32_PROFILE__
        /* A second synchronous presenter must not spin behind a scheduled row. */
        if (vcon_seq_row >= 0) {
            if (sched_current()->entry->id == 0) {
                kernel_unlock();
                return; /* Let the row's waiter sleep while the idle bus presents its work. */
            }
            vcon_seq_cancel();
            vcon_repaint_step();
        } else if (use_seq && vcon_seq_start(shown, vcon_repaint_row)) {
            vcon_seq_wait();
        } else {
            vcon_repaint_step();
        }
#else
        vcon_repaint_step();
#endif
        kernel_unlock();
    }
}

/* Writes the CURSOR register from console c's cursor, if c is shown. */
void vcon_present(VConsole *c)
{
    if (c->shown) {
        *CONS32_CURSOR = VCON_CURSOR_WORD(c->cursor_x, c->cursor_y);
    }
}

/* Sets vcon_view_top for the shown console's height: its last 30 rows after a console key, and
 * its first 30 otherwise. A resize of the shown console calls it again. */
void vcon_view_fit(void)
{
    int32_t below = shown->height - CONS32_TEXT_ROWS;

    vcon_view_top = view_bottom && below > 0 ? below : 0;
}

/* Makes console c the shown one, its bottom rows on the screen when bottom is set, and asks for a
 * repaint of the whole screen from it. A console shown again, as a console key over its own
 * graphics owner shows it, updates its record entry once. The old console stops writing through
 * to the screen at once; its aim and record entry follow at once too, or, when later is set, at
 * vcon_show_finish, a tick later. */
static void show(VConsole *c, bool bottom, bool later)
{
    VConsole *old = shown;

    vcon_repaint();
    if (old != NULL && old != c) {
        old->shown = false;
        old->screen_end = 0; /* what vcon_aim would set for a console not shown */
        if (later) {
            unshown_id = old->id;
        } else {
            vcon_aim(old);
            con_record_update(old->id);
        }
    }
    shown = c;
    view_bottom = bottom;
    vcon_view_fit();
    c->shown = true;
    vcon_aim(c);
    con_record_update(c->id);
    vcon_present(c);
}

void vcon_show(VConsole *c)
{
    show(c, false, false);
}

/* A console key's show (console_switch.c), from the timer tick: a console larger than 80 x 30
 * shows its bottom-left 80 x 30, where its newest output is, when bottom is set. The old console's
 * aim and record entry wait for the next tick (vcon_show_finish), so no tick does both consoles'
 * (ruling G1-R28): until then the old console's entry still reads as shown. */
void vcon_show_key(VConsole *c, bool bottom)
{
    show(c, bottom, true);
}

bool vcon_show_finish(void)
{
    int32_t id = unshown_id;
    VConsole *c;

    if (id == 0) {
        return false;
    }
    unshown_id = 0;
    c = vcon_get(id);
    if (c != NULL) {
        vcon_aim(c);
    }
    con_record_update(id); /* the console's state now, whatever happened to it since */
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
