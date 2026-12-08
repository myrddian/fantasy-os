/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x1D03
// screen: line 11
// screen: line 39
// screen: end
// 40 lines "line 0" to "line 39" then "end" without a newline: the 41st line scrolls the screen
// once more than it has rows (30), so row 0 holds line 11 and row 29 holds "end". The cursor is
// at x = 3, y = 29, so CURSOR reads 0x1D03 and main returns it. Text RAM row 0 begins
// "line 11": the character at column 5 is '1' (byte offset 10) and its attribute is 7.
#include <cons32.h>

int main(void)
{
    int i;

    for (i = 0; i < 40; i++) {
        Print("line %d\n", i);
    }
    Print("end");
    if (CONS32_TEXT_RAM[10] != '1' || CONS32_TEXT_RAM[11] != 7 || CONS32_TEXT_RAM[0] != 'l') {
        return 1;
    }
    return (int)*CONS32_CURSOR;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
