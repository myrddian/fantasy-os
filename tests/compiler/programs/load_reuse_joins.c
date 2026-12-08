/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xEA984200
#include "check.h"

/* Joins in the value model (docs/adr/0035-value-model.md#3-the-value-state-table): a value loaded
 * before a join is kept across it only when every path into it has the value and none has
 * stored to it or called anything since. Each function computes a value that a wrong meet would
 * change; the wanted values come from host cc and match a --no-load-reuse build. */

static int g;
static int h;

static void bump_g(void)
{
    g += 10;
}

/* Joins: a value is kept across one only when every path into it has it. */
static int diamond(int k)
{
    int a;

    if (k) {
        a = g + 1;
    } else {
        a = g + 2;
    }
    return a * 10 + g;
}

static int arm_store(int k)
{
    int a = g;

    if (k) {
        g = 5;
    }
    return a * 100 + g;
}

static int arm_call(int k)
{
    int a = g;

    if (k) {
        bump_g();
    }
    return a * 1000 + g;
}

static int arm_other_store(int k)
{
    int a = g;

    if (k) {
        h = 9;
    }
    return a + g + h * 100;
}

/* Only one of the two arms stores through the pointer. */
static int arm_pointer(int *p, int k)
{
    int a = *p;

    if (k) {
        *p = 4;
    } else {
        a += 1;
    }
    return a * 10 + *p + g;
}

static int three_ways(int k)
{
    int a;

    if (k == 0) {
        a = g;
    } else if (k == 1) {
        a = g + 1;
    } else {
        a = g + 2;
        g = a;
    }
    return a * 10 + g;
}

/* A local set in one arm is a new value after the join. */
static int local_phi(int k)
{
    int x = 1;

    if (k) {
        x = 2;
    }
    return x * 100 + (x + g) * 10 + x;
}

static int nested_arms(int k, int m)
{
    int a = g;

    if (k) {
        if (m) {
            g = a + 7;
        }
        a += g;
    }
    return a * 10 + g;
}

/* A loop's back edge carries a store to the next iteration. */
static int loop_store(int n)
{
    int a = g;
    int i;

    for (i = 0; i < n; i++) {
        if (i & 1) {
            g += i;
        }
        a += g;
    }
    return a * 10 + g;
}

static int switch_join(int k)
{
    int a = g;

    switch (k) {
    case 0: a += g; break;
    case 1: g = 4; break;
    case 2: bump_g(); break;
    case 3: a += h; break;
    default: break;
    }
    return a * 100 + g;
}

static int skip_over_store(int k)
{
    int a = g;

    if (k) {
        goto done;
    }
    g = a + 9;
done:
    return a * 10 + g;
}

/* A joined first copy after the group's last use writes the group's temporary, which no other
 * group may share: the loop head forgets g, so the second g is a new first copy joined into the
 * first g's group at the join, while h's group lies between them. */
static int late_first_copy(int c, int n)
{
    int a = g + g + g + g;
    int b;
    int y;

    if (c) {
        b = 1;
    } else {
        while (n) {
            n--;
        }
        y = h;
        b = g;
        b = b + y * h;
    }
    return a + b;
}

int main(void)
{
    g = 2;
    h = 0;
    check((unsigned)diamond(1), 32u);
    check((unsigned)diamond(0), 42u);
    check((unsigned)arm_store(1), 205u);
    check((unsigned)arm_store(0), 505u);
    g = 2;
    check((unsigned)arm_call(1), 2012u);
    g = 2;
    check((unsigned)arm_call(0), 2002u);
    g = 2;
    check((unsigned)arm_other_store(1), 904u);
    g = 2;
    h = 0;
    check((unsigned)arm_other_store(0), 4u);
    g = 3;
    check((unsigned)arm_pointer(&g, 1), 38u);
    check((unsigned)arm_pointer(&g, 0), 58u);
    check((unsigned)arm_pointer(&h, 1), 8u);
    check((unsigned)arm_pointer(&h, 0), 58u);
    g = 2;
    check((unsigned)three_ways(0), 22u);
    check((unsigned)three_ways(1), 32u);
    g = 2;
    check((unsigned)three_ways(2), 44u);
    g = 1;
    check((unsigned)local_phi(0), 121u);
    check((unsigned)local_phi(1), 232u);
    g = 1;
    check((unsigned)nested_arms(0, 0), 11u);
    g = 1;
    check((unsigned)nested_arms(1, 0), 21u);
    g = 1;
    check((unsigned)nested_arms(1, 1), 98u);
    g = 1;
    check((unsigned)loop_store(0), 11u);
    g = 1;
    check((unsigned)loop_store(6), 270u);
    g = 3;
    h = 20;
    check((unsigned)switch_join(0), 603u);
    g = 3;
    h = 20;
    check((unsigned)switch_join(1), 304u);
    g = 3;
    h = 20;
    check((unsigned)switch_join(2), 313u);
    g = 3;
    h = 20;
    check((unsigned)switch_join(3), 2303u);
    g = 3;
    h = 20;
    check((unsigned)switch_join(4), 303u);
    g = 1;
    check((unsigned)skip_over_store(1), 11u);
    g = 1;
    check((unsigned)skip_over_store(0), 20u);
    g = 3;
    h = 5;
    check((unsigned)late_first_copy(0, 0), 40u);
    check((unsigned)late_first_copy(1, 0), 13u);
    check((unsigned)late_first_copy(0, 2), 40u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
