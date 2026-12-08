/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2718B0A0
// Loop-invariant code motion (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 3)
// against host cc: each check's want is what host cc gives for these functions. Under --ssa the
// load of gv in each loop's header is read once before the loop; the old path reads it on every
// test. Both must count the same. A division by zero in a loop that never runs must not trap.
// There are 10 checks, all matching: (31^10 - 1) / 30 mod 2^32 = 0x2718B0A0 (check.h).
#include "check.h"

int one = 1;
int gv;
int gh;

/* Loop-invariant code motion: a load of gv in a loop's header leaves the loop, through a new
 * preheader after a join, and out of an inner loop; a loop with a goto cycle keeps it; a division
 * by zero in a loop that never runs must not trap, and one in a do-while's header moves. */
static int count_to_gv(int c)
{
    int i = 0;

    if (c)
        gh = 1;
    while (i < gv)
        i++;
    return i;
}

static int nested_count(int n)
{
    int s = 0;
    int i;
    int j;

    for (i = 0; i < n; i++)
        for (j = 0; j < gv; j++)
            s++;
    return s;
}

static int goto_cycle(int n)
{
    int i = 0;

    while (i < gv) {
        if (n & 1)
            goto b;
    a:
        i++;
        if (n & 2)
            continue;
    b:
        i += 2;
        if ((n & 4) && i < 4)
            goto a;
    }
    return i;
}

static int zero_trip(int n, int d)
{
    int s = 0;
    int i;

    for (i = 0; i < n; i++)
        s += 100 / d;
    return s;
}

/* The body may read p only on a taken iteration. */
static int body_load(int n, const int *p)
{
    int sum = 0;

    while (n-- > 0)
        sum += *p;
    return sum;
}

static int header_divide(int n, int d)
{
    int s = 0;

    do {
        s += 100 / d;
    } while (--n > 0);
    return s;
}

int main(void)
{
    gv = 5;
    check((unsigned)count_to_gv(one), 5u);
    check((unsigned)count_to_gv(0), 5u);
    check((unsigned)nested_count(3), 15u);
    check((unsigned)goto_cycle(5), 5u);
    check((unsigned)goto_cycle(4), 6u);
    check((unsigned)goto_cycle(2), 5u);
    check((unsigned)zero_trip(0, 0), 0u);
    check((unsigned)header_divide(3, 7), 42u);
    check((unsigned)body_load(0, 0), 0u);
    check((unsigned)body_load(3, &gv), 15u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
