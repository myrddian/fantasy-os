/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

/* Blanking a console's grid (spec/abi/kernel-v5.md#console-output): a row for a scroll, and the
 * steps of a clear, which ConClear and ConCreate take a row at a time with interrupts off for each.
 * Blanks take the console's current attribute, and go by the block path (vcon_block.c). Called
 * with the lock held. */

/* Blanks grid row row, a row of the ring and not a console row, with the current attribute. */
void vcon_blank_row(VConsole *c, int32_t row)
{
    VCON_STAMP(c, row);
    vcon_blank_cells(c->cells + VCON_CELL_BYTES * row * c->width, c->attr, c->width);
}

/* The first step of a clear: homes the cursor. Its caller then blanks every grid row with
 * vcon_clear_rows, which counts the clear with the last row. The ring keeps its top, so the grid
 * and the screen agree after any step, however many rows are blanked by then. */
void vcon_clear_start(VConsole *c)
{
    c->clear_steps++;
    c->cursor_x = 0;
    c->cursor_y = 0;
    vcon_aim(c);
}

/* Blanks grid row row, and on the shown console the screen cells that show it, which are those
 * of the console row it holds, if that row is on the screen: a FILLW each, for any width. */
static void clear_row(VConsole *c, int32_t row)
{
    int32_t y = row - c->top;

    y = VCON_SCREEN_ROW(y < 0 ? y + c->height : y);
#if __CONS32_PROFILE__
    if (c->shown && vcon_seq_row == y) {
        vcon_seq_cancel();
    }
#endif
    vcon_blank_row(c, row);
    if (c->shown && (uint32_t)y < CONS32_TEXT_ROWS) {
        vcon_blank_cells((uint8_t *)CONS32_TEXT_RAM + VCON_CELL_BYTES * y * CONS32_TEXT_COLUMNS,
                         c->attr, c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS);
    }
}

/* A step of a clear: blanks count grid rows from row, as many as there are, and counts the clear
 * when they reach the last row. */
void vcon_clear_rows(VConsole *c, int32_t row, int32_t count)
{
    int32_t end = row + count < c->height ? row + count : c->height;

    c->clear_steps++;
    for (; row < end; row++) {
        clear_row(c, row);
    }
    if (end == c->height) {
        c->changes++;
    }
}

/* Blanks every cell with the current attribute and homes the cursor, at once, and asks for a
 * repaint if c is shown. */
void vcon_clear(VConsole *c)
{
    int32_t row;

    if (c->shown) {
        vcon_repaint();
    }
    c->top = 0;
    vcon_clear_start(c);
    for (row = 0; row < c->height; row++) {
        vcon_blank_row(c, row);
    }
    c->changes++;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
