/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2382A9C0
// HolyC32 type names and class (spec/lang/holyc32-v1.md). Each check's expected value:
//  1-7   sizeof U8, I8, U16, I16, U32, I32, Bool: 1 1 2 2 4 4 1
//  8     sizeof(U0 *) is 4
//  9     class Point {I16 x; I16 y;} is 4 bytes
//  10    class Rec {U8 tag; U32 value; Bool ok;}: tag 0, value 4, ok 8, size 12
//  11    U8 255 + 1 stored back wraps to 0
//  12    I8 127 + 1 stored back is -128 = 0xFFFFFF80
//  13    U16 65535 + 1 wraps to 0
//  14    I16 32767 + 1 is -32768 = 0xFFFF8000
//  15    U32 0 - 1 is 0xFFFFFFFF
//  16    I32 -5 / 2 truncates to -2 = 0xFFFFFFFE
//  17    Bool from 42 is 1
//  18    I8 from 200 is -56 = 0xFFFFFFC8
//  19    U8 200 > 100 is 1 (promoted, compared as int)
//  20    U32 0x80000000 > 1 is 1 (unsigned)
//  21    I32 0x80000000 < 1 is 1 (signed: INT_MIN)
//  22    U16 0x8000 >> 15 is 1 (zero-extended)
//  23    I16 0x8000 >> 15 is -1 = 0xFFFFFFFF (sign-extended)
//  24    p.x * p.y = 3 * -4 = -12 = 0xFFFFFFF4
//  25    Fill(&r, 7, 9): tag + value = 16
//  26    r.ok from 9 is 1
//  27    Fill(&r, 1, 0): r.ok is 0
//  28    a U0 * round trip compares equal: 1
// 28 checks, all matching: hash (31^28 - 1) / 30 mod 2^32.
#include "check.h"

class Point {
    I16 x;
    I16 y;
};

class Rec {
    U8 tag;
    U32 value;
    Bool ok;
};

U0 Fill(class Rec *r, U8 tag, U32 v)
{
    r->tag = tag;
    r->value = v;
    r->ok = v;
}

U0 Nothing()
{
}

I32 main()
{
    U8 a = 255;
    I8 b = 127;
    U16 c = 65535;
    I16 d = 32767;
    U32 e = 0;
    I32 f = -5;
    Bool g = 42;
    I8 h = 200;
    U8 k = 200;
    U32 big = 0x80000000;
    I32 neg = 0x80000000;
    U16 uh = 0x8000;
    I16 sh = 0x8000;
    class Point p;
    class Rec r;
    U0 *vp = &r;

    check(sizeof(U8), 1);
    check(sizeof(I8), 1);
    check(sizeof(U16), 2);
    check(sizeof(I16), 2);
    check(sizeof(U32), 4);
    check(sizeof(I32), 4);
    check(sizeof(Bool), 1);
    check(sizeof(U0 *), 4);
    check(sizeof(class Point), 4);
    check(sizeof(class Rec), 12);
    a = a + 1;
    b = b + 1;
    c++;
    d++;
    e--;
    check(a, 0);
    check(b, 0xFFFFFF80);
    check(c, 0);
    check(d, 0xFFFF8000);
    check(e, 0xFFFFFFFF);
    check(f / 2, 0xFFFFFFFE);
    check(g, 1);
    check(h, 0xFFFFFFC8);
    check(k > 100, 1);
    check(big > 1, 1);
    check(neg < 1, 1);
    check(uh >> 15, 1);
    check(sh >> 15, 0xFFFFFFFF);
    p.x = 3;
    p.y = -4;
    check(p.x * p.y, 0xFFFFFFF4);
    Fill(&r, 7, 9);
    check(r.tag + r.value, 16);
    check(r.ok, 1);
    Fill(&r, 1, 0);
    check(r.ok, 0);
    Nothing();
    check((class Rec *)vp == &r, 1);
    return check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
