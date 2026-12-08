/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x940FD8E0
// goto and labels (C99 6.8.1, 6.8.6.1, 6.2.3): backward and forward jumps, jumps into and out
// of nested blocks and loops, jumps past a declaration (its initializer does not run), labels
// in their own name space, jumps between switch cases, and a goto state machine. Each function
// records the order it visits places as decimal digits, h = h * 10 + step, so a misplaced jump
// changes the trace. Expected values are derived by hand beside each check.
// There are 14 checks, all matching: (31^14 - 1) / 30 mod 2^32 = 0x940FD8E0 (check.h).
#include "check.h"

static int id(int x)
{
    return x;
}

/* Sum 1..n by a backward goto. */
static int backward(int n)
{
    int s = 0;
    int i = 1;

top:
    if (i > n) {
        goto done;
    }
    s += i;
    i++;
    goto top;
done:
    return s;
}

/* 1, skip 2, 3. */
static int forward(void)
{
    int h = 1;

    goto skip;
    h = h * 10 + 2;
skip:
    h = h * 10 + 3;
    return h;
}

/* Into a nested block past its declaration: y exists but its initializer is skipped. */
static int into_block(int first)
{
    int h = 0;

    if (first) {
        goto inside;
    }
    h = h * 10 + 1;
    {
        int y = 5;

        h = h * 10 + y;
    inside:
        y = 7;
        h = h * 10 + y;
    }
    return h;
}

/* Out of two loops at once from the innermost body. */
static int out_of_loops(void)
{
    int i;
    int j;
    int h = 0;

    for (i = 1; i < 10; i++) {
        for (j = 1; j < 10; j++) {
            if (i * j == 6) {
                goto found;
            }
        }
    }
    return -1;
found:
    h = i * 10 + j;
    return h;
}

/* A label and a variable may share a name. */
static int same_name(void)
{
    int L = 1;

    goto L;
    L = 100;
L:
    L = L * 10 + 2;
    return L;
}

/* goto between the cases of a switch, and to a label inside a case. */
static int across_cases(int x)
{
    int h = 0;

    switch (x) {
    case 1:
        h = h * 10 + 1;
        goto two;
    case 2:
        h = h * 10 + 2;
    two:
        h = h * 10 + 3;
        break;
    case 3:
        h = h * 10 + 4;
        goto out;
    default:
        h = h * 10 + 5;
    }
    h = h * 10 + 6;
out:
    return h;
}

/* A loop body entered at its middle: the jump skips the condition on the first pass. */
static int into_loop(void)
{
    int i = 0;
    int h = 0;

    goto middle;
    while (i < 3) {
        h = h * 10 + 1;
    middle:
        h = h * 10 + 2;
        i++;
    }
    return h;
}

/* States A, B, C as labels: A -> B, B -> A while n is odd else C, C -> end. */
static int machine(int n)
{
    int h = 0;

A:
    h = h * 10 + 1;
    n--;
    goto B;
C:
    h = h * 10 + 3;
    return h;
B:
    h = h * 10 + 2;
    if (n % 2 != 0) {
        goto A;
    }
    goto C;
}

int main(void)
{
    check(backward(id(10)), 55);
    check(backward(id(0)), 0);
    check(forward(), 13);
    check(into_block(id(1)), 7);
    check(into_block(id(0)), 157);
    check(out_of_loops(), 16);
    check(same_name(), 12);
    check(across_cases(id(1)), 136);
    check(across_cases(id(2)), 236);
    check(across_cases(id(3)), 4);
    check(across_cases(id(9)), 56);
    check(into_loop(), 21212);
    check(machine(id(4)), 12123);
    check(machine(id(1)), 123);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
