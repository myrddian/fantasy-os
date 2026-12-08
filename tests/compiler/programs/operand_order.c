/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xA9C672A0
#include "check.h"

/* Two-operand operations whose first operand is a leaf (a variable or a constant) and whose second
 * is computed. The SSA path keeps the computed value on the stack and pushes the leaf after it,
 * then swaps the two, reverses the compare or leaves a commutative operation as it is
 * (compiler/ssa_sched.c). Each expected value is the plain C99 result. */
struct node {
    int pad[29];
    int field;
};

static int sink;
static unsigned usink;

static int twice(int a, int b)
{
    return a * 2 + b;
}

static int sub(int a, int b)
{
    return a - (b << 2);
}

static int div_(int a, int b)
{
    return a / (b + 1);
}

static int mod_(int a, int b)
{
    return a % (b + 3);
}

static int shl(int a, int b)
{
    return a << (b & 7);
}

static int sar(int a, int b)
{
    return a >> (b & 7);
}

static unsigned shr(unsigned a, unsigned b)
{
    return a >> (b & 7u);
}

static int lt(int a, int b)
{
    return a < (b << 1);
}

static int gt(int a, int b)
{
    return a > (b << 1);
}

static int le(int a, int b)
{
    return a <= (b << 1);
}

static int ge(int a, int b)
{
    return a >= (b << 1);
}

static int ult(unsigned a, unsigned b)
{
    return a < (b << 1);
}

static int ugt(unsigned a, unsigned b)
{
    return a > (b << 1);
}

static int const_sub(int a)
{
    return 100 - (a * 3);
}

static int const_lt(int a)
{
    return 7 < (a ^ 3);
}

static int const_ult(unsigned a)
{
    return 7u < (a ^ 3u);
}

static int commutes(int a, int b)
{
    return (a + 1) + ((b * 5) & (a | 9)) + (a == (b - 2));
}

static int call_leaf(int a, int b)
{
    return twice(a, b + 4);
}

static void store(struct node *p, int v)
{
    p->field = v;
    p->pad[3] = 7;
}

/* a is used after b's value is made, so it is no temporary of its own. */
static int later_leaf(int a, int b)
{
    int t = (b << 3) - a;

    return a - t;
}

/* Folded by the function's peephole pass before the lift: 9 < x and x < 11. */
static int at_least(unsigned x)
{
    if (x >= 10u) {
        return 1;
    }
    return 0;
}

static int at_most(unsigned x)
{
    if (x <= 10u) {
        return 1;
    }
    return 0;
}

static int in_loop(int n)
{
    int s = 0;
    int i;

    for (i = 0; i < n; i++) {
        s = s - (i * i);
        if (s < (i << 2)) {
            s = 3 - s;
        }
    }
    return s;
}

int main(void)
{
    struct node n;

    check((unsigned)sub(10, 3), (unsigned)-2);
    check((unsigned)sub(-10, -3), 2u);
    check((unsigned)div_(-17, 2), (unsigned)-5);
    check((unsigned)div_(17, 3), 4u);
    check((unsigned)mod_(-17, 2), (unsigned)-2);
    check((unsigned)mod_(17, 1), 1u);
    check((unsigned)shl(3, 4), 48u);
    check((unsigned)sar(-64, 3), (unsigned)-8);
    check(shr(0x80000000u, 3), 0x10000000u);
    check((unsigned)lt(5, 3), 1u);
    check((unsigned)lt(6, 3), 0u);
    check((unsigned)lt(-1, 0), 1u);
    check((unsigned)gt(7, 3), 1u);
    check((unsigned)gt(6, 3), 0u);
    check((unsigned)gt(0, -1), 1u);
    check((unsigned)le(6, 3), 1u);
    check((unsigned)le(7, 3), 0u);
    check((unsigned)ge(6, 3), 1u);
    check((unsigned)ge(5, 3), 0u);
    check((unsigned)ult(5u, 3u), 1u);
    check((unsigned)ult(0xFFFFFFFFu, 3u), 0u);
    check((unsigned)ugt(7u, 3u), 1u);
    check((unsigned)ugt(6u, 0x80000000u), 1u);
    check((unsigned)const_sub(7), 79u);
    check((unsigned)const_lt(1), 0u);
    check((unsigned)const_lt(12), 1u);
    check((unsigned)const_lt(-1), 0u);
    check((unsigned)const_ult(0xFFFFFFFFu), 1u);
    check((unsigned)const_ult(4u), 0u);
    check((unsigned)commutes(4, 6), 5u + 12u + 1u);
    check((unsigned)call_leaf(3, 5), 15u);
    n.field = 0;
    n.pad[3] = 0;
    store(&n, -9);
    check((unsigned)n.field, (unsigned)-9);
    check((unsigned)n.pad[3], 7u);
    check((unsigned)later_leaf(5, 2), (unsigned)-6);
    check((unsigned)at_least(9u), 0u);
    check((unsigned)at_least(10u), 1u);
    check((unsigned)at_least(0xFFFFFFFFu), 1u);
    check((unsigned)at_most(10u), 1u);
    check((unsigned)at_most(11u), 0u);
    check((unsigned)at_most(0u), 1u);
    check((unsigned)in_loop(6), 18u);
    sink = in_loop(5);
    usink = (unsigned)sink;
    check(usink, 10u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
