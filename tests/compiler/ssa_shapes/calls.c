/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Values live across calls (ssa_alloc_calls.c) and the frame's fixed cost (ssa_cost.c), checked by
// run_ssa.sh. deep_callee's own words fill the 64-entry buffer, so every call pushes the caller's
// words out: across_deep, which keeps a frame for v's address anyway, sends x to the frame.
// once_deep holds x across one such call outside any loop: its spill costs less than ENTER, LEAVE
// and the frame word together, so the function stays frameless. address_deep holds the address of
// its array across such calls: it is made again at each use (LEAL), not kept in a frame word.
// self_loop calls itself in a loop, whose depth has no bound, so x, live across the call, goes
// to the frame however few words the call would add.
// ssa-asm: across_deep STL
// ssa-asm-not: once_deep ENTER
// ssa-asm-not: address_deep STL
// ssa-asm-not: address_deep LDL
// ssa-asm: self_loop STL

int g;
int h;
int t[70];

int *kept;

void keep(int *p)
{
    kept = p;
}

int deep_callee(int k)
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

int across_deep(int n)
{
    int v = n;
    int x = g;
    int s = 0;

    keep(&v);
    while (n) {
        s += deep_callee(n);
        s += x;
        n--;
    }
    return s + v;
}

int once_deep(int n, int m)
{
    int x = g;
    int s = deep_callee(n);

    h = s + m;
    return s - x;
}

int address_deep(int n)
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
    return s;
}

int self_loop(int n)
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
