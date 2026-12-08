/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x32B1A261
// Case ranges, case LO ... HI: (spec/lang/holyc32-v1.md). Classify maps a character class to
// 1..4 and 1000 to 5, else 0; Wide has one unsigned range across 0x80000000; Small has dense
// ranges (a jump table) with fall-through. Each check:
//  1-3   Classify('a'), ('m'), ('z') = 1
//  4-5   Classify('A'), ('Z') = 2
//  6-7   Classify('0'), ('9') = 3
//  8-9   Classify(-5), (-1) = 4
// 10     Classify(1000) = 5
// 11-14  Classify('`'), ('{'), ('@'), (0) = 0: one below 'a', one above 'z', one below 'A', 0
// 15     Classify(-6) = 0
// 16-19  Wide(0x7FFFFFFE), (0x80000001) = 1; Wide(0x7FFFFFFD), (0x80000002) = 0
// 20-25  Small(0..5): 0...1 adds 1 and falls into 2...3, which adds 10; 4 adds 100;
//        5 is default 1000:  Small(0) = 11, Small(1) = 11, Small(2) = 10, Small(3) = 10,
//        Small(4) = 100, Small(5) = 1000
// 26     Tight(3) with 1...5 written without spaces = 7
// 27     Tight(6) = 0
// 27 checks, all matching: hash (31^27 - 1) / 30 mod 2^32.
#include "check.h"

I32 Classify(I32 c)
{
    switch (c) {
    case 'a' ... 'z':
        return 1;
    case 'A' ... 'Z':
        return 2;
    case '0' ... '9':
        return 3;
    case -5 ... -1:
        return 4;
    case 1000:
        return 5;
    default:
        return 0;
    }
}

I32 Wide(U32 v)
{
    switch (v) {
    case 0x7FFFFFFE ... 0x80000001:
        return 1;
    }
    return 0;
}

I32 Small(I32 v)
{
    I32 r = 0;

    switch (v) {
    case 0 ... 1:
        r += 1;
    case 2 ... 3:
        r += 10;
        break;
    case 4:
        r += 100;
        break;
    default:
        r += 1000;
    }
    return r;
}

I32 Tight(I32 v)
{
    switch (v) {
    case 1...5:
        return 7;
    }
    return 0;
}

I32 main()
{
    check(Classify('a'), 1);
    check(Classify('m'), 1);
    check(Classify('z'), 1);
    check(Classify('A'), 2);
    check(Classify('Z'), 2);
    check(Classify('0'), 3);
    check(Classify('9'), 3);
    check(Classify(-5), 4);
    check(Classify(-1), 4);
    check(Classify(1000), 5);
    check(Classify('`'), 0);
    check(Classify('{'), 0);
    check(Classify('@'), 0);
    check(Classify(0), 0);
    check(Classify(-6), 0);
    check(Wide(0x7FFFFFFE), 1);
    check(Wide(0x80000001), 1);
    check(Wide(0x7FFFFFFD), 0);
    check(Wide(0x80000002), 0);
    check(Small(0), 11);
    check(Small(1), 11);
    check(Small(2), 10);
    check(Small(3), 10);
    check(Small(4), 100);
    check(Small(5), 1000);
    check(Tight(3), 7);
    check(Tight(6), 0);
    return check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
