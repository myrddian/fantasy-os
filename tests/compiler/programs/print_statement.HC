/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7
// screen: Hello, HolyC32!
// screen: 6 * 7 = 42
// screen: abc-x 255
// screen: done
// A bare string statement is Print("...", args) (spec/lang/holyc32-v1.md). Print is declared
// implicitly: this file includes no header. Each statement's text, by Print's formats:
//   "Hello, HolyC32!\n"                   -> Hello, HolyC32!
//   "%d * %d = %d\n", n, 7, n * 7         -> 6 * 7 = 42
//   "%s-%c %u\n", "abc", 'x', 255         -> abc-x 255
//   "do" "ne\n" (adjacent literals join)  -> done
// main returns 7.
I32 main()
{
    I32 n = 6;

    "Hello, HolyC32!\n";
    "%d * %d = %d\n", n, 7, n * 7;
    "%s-%c %u\n", "abc", 'x', 255;
    "do" "ne\n";
    return 7;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
