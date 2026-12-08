/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x000E8FC1
// Values live across calls on the SSA path (ssa_alloc_calls.c, ssa_cost.c) against host cc, on
// every path: run_ssa.sh repeats it under --ssa. A value held across a call whose words pass the
// buffer only above the callers' words (across_window), one held across a call whose own
// words fill the buffer, outside any loop (once_deep), and the address of a local array held
// across such calls in a loop, which the SSA path makes again at each use (address_deep), and a
// value held across a call of the function to itself, which goes to the frame (self_loop). The
// same shapes are checked for their code in ssa_shapes/calls.c. Wants from host cc. There are 5
// checks, all matching: (31^5 - 1) / 30 = 0xE8FC1 (check.h).
#include "check.h"

int one = 1;
int g = 7;
int h;
int t[60];
int *kept;

static void keep(int *p)
{
    kept = p;
}

static int mid_callee(int k)
{
    return t[0] + (t[1] + (t[2] + (t[3] + (t[4] + (t[5] + (t[6] + (t[7] + (t[8] + (t[9] + (
           t[10] + (t[11] + (t[12] + (t[13] + (t[14] + (t[15] + (t[16] + (t[17] + (t[18] + (
           t[19] + (t[20] + (t[21] + (t[22] + (t[23] + (t[24] + (t[25] + (t[26] + (t[27] + (
           t[28] + (t[29] + (t[30] + (t[31] + (t[32] + (t[33] + (t[34] + (t[35] + (t[36] + (
           t[37] + (t[38] + (t[39] + k)))))))))))))))))))))))))))))))))))))));
}

static int deep_callee(int k)
{
    return t[0] + (t[1] + (t[2] + (t[3] + (t[4] + (t[5] + (t[6] + (t[7] + (t[8] + (t[9] + (
           t[10] + (t[11] + (t[12] + (t[13] + (t[14] + (t[15] + (t[16] + (t[17] + (t[18] + (
           t[19] + (t[20] + (t[21] + (t[22] + (t[23] + (t[24] + (t[25] + (t[26] + (t[27] + (
           t[28] + (t[29] + (t[30] + (t[31] + (t[32] + (t[33] + (t[34] + (t[35] + (t[36] + (
           t[37] + (t[38] + (t[39] + (t[40] + (t[41] + (t[42] + (t[43] + (t[44] + (t[45] + (
           t[46] + (t[47] + (t[48] + (t[49] + (t[50] + (t[51] + (t[52] + (t[53] + (t[54] + (
           t[55] + (t[56] + (t[57] + (t[58] + (t[59] + k
           )))))))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

static int across_window(int n)
{
    int x = g;
    int s = 0;

    while (n) {
        s += mid_callee(n);
        s += x;
        n--;
    }
    return s;
}

static int once_deep(int n, int m)
{
    int x = g;
    int s = deep_callee(n);

    h = s + m;
    return s - x;
}

static int address_deep(int n)
{
    int v[2];
    int *p = v;
    int s = 0;

    p[0] = n;
    p[1] = 1;
    keep(p);
    while (n) {
        s += deep_callee(n);
        s += p[0] + p[1];
        p[1] = s;
        n--;
    }
    return s + kept[1];
}

static int self_loop(int n)
{
    int x = g;
    int s = 0;

    while (n > 0) {
        s += self_loop(n - 2);
        s += x;
        n--;
    }
    return s;
}

int main(void)
{
    int i;

    for (i = 0; i < 60; i++) {
        t[i] = i * 3 + one;
    }
    check((unsigned)across_window(4 * one), 0x00002556u);
    check((unsigned)once_deep(5 * one, 9 * one), 0x000014F8u);
    check((unsigned)h, 0x00001508u);
    check((unsigned)address_deep(6 * one), 0x000A58C2u);
    check((unsigned)self_loop(9 * one), 0x00000268u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
