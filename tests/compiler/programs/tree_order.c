/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xB26342E1
#include "check.h"

/* Operations whose leaves (a variable or a constant) come before a computed operand, in calls of
 * three and four words, in nested non-commutative operations, in stores, across calls and in a
 * loop. The SSA path pushes such a leaf early, where the computed operand's tree starts, so the
 * operation takes all of them in place (compiler/ssa_settle.c). Each expected value is the plain
 * C99 result. */
static int table[8];

static int mix3(int a, int b, int c)
{
    return a * 1000 + b * 31 + c;
}

static int mix4(int a, int b, int c, int d)
{
    return a * 1000 + b * 100 + c * 10 + d;
}

static int twice(int a)
{
    return a * 2;
}

static int three(int a, int x)
{
    return mix3(1, a, x << 2);
}

static int between(int a, int x)
{
    return mix3(x >> 1, a, x << 2);
}

static int four(int a, int b)
{
    return mix4(1, 2, a, b + 1);
}

static int nested(int a, int b)
{
    return 7 - (b - (a << 2));
}

static int deeper(int a, int b, int c)
{
    return c - (b / (a - (c << 1)));
}

static void store(int a, int b)
{
    table[a] = b - (a << 3);
}

static int over_call(int a)
{
    return 5 - twice(a + 1);
}

static int call_in_call(int a, int b)
{
    return mix3(b, 9, twice(a - b));
}

static int divides(int a)
{
    return 1000 / (a + 1) - 1000 % (a + 3);
}

static int compares(int a, unsigned u)
{
    return (10 <= (a << 1)) * 2 + (5u < (u << 1));
}

static int in_loop(int n)
{
    int acc = 100;
    int i;

    for (i = 0; i < n; i++) {
        acc = acc - mix3(i, 2, acc << 1);
    }
    return acc;
}

int main(void)
{
    check((unsigned)three(5, 3), 1167u);
    check((unsigned)three(-2, 7), 966u);
    check((unsigned)between(5, 9), 4191u);
    check((unsigned)between(0, -4), (unsigned)-2016);
    check((unsigned)four(3, 4), 1235u);
    check((unsigned)nested(3, 20), (unsigned)-1);
    check((unsigned)nested(-1, 2), 1u);
    check((unsigned)deeper(9, 30, 2), (unsigned)-4);
    check((unsigned)deeper(1, 7, 5), 5u);
    store(2, 5);
    store(5, 100);
    check((unsigned)table[2], (unsigned)-11);
    check((unsigned)table[5], 60u);
    check((unsigned)over_call(3), (unsigned)-3);
    check((unsigned)call_in_call(10, 4), 4291u);
    check((unsigned)divides(4), 194u);
    check((unsigned)divides(9), 96u);
    check((unsigned)compares(5, 3u), 3u);
    check((unsigned)compares(4, 2u), 0u);
    check((unsigned)in_loop(3), (unsigned)-1162);
    check((unsigned)in_loop(0), 100u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
