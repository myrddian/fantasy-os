/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x686FFE01
// cc: --no-stack-locals
// asm-seq: LDL -8 | SUB
// asm-seq: LIT 3 | LDL -4 | ULT | LIT 0 | EQ
// asm-seq: CALL __S8_note | LIT 0 | EQ
// asm-seq-not: LIT 0 | JZ
#include "check.h"

/* Conditions compile as jumps: &&, || and ! never build a 0 or 1 that is then tested, a != b
 * branches on a - b, and the operands still run left to right with short circuits. */
static int trail;

static int note(int digit, int value)
{
    trail = trail * 10 + digit;
    return value;
}

static int both(int a, int b)
{
    if (note(1, a) && note(2, b)) {
        return 1;
    }
    return 0;
}

static int either(int a, int b)
{
    if (note(1, a) || note(2, b)) {
        return 1;
    }
    return 0;
}

static int mixed(int a, int b, int c)
{
    if ((note(1, a) || note(2, b)) && !note(3, c)) {
        return 1;
    }
    return 0;
}

static int not_both(int a, int b)
{
    while (!(note(1, a) && note(2, b))) {
        return 1;
    }
    return 0;
}

static int differ(unsigned a, unsigned b)
{
    if (a != b) {
        return 1;
    }
    return 0;
}

static int same_or_zero(int a, int b)
{
    if (a == b || a == 0) {
        return 7;
    }
    return 9;
}

static int signed_order(int a, int b)
{
    if (a > b && !(a <= 0)) {
        return 1;
    }
    return 0;
}

static int unsigned_order(unsigned a, unsigned b)
{
    if (a > b || !(a >= 4u)) {
        return 1;
    }
    return 0;
}

/* An if that only jumps branches to the jump's target when its condition holds. */
static int first_match(const int *v, int n, int want)
{
    int i;

    for (i = 0; i < n; i++) {
        if (v[i] == want || (v[i] < 0 && note(5, 1))) {
            break;
        }
        if (v[i] != 7) {
            continue;
        }
        trail = trail * 10 + 7;
    }
    return i;
}

static int run(int (*f)(int, int), int a, int b, int *path)
{
    int r;

    trail = 0;
    r = f(a, b);
    *path = trail;
    return r;
}

int main(void)
{
    static const int list[5] = {1, 7, 2, 3, -4};
    int path;

    check((unsigned)run(both, 0, 1, &path), 0u);
    check((unsigned)path, 1u);
    check((unsigned)run(both, 3, 0, &path), 0u);
    check((unsigned)path, 12u);
    check((unsigned)run(both, 3, -1, &path), 1u);
    check((unsigned)run(either, 5, 0, &path), 1u);
    check((unsigned)path, 1u);
    check((unsigned)run(either, 0, 0, &path), 0u);
    check((unsigned)path, 12u);
    check((unsigned)run(not_both, 1, 0, &path), 1u);
    check((unsigned)path, 12u);
    check((unsigned)run(not_both, 1, 1, &path), 0u);
    trail = 0;
    check((unsigned)mixed(0, 1, 0), 1u);
    check((unsigned)trail, 123u);
    trail = 0;
    check((unsigned)mixed(1, 1, 4), 0u);
    check((unsigned)trail, 13u);
    trail = 0;
    check((unsigned)mixed(0, 0, 0), 0u);
    check((unsigned)trail, 12u);
    check((unsigned)differ(0x80000000u, 0u), 1u);
    check((unsigned)differ(5u, 5u), 0u);
    check((unsigned)same_or_zero(4, 4), 7u);
    check((unsigned)same_or_zero(0, 3), 7u);
    check((unsigned)same_or_zero(2, 3), 9u);
    check((unsigned)signed_order(-1, -2), 0u);
    check((unsigned)signed_order(3, -2), 1u);
    check((unsigned)signed_order(-2, 3), 0u);
    check((unsigned)unsigned_order(0xFFFFFFFFu, 1u), 1u);
    check((unsigned)unsigned_order(3u, 9u), 1u);
    check((unsigned)unsigned_order(4u, 9u), 0u);
    trail = 0;
    check((unsigned)first_match(list, 5, 3), 3u);
    check((unsigned)trail, 7u);
    trail = 0;
    check((unsigned)first_match(list, 5, 9), 4u);
    check((unsigned)trail, 75u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
