/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xEDEB4321
// Default arguments in any position (spec/lang/holyc32-v1.md). F(a = 1, b = 20, c = 300) sums
// its parameters; H(x, y = 2, z = 3) is x * 100 + y * 10 + z. Each check:
//  1  F(4, , 6)  = 4 + 20 + 6      = 30
//  2  F()        = 1 + 20 + 300    = 321
//  3  F(, , 9)   = 1 + 20 + 9      = 30
//  4  F(7)       = 7 + 20 + 300    = 327
//  5  F(7, 8)    = 7 + 8 + 300     = 315
//  6  F(, 5)     = 1 + 5 + 300     = 306
//  7  G(3)       = 3 * 5           = 15
//  8  G(3, 4)    = 3 * 4           = 12
//  9  H(1, , 9)  = 100 + 20 + 9    = 129
// 10  H(4)       = 400 + 20 + 3    = 423
// 11  Name()[0]  = 'd'             = 100 (a string default)
// 12  Name("xy")[1] = 'y'          = 121
// 13  K(2) through the prototype's default b = 9: 2 * 10 + 9 = 29
// 14  LaterK() calls K(3) after K's definition, which repeats no default: 3 * 10 + 9 = 39
// 15  S(-1) narrows the default 0x1FF to U8: -1 + 255 = 254
// 15 checks, all matching: hash (31^15 - 1) / 30 mod 2^32.
#include "check.h"

I32 F(I32 a = 1, I32 b = 20, I32 c = 300)
{
    return a + b + c;
}

I32 G(I32 a, I32 b = 5)
{
    return a * b;
}

I32 H(I32 x, I32 y = 2, I32 z = 3)
{
    return x * 100 + y * 10 + z;
}

U8 *Name(U8 *s = "dflt")
{
    return s;
}

I32 S(I32 a, U8 b = 0x1FF)
{
    return a + b;
}

I32 K(I32 a, I32 b = 9);

I32 Early()
{
    return K(2);
}

I32 K(I32 a, I32 b)
{
    return a * 10 + b;
}

I32 LaterK()
{
    return K(3);
}

I32 main()
{
    check(F(4, , 6), 30);
    check(F(), 321);
    check(F(, , 9), 30);
    check(F(7), 327);
    check(F(7, 8), 315);
    check(F(, 5), 306);
    check(G(3), 15);
    check(G(3, 4), 12);
    check(H(1, , 9), 129);
    check(H(4), 423);
    check(Name()[0], 100);
    check(Name("xy")[1], 121);
    check(Early(), 29);
    check(LaterK(), 39);
    check(S(-1), 254);
    return check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
