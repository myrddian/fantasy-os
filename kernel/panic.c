/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "cons32.h"
#include "vcon.h"

#include <string.h>

/* Stopping the machine. Both calls disable interrupts first, so nothing runs after them. */

#define PANIC_ATTR 0x07
#define ROW_BYTES (CONS32_TEXT_COLUMNS * 2)

void __cc_halt(unsigned status); /* HALT with status as TOS, supplied by the code generator */

void kernel_halt(uint32_t tos)
{
    __builtin_di();
    __cc_halt(tos);
}

/* Panic writes text RAM directly, at the CURSOR register, which shows the shown console's
 * cursor, and trusts no console state. Output past the last row scrolls the screen. */
static void panic_new_line(uint32_t *x, uint32_t *y)
{
    uint8_t *screen = (uint8_t *)CONS32_TEXT_RAM;
    uint32_t i;

    *x = 0;
    if (*y + 1 < CONS32_TEXT_ROWS) {
        (*y)++;
        return;
    }
    memmove(screen, screen + ROW_BYTES, ROW_BYTES * (CONS32_TEXT_ROWS - 1));
    for (i = 0; i < ROW_BYTES; i += 2) {
        screen[ROW_BYTES * (CONS32_TEXT_ROWS - 1) + i] = ' ';
        screen[ROW_BYTES * (CONS32_TEXT_ROWS - 1) + i + 1] = PANIC_ATTR;
    }
}

static void panic_puts(const char *s)
{
    uint32_t cursor = *CONS32_CURSOR;
    uint32_t x = cursor & 255u;
    uint32_t y = (cursor >> 8) & 255u;

    if (x >= CONS32_TEXT_COLUMNS || y >= CONS32_TEXT_ROWS) {
        x = 0;
        y = 0;
    }
    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            panic_new_line(&x, &y);
            continue;
        }
        CONS32_TEXT_RAM[ROW_BYTES * y + 2 * x] = (uint8_t)*s;
        CONS32_TEXT_RAM[ROW_BYTES * y + 2 * x + 1] = PANIC_ATTR;
        if (++x == CONS32_TEXT_COLUMNS) {
            panic_new_line(&x, &y);
        }
    }
    *CONS32_CURSOR = x | (y << 8);
}

/* Prints "PANIC: message" and halts with TOS 50414E43. */
void Panic(const char *message)
{
    __builtin_di();
#if __CONS32_PROFILE__
    vcon_seq_panic_stop();
#endif
    panic_puts("PANIC: ");
    panic_puts(message);
    panic_puts("\n");
    __cc_halt(PANIC_TOS);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
