/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Value reuse across joins (docs/adr/0035-value-model.md#3-the-value-state-table), checked by
// run_load_reuse.sh like shapes.c: a value available on every path into a join is still held
// after it, and one that any path lacks, stores to or calls over is loaded again.
// loads: diamond_both_load 2 3
// loads: diamond_one_arm_store 2 2
// loads: join_after_call_in_arm 2 2
// loads: loaded_before_diamond 3 5
// loads: store_in_one_arm_before 1 3
// loads: join_of_three 3 4
// loads: loop_header_forgets 2 2
// loads: early_return 2 2

int g;
int h;

void touch(void)
{
    g++;
}

/* Both arms read g, so the join has it however control got there. */
int diamond_both_load(int k)
{
    int a;

    if (k) {
        a = g + 1;
    } else {
        a = g + 2;
    }
    return a + g;
}

/* One arm stores g, so the read after the join is a new one. */
int diamond_one_arm_store(int k)
{
    int a = g;

    if (k) {
        g = 5;
    }
    return a + g;
}

/* One arm calls, and a call may change g. */
int join_after_call_in_arm(int k)
{
    int a = g;

    if (k) {
        touch();
    }
    return a + g;
}

/* Read before the branch, untouched by both arms: loaded once. */
int loaded_before_diamond(int k)
{
    int a = g;

    if (k) {
        a += h;
    } else {
        a -= h;
    }
    return a + g + g;
}

/* A store to h leaves g alone. */
int store_in_one_arm_before(int k)
{
    int a = g;

    if (k) {
        h = 1;
    }
    return a + g + g;
}

/* Three arms meet: g is read in each, and again after. */
int join_of_three(int k)
{
    int a;

    if (k == 0) {
        a = g;
    } else if (k == 1) {
        a = g + 1;
    } else {
        a = g + 2;
    }
    return a + g;
}

/* A loop head has a back edge, which this phase counts as knowing nothing. */
int loop_header_forgets(int n)
{
    int a = g;
    int i;

    for (i = 0; i < n; i++) {
        a += g;
    }
    return a;
}

/* An early return: the later reads run only when it is not taken, so they count half and do not
 * pay for holding g. */
int early_return(int k)
{
    int a = g;

    if (k) {
        return 0;
    }
    return a + g;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
