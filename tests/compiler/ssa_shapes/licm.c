/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Loop-invariant code motion (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 3),
// checked by run_ssa.sh. `// ssa-report: FUNC TEXT` needs a --ssa-report line of FUNC that ends
// with TEXT: "hoisted H" counts the operations moved, and "licm OBJECT" names a load moved.
// A tracked load in a loop's header that nothing in the loop clobbers moves to the preheader, which
// is made when the header has two outside predecessors; a __shared load, a load the loop stores
// to or calls past, everything in a loop with a goto cycle, and a division in a loop that may run
// zero times all stay. A division in a do-while's header runs on every entry and moves.
// ssa-report: invariant_global_in_loop licm g
// ssa-report: invariant_global_in_loop hoisted 1
// ssa-count: invariant_global_in_loop.opt 1 LOAD.tracked
// ssa-report: join_then_loop licm g
// ssa-report: nested_loops licm g
// ssa-report: fresh_poll_loop hoisted 0
// ssa-count: fresh_poll_loop.opt 1 LOAD.fresh
// ssa-report: store_in_loop hoisted 0
// ssa-report: call_in_loop hoisted 0
// ssa-report: irreducible_goto hoisted 0
// ssa-report: zero_trip_division hoisted 0
// ssa-count: zero_trip_division.opt 1 DIV
// ssa-report: header_division hoisted 1

int g;
int h;
__shared int flag;

void bump(void)
{
    h++;
}

int invariant_global_in_loop(void)
{
    int i = 0;

    while (i < g)
        i++;
    return i;
}

int join_then_loop(int c)
{
    int i = 0;

    if (c)
        h = 1;
    while (i < g)
        i++;
    return i;
}

int nested_loops(int n)
{
    int s = 0;
    int i;
    int j;

    for (i = 0; i < n; i++)
        for (j = 0; j < g; j++)
            s++;
    return s;
}

void fresh_poll_loop(void)
{
    while (!flag)
        ;
}

int store_in_loop(void)
{
    int i = 0;

    while (i < g) {
        i++;
        g = g - 1;
    }
    return i;
}

int call_in_loop(void)
{
    int i = 0;

    while (i < g) {
        i++;
        bump();
    }
    return i;
}

int irreducible_goto(int n)
{
    int i = 0;

    while (i < g) {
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

int zero_trip_division(int n, int d)
{
    int s = 0;
    int i;

    for (i = 0; i < n; i++)
        s += 100 / d;
    return s;
}

int header_division(int n, int d)
{
    int s = 0;

    do {
        s += 100 / d;
    } while (--n > 0);
    return s;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
