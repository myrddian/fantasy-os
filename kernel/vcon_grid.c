/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"
#include "pipe.h"

#include <string.h>

static void capture_output(VConsole *c, const uint8_t *bytes, uint32_t length)
{
    uint32_t left = c->capture_capacity - c->capture_length;
    uint32_t count = length < left ? length : left;
    memcpy(c->capture + c->capture_length, bytes, count);
    c->capture_length += count;
    c->capture_truncated = c->capture_truncated || count < length;
}

/* Writes to a console's grid (spec/abi/kernel-v5.md#console-output), which behave on any console
 * as the runtime's console behaves on the screen. The rows form a ring from row top, so a scroll
 * blanks one row and moves top. Each write bumps the console's change counter. A cell written on
 * the shown console is written to the screen too, and a scroll asks the presenter for a repaint.
 * These paths run for every character a program prints, so the cursor carries its cell's
 * addresses (vcon_aim) and a character costs two stores to each. Called with the lock held, but
 * for cons32_putc and ConPutAt, the exports, which take it themselves and so save a call. */

#define TAB_WIDTH 8

/* The grid row that holds console row y, 0 <= y < height. A y out of that range, which no caller
 * should pass, still gives a row of the grid: after the ring's one wrap, a row still past the grid
 * is reduced modulo the height. An in-range y costs the one test it always did. */
uint8_t *vcon_row(const VConsole *c, int32_t y)
{
    uint32_t height = (uint32_t)c->height;
    uint32_t row = (uint32_t)y + (uint32_t)c->top;

    if (row >= height) {
        row -= height;
        if (row >= height) {
            row %= height;
        }
    }
    return c->cells + VCON_CELL_BYTES * (int32_t)row * c->width;
}

/* Points the cursor's cell addresses at the cursor, which lies on the grid. */
void vcon_aim(VConsole *c)
{
    int32_t y = c->cursor_y;
    int32_t row = y + c->top;

    row = row < c->height ? row : row - c->height;
    c->at = c->cells + VCON_CELL_BYTES * (row * c->width + c->cursor_x);
    c->stamp_at = &c->stamps[row];
    c->screen_end = 0;
    y = VCON_SCREEN_ROW(y);
    if (c->shown && (uint32_t)y < CONS32_TEXT_ROWS) {
        c->screen_end = c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS;
        c->screen_at = (uint8_t *)CONS32_TEXT_RAM +
                       VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + c->cursor_x);
    }
}

/* Scrolls up one row: the top row of the ring becomes the bottom one, blanked with the current
 * attribute, and the screen, if c is shown, is repainted. */
static void scroll(VConsole *c)
{
    int32_t old_top = c->top;

    if (c->shown) {
        vcon_repaint();
    }
    c->top = old_top + 1 < c->height ? old_top + 1 : 0;
    vcon_blank_row(c, old_top);
}

/* Moves the cursor to the next line's start, scrolling past the last row. Returns whether it
 * scrolled. */
bool vcon_new_line(VConsole *c)
{
    bool scrolled = false;

    c->cursor_x = 0;
    c->cursor_y++;
    if (c->cursor_y >= c->height) {
        scroll(c);
        c->cursor_y = c->height - 1;
        scrolled = true;
    }
    vcon_aim(c);
    return scrolled;
}

/* Moves the cursor for a newline, carriage return, tab or backspace. Returns whether it scrolled. */
static bool move(VConsole *c, uint8_t ch)
{
    if (ch == '\n') {
        return vcon_new_line(c);
    }
    if (ch == '\r') {
        c->cursor_x = 0;
    } else if (ch == '\t') {
        c->cursor_x = (c->cursor_x + TAB_WIDTH) & ~(TAB_WIDTH - 1);
        if (c->cursor_x >= c->width) {
            return vcon_new_line(c);
        }
    } else {
        c->cursor_x = c->cursor_x > 0 ? c->cursor_x - 1 : 0;
    }
    vcon_aim(c);
    return false;
}

static bool moves(uint8_t ch)
{
    return ch == '\n' || ch == '\r' || ch == '\t' || ch == '\b';
}

/* Copies the cells a run of characters wrote on one row, from column from to column to, to the
 * screen, as many of them as are on it, at once: one MOVEW for the run instead of two stores to
 * text RAM a character. screen is the screen cell of column from and cells its grid cell, and
 * on_screen the row's cells on the screen. Returns the screen cell after the last one copied. */
static uint8_t *show_run(uint8_t *screen, const uint8_t *cells, int32_t from, int32_t to,
                         int32_t on_screen)
{
    int32_t end = to < on_screen ? to : on_screen;

    if (end <= from) {
        return screen;
    }
    vcon_copy_cells(screen, cells, end - from);
    return screen + VCON_CELL_BYTES * (end - from);
}

/* Writes up to n bytes of s at the cursor as the runtime's cons32_putc writes the screen:
 * newline, carriage return, tab to the next multiple of eight and backspace move the cursor, and
 * any other byte is stored with the current attribute. Output past the last column wraps, and
 * past the last row scrolls. It stops after a byte that scrolls, so it scrolls at most once, and
 * when string is true, at a NUL, which it does not write and for which it sets *ended. Writes the
 * CURSOR register if c is shown. Returns the bytes it wrote. Between two moves of the cursor, the
 * loop every printed character takes, the cursor and its address are kept in locals, and the
 * characters reach the grid alone; show_run copies them to the screen before the cursor moves. */
uint32_t vcon_write(VConsole *c, const uint8_t *s, uint32_t n, bool string, bool *ended)
{
    uint8_t attr = c->attr;
    int32_t width = c->width;
    uint8_t *at = c->at;
    int32_t x = c->cursor_x;
    int32_t from = x; /* the column the run of characters on this row started at */
    bool scrolled = false;
    uint32_t i = 0;

#if __CONS32_PROFILE__
    /* A run can wrap into another row before returning. */
    if (c->shown && vcon_seq_row >= 0) {
        vcon_seq_cancel();
    }
#endif
    while (i < n && !scrolled) {
        uint8_t ch = s[i];

        if (ch < ' ' && (moves(ch) || (string && ch == '\0'))) {
            if (ch == '\0') {
                *ended = true;
                break;
            }
            i++;
            show_run(c->screen_at, c->at, from, x, c->screen_end);
            *c->stamp_at = c->changes + 1u;
            c->cursor_x = x;
            scrolled = move(c, ch);
        } else {
            at[0] = ch;
            at[1] = attr;
            at += VCON_CELL_BYTES;
            i++;
            if (++x < width) {
                continue;
            }
            show_run(c->screen_at, c->at, from, x, c->screen_end);
            *c->stamp_at = c->changes + 1u;
            scrolled = vcon_new_line(c);
        }
        at = c->at;
        x = c->cursor_x;
        from = x;
    }
    c->screen_at = show_run(c->screen_at, c->at, from, x, c->screen_end);
    c->at = at;
    c->cursor_x = x;
    *c->stamp_at = c->changes + 1u;
    c->changes += i;
    if (c->capture != NULL) {
        capture_output(c, s, i);
    }
    if (c->shown) {
        *CONS32_CURSOR = VCON_CURSOR_WORD(x, c->cursor_y);
    }
    return i;
}

/* Writes ch at the cursor as vcon_write does. */
void vcon_put(VConsole *c, uint8_t ch)
{
    vcon_write(c, &ch, 1, false, NULL);
}

/* cons32_putc (spec/abi/kernel-v5.md#console-output): writes c at the caller's cursor. It takes
 * the lock itself, and stores a printable character that leaves the cursor on its row, its usual
 * case, without a further call. Any other goes through vcon_write, and a scroll of the shown
 * console is repainted before it returns. */
void cons32_putc(int c)
{
    uint8_t ch = (uint8_t)c;
    Task *task = sched_running;
    VConsole *con;
    int32_t x;

    if (task->pipe_output != NULL) {
        pipe_write(&ch, 1, false);
        return;
    }
    kernel_lock();
    con = vcon_write_target();
    x = con->cursor_x;
    if (ch < ' ' || x + 1 >= con->width) {
        vcon_write(con, &ch, 1, false, NULL);
    } else {
        con->at[0] = ch;
        con->at[1] = con->attr;
        con->at += VCON_CELL_BYTES;
        con->cursor_x = x + 1;
        *con->stamp_at = ++con->changes;
        if (con->capture != NULL) {
            capture_output(con, &ch, 1);
        }
        if (x < con->screen_end) {
#if __CONS32_PROFILE__
            if (vcon_seq_row == VCON_SCREEN_ROW(con->cursor_y)) {
                vcon_seq_cancel();
            }
#endif
            con->screen_at[0] = ch;
            con->screen_at[1] = con->attr;
            con->screen_at += VCON_CELL_BYTES;
        }
        if (con->shown) {
            *CONS32_CURSOR = VCON_CURSOR_WORD(x + 1, con->cursor_y);
        }
    }
    kernel_unlock();
    if (VCON_REPAINT_PENDING()) {
        vcon_settle();
    }
}

/* ConPutAt (spec/abi/kernel-v5.md#console-output): writes one cell of the caller's console, the
 * CP437 byte ch with attribute attr, and leaves the cursor. A position off the grid changes
 * nothing. It takes the lock itself, so a cell costs one call into the grid. */
void ConPutAt(int32_t x, int32_t y, uint8_t ch, uint8_t attr)
{
    VConsole *c;
    uint8_t *cell;
    int32_t row;

    kernel_lock();
    c = vcon_write_target();
    if ((uint32_t)x >= (uint32_t)c->width || (uint32_t)y >= (uint32_t)c->height) { /* or negative */
        kernel_unlock();
        return;
    }
    row = y + c->top;
    row = row < c->height ? row : row - c->height;
    VCON_STAMP(c, row);
    c->changes++;
    cell = c->cells + VCON_CELL_BYTES * (row * c->width + x);
    cell[0] = ch;
    cell[1] = attr;
    y = VCON_SCREEN_ROW(y);
    if (c->shown && x < CONS32_TEXT_COLUMNS && (uint32_t)y < CONS32_TEXT_ROWS) {
#if __CONS32_PROFILE__
        if (vcon_seq_row == y) {
            vcon_seq_cancel();
        }
#endif
        cell = (uint8_t *)CONS32_TEXT_RAM + VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + x);
        cell[0] = ch;
        cell[1] = attr;
    }
    kernel_unlock();
}

/* Moves the cursor. A position off the grid changes nothing. */
void vcon_goto(VConsole *c, int32_t x, int32_t y)
{
    if (x < 0 || x >= c->width || y < 0 || y >= c->height) {
        return;
    }
    c->changes++;
    c->cursor_x = x;
    c->cursor_y = y;
    vcon_aim(c);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
