/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x15
// screen:    42|42   |ff|A|str
// screen:    -7|-0042|4294967295|deadbeef
// screen: A   |  ab|ab   |100%
// screen: -2147483648|(null)|000
// screen: %q|7
// Print's results, derived from the format rules, not from the output.
// Line 1: %5d of 42 is three spaces and 42, %-5d is 42 and three spaces, 255 is ff.
// The line has 5 + 1 + 5 + 1 + 2 + 1 + 1 + 1 + 3 = 20 characters, and the newline makes 21 = 0x15,
// which main returns.
// Line 2: %5d of -7, %05d of -42 puts the zeros after the sign, %u of 0xFFFFFFFF, %x of 0xDEADBEEF.
// Line 3: %-4c, %4s, %-5s and %% of 100.
// Line 4: the most negative int has no positive twin, and a null %s prints (null). %05s ignores 0.
// Line 5: an unknown conversion prints as written.
#include <cons32.h>

int main(void)
{
    int n = Print("%5d|%-5d|%x|%c|%s\n", 42, 42, 255, 'A', "str");

    Print("%5d|%05d|%u|%x\n", -7, -42, 0xFFFFFFFFu, 0xDEADBEEFu);
    Print("%-4c|%4s|%-5s|%d%%\n", 'A', "ab", "ab", 100);
    Print("%d|%s|%03d\n", -2147483647 - 1, (char *)0, 0);
    Print("%q|%d\n", 7);
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
