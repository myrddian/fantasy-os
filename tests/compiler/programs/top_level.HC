/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x12D689
// with: units/top_level_b.HC
// screen: first
// screen: second
// Top-level statements run before main, file by file in command-line order
// (spec/lang/holyc32-v1.md#program-start). Step appends a decimal digit to trace:
//   this file:   Step(1), prints "first", Step(2) and Step(3) from a loop
//   top_level_b: Step(4), prints "second", Step(5) from a record-returning call, Step(6) after a
//                record assignment
//   main:        Step(9)
// trace = 1234569 = 0x12D689.
I32 trace;

I32 Step(I32 d)
{
    trace = trace * 10 + d;
    return d;
}

Step(1);
"first\n";
for (I32 k = 2; k <= 3; k++)
    Step(k);

I32 main()
{
    Step(9);
    return trace;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
