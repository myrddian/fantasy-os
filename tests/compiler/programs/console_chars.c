/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0
// screen: 01234567890123456789012345678901234567890123456789012345678901234567890123456789
// screen: 01234   B
// screen: Xbc
// screen: ac
// 85 digits '0'..'9' repeating fill row 0 (80 of them) and wrap, leaving "01234" on row 1.
// A tab at column 5 moves to column 8, so "B" follows three spaces. '\r' returns to column 0 and
// the next character overwrites: "abc\rX" leaves "Xbc". '\b' backs up one column: "ab\bc"
// leaves "ac".
#include <cons32.h>

int main(void)
{
    int i;

    for (i = 0; i < 85; i++) {
        cons32_putc('0' + i % 10);
    }
    cons32_puts("\tB\n");
    cons32_puts("abc\rX\n");
    cons32_puts("ab\bc\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
