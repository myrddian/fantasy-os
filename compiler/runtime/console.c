/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32.h"

/* The text console on text mode (spec/devices/mmio-v2.md): 80 x 30 cells of a character byte
 * and an attribute byte, light gray on black by default. */

#define CELL_BLANK_PAIR 0x07200720u /* two cells of space, attribute 7, as a little-endian word */
enum { ROW_WORDS = CONS32_TEXT_COLUMNS / 2 };

static int cursor_x;
static int cursor_y;
static uint8_t attr;

static volatile uint32_t *row_words(int row)
{
    return (volatile uint32_t *)(CONS32_TEXT_RAM + row * CONS32_TEXT_COLUMNS * 2);
}

static void sync_cursor(void)
{
    *CONS32_CURSOR = (uint32_t)cursor_x | ((uint32_t)cursor_y << 8);
}

static void blank_row(int row)
{
    volatile uint32_t *cells = row_words(row);
    uint32_t pair = CELL_BLANK_PAIR;
    int i;

    pair = (pair & 0x00FF00FFu) | ((uint32_t)attr << 8) | ((uint32_t)attr << 24);
    for (i = 0; i < ROW_WORDS; i++) {
        cells[i] = pair;
    }
}

static void scroll(void)
{
    int row;
    int i;

    for (row = 1; row < CONS32_TEXT_ROWS; row++) {
        volatile uint32_t *from = row_words(row);
        volatile uint32_t *to = row_words(row - 1);

        for (i = 0; i < ROW_WORDS; i++) {
            to[i] = from[i];
        }
    }
    blank_row(CONS32_TEXT_ROWS - 1);
}

static void new_line(void)
{
    cursor_x = 0;
    cursor_y++;
    if (cursor_y >= CONS32_TEXT_ROWS) {
        scroll();
        cursor_y = CONS32_TEXT_ROWS - 1;
    }
}

void cons32_set_attr(uint8_t value)
{
    attr = value;
}

void cons32_clear(void)
{
    int row;

    for (row = 0; row < CONS32_TEXT_ROWS; row++) {
        blank_row(row);
    }
    cursor_x = 0;
    cursor_y = 0;
    sync_cursor();
}

void cons32_console_init(void)
{
    attr = 0x07;
    *CONS32_MODE = 1;
    cons32_clear();
}

void cons32_putc(int c)
{
    if (c == '\n') {
        new_line();
    } else if (c == '\r') {
        cursor_x = 0;
    } else if (c == '\t') {
        cursor_x = (cursor_x + 8) & ~7;
        if (cursor_x >= CONS32_TEXT_COLUMNS) {
            new_line();
        }
    } else if (c == '\b') {
        cursor_x = cursor_x > 0 ? cursor_x - 1 : 0;
    } else {
        int offset = 2 * (cursor_y * CONS32_TEXT_COLUMNS + cursor_x);

        CONS32_TEXT_RAM[offset] = (uint8_t)c;
        CONS32_TEXT_RAM[offset + 1] = attr;
        cursor_x++;
        if (cursor_x >= CONS32_TEXT_COLUMNS) {
            new_line();
        }
    }
    sync_cursor();
}

void cons32_puts(const char *s)
{
    for (; *s != '\0'; s++) {
        cons32_putc((unsigned char)*s);
    }
}

void cons32_goto(int x, int y)
{
    if (x < 0 || x >= CONS32_TEXT_COLUMNS || y < 0 || y >= CONS32_TEXT_ROWS) {
        return;
    }
    cursor_x = x;
    cursor_y = y;
    sync_cursor();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
