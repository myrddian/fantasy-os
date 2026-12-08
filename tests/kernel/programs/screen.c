/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* SCREEN, for the console call tests: it clears the screen, puts an X at column 10 of row 5
 * and a Z in the last cell, tries cells and cursor positions off the screen, which change
 * nothing, then prints at column 3 of row 7 the size and the attribute it reads back from the
 * X's cell. */

#define DEVICES 0xF0000000u

int main(void)
{
    int32_t w = 0;
    int32_t h = 0;

    ConClear();
    ConPutAt(10, 5, 'X', 0x1F);
    ConPutAt(79, 29, 'Z', 0x07);
    ConPutAt(80, 0, 'Q', 0x07);
    ConPutAt(-1, 0, 'Q', 0x07);
    ConPutAt(0, 30, 'Q', 0x07);
    ConGoto(3, 7);
    ConGoto(80, 1);
    ConGoto(0, -1);
    ConSize(NULL, NULL);
    ConSize((int32_t *)DEVICES, (int32_t *)DEVICES);
    ConSize(&w, &h);
    cons32_print("here %d %d %02x\n", w, h, CONS32_TEXT_RAM[2 * (5 * 80 + 10) + 1]);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
