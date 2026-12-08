/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x9A051940
// Step 4 of the SSA plan (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, stack
// allocation) against host cc, on every path: run_ssa.sh repeats it under --ssa. Five checks
// cover the allocation (a swap at a loop's back edge, thirteen values live at once, an argument
// read under 70 pending words) and three the copies into block parameters across a JMPI or a JZ
// whose other successor still needs the old value. Twelve more cover step 4b's register budget,
// call-aware placement, slot opening and loop-head alignment. Wants from host cc.
// There are 20 checks, all matching: (31^20 - 1) / 30 mod 2^32 = 0x9A051940 (check.h).
#include "check.h"

int one = 1;

/* Step 4's allocation: two loop-carried values swapped at the back edge, thirteen values live at
 * once (twelve slots and a frame word), and an argument read under 70 pending loads of distinct
 * words, past PICK's near reach. */
int tv[13] = { 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43 };
int dg = 2;
int dd[70];

static int swap_loop(int a, int b, int n)
{
    while (n) {
        int s = a;

        a = b;
        b = s;
        n--;
    }
    return a - b;
}

static int thirteen(void)
{
    int a0 = tv[0], a1 = tv[1], a2 = tv[2], a3 = tv[3], a4 = tv[4], a5 = tv[5], a6 = tv[6];
    int a7 = tv[7], a8 = tv[8], a9 = tv[9], a10 = tv[10], a11 = tv[11], a12 = tv[12];

    dg = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12;
    return a0 * a1 * a2 * a3 * a4 * a5 * a6 * a7 * a8 * a9 * a10 * a11 * a12;
}

static int deep_expression(int x)
{
    return dd[0] + (dd[1] + (dd[2] + (dd[3] + (dd[4] + (dd[5] + (dd[6] + (dd[7] + (dd[8] + (
           dd[9] + (dd[10] + (dd[11] + (dd[12] + (dd[13] + (dd[14] + (dd[15] + (dd[16] + (
           dd[17] + (dd[18] + (dd[19] + (dd[20] + (dd[21] + (dd[22] + (dd[23] + (dd[24] + (
           dd[25] + (dd[26] + (dd[27] + (dd[28] + (dd[29] + (dd[30] + (dd[31] + (dd[32] + (
           dd[33] + (dd[34] + (dd[35] + (dd[36] + (dd[37] + (dd[38] + (dd[39] + (dd[40] + (
           dd[41] + (dd[42] + (dd[43] + (dd[44] + (dd[45] + (dd[46] + (dd[47] + (dd[48] + (
           dd[49] + (dd[50] + (dd[51] + (dd[52] + (dd[53] + (dd[54] + (dd[55] + (dd[56] + (
           dd[57] + (dd[58] + (dd[59] + (dd[60] + (dd[61] + (dd[62] + (dd[63] + (dd[64] + (
           dd[65] + (dd[66] + (dd[67] + (dd[68] + (dd[69] + (
           x * x + x))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

static void alloc_checks(void)
{
    int i;

    for (i = 0; i < 70; i++) {
        dd[i] = i * 3;
    }
    check((unsigned)swap_loop(1, 10, 3), 9u);
    check((unsigned)swap_loop(1, 10, 4), 0xFFFFFFF7u);
    check((unsigned)thirteen(), 0xDEED7E07u);
    check((unsigned)dg, 0x117u);
    check((unsigned)deep_expression(one + 6), 0x1C85u);
}

/* Copies into block parameters across a branch with two or more targets. Each goto makes a loop
 * whose header H is also reached from the dispatch, while the exit reads the header's old i: a
 * JMPI must not write H's parameters before it jumps (jt), and a JZ writes them in a stub on the
 * edge to H or just after the JZ (jzs, jzs2). */
static int jt(int i, int n)
{
    int old = 0;
    int k;

    goto H;
back:
    k = i > n;
    switch (k) {
    case 0:
    H:
        old = i;
        i = i + 3;
        goto back;
    case 1:
        return old * 100 + i;
    case 2:
        return -1;
    case 3:
        return -2;
    case 4:
        return -4;
    }
    return -3;
}

static int jzs(int i, int n)
{
    int old = 0;

    goto H;
back:
    if (i > n) {
        return old * 100 + i;
    }
H:
    old = i;
    i = i + 3;
    goto back;
}

static int jzs2(int i, int n, int m)
{
    int old = 0;
    int k = 0;

    goto H;
back:
    if (i > n) {
        k = old;
        goto E;
    }
H:
    old = i;
    i = i + 3;
    goto back;
E:
    return k * 100 + i + m;
}

static void edge_checks(void)
{
    check((unsigned)jt(one, 10 * one), 0x3F5u);
    check((unsigned)jzs(one, 10 * one), 0x3F5u);
    check((unsigned)jzs2(one, 10 * one, 5), 0x3FAu);
}

/* Step 4b's register budget (budget_test.c): twenty values live at once and no call, seventy that
 * pass any budget, so the least used go to the frame, a value live across a call to a deep callee
 * (the frame) and one live only between calls (a slot), slots opened by their first store, also
 * at the copy into a loop (top_loop) and around an early return (early), and a hot loop whose
 * head is word-aligned. */
int rv[70];
int rg = 3;
int rh;

static int twenty(void)
{
    int a0 = rv[0], a1 = rv[1], a2 = rv[2], a3 = rv[3], a4 = rv[4], a5 = rv[5], a6 = rv[6],
        a7 = rv[7], a8 = rv[8], a9 = rv[9], a10 = rv[10], a11 = rv[11], a12 = rv[12], a13 = rv[13],
        a14 = rv[14], a15 = rv[15], a16 = rv[16], a17 = rv[17], a18 = rv[18], a19 = rv[19];

    rh = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12 + a13 + a14 + a15 +
         a16 + a17 + a18 + a19;
    return a0 ^ a1 ^ a2 ^ a3 ^ a4 ^ a5 ^ a6 ^ a7 ^ a8 ^ a9 ^ a10 ^ a11 ^ a12 ^ a13 ^ a14 ^ a15 ^
           a16 ^ a17 ^ a18 ^ a19;
}

static int seventy(void)
{
    int b0 = rv[0], b1 = rv[1], b2 = rv[2], b3 = rv[3], b4 = rv[4], b5 = rv[5], b6 = rv[6],
        b7 = rv[7], b8 = rv[8], b9 = rv[9], b10 = rv[10], b11 = rv[11], b12 = rv[12], b13 = rv[13],
        b14 = rv[14], b15 = rv[15], b16 = rv[16], b17 = rv[17], b18 = rv[18], b19 = rv[19],
        b20 = rv[20], b21 = rv[21], b22 = rv[22], b23 = rv[23], b24 = rv[24], b25 = rv[25],
        b26 = rv[26], b27 = rv[27], b28 = rv[28], b29 = rv[29], b30 = rv[30], b31 = rv[31],
        b32 = rv[32], b33 = rv[33], b34 = rv[34], b35 = rv[35], b36 = rv[36], b37 = rv[37],
        b38 = rv[38], b39 = rv[39], b40 = rv[40], b41 = rv[41], b42 = rv[42], b43 = rv[43],
        b44 = rv[44], b45 = rv[45], b46 = rv[46], b47 = rv[47], b48 = rv[48], b49 = rv[49],
        b50 = rv[50], b51 = rv[51], b52 = rv[52], b53 = rv[53], b54 = rv[54], b55 = rv[55],
        b56 = rv[56], b57 = rv[57], b58 = rv[58], b59 = rv[59], b60 = rv[60], b61 = rv[61],
        b62 = rv[62], b63 = rv[63], b64 = rv[64], b65 = rv[65], b66 = rv[66], b67 = rv[67],
        b68 = rv[68], b69 = rv[69];

    rh = b0 * 1 + b1 * 2 + b2 * 3 + b3 * 4 + b4 * 5 + b5 * 1 + b6 * 2 + b7 * 3 + b8 * 4 + b9 * 5 +
         b10 * 1 + b11 * 2 + b12 * 3 + b13 * 4 + b14 * 5 + b15 * 1 + b16 * 2 + b17 * 3 + b18 * 4 +
         b19 * 5 + b20 * 1 + b21 * 2 + b22 * 3 + b23 * 4 + b24 * 5 + b25 * 1 + b26 * 2 + b27 * 3 +
         b28 * 4 + b29 * 5 + b30 * 1 + b31 * 2 + b32 * 3 + b33 * 4 + b34 * 5 + b35 * 1 + b36 * 2 +
         b37 * 3 + b38 * 4 + b39 * 5 + b40 * 1 + b41 * 2 + b42 * 3 + b43 * 4 + b44 * 5 + b45 * 1 +
         b46 * 2 + b47 * 3 + b48 * 4 + b49 * 5 + b50 * 1 + b51 * 2 + b52 * 3 + b53 * 4 + b54 * 5 +
         b55 * 1 + b56 * 2 + b57 * 3 + b58 * 4 + b59 * 5 + b60 * 1 + b61 * 2 + b62 * 3 + b63 * 4 +
         b64 * 5 + b65 * 1 + b66 * 2 + b67 * 3 + b68 * 4 + b69 * 5;
    return b0 ^ b1 ^ b2 ^ b3 ^ b4 ^ b5 ^ b6 ^ b7 ^ b8 ^ b9 ^ b10 ^ b11 ^ b12 ^ b13 ^ b14 ^ b15 ^
           b16 ^ b17 ^ b18 ^ b19 ^ b20 ^ b21 ^ b22 ^ b23 ^ b24 ^ b25 ^ b26 ^ b27 ^ b28 ^ b29 ^
           b30 ^ b31 ^ b32 ^ b33 ^ b34 ^ b35 ^ b36 ^ b37 ^ b38 ^ b39 ^ b40 ^ b41 ^ b42 ^ b43 ^
           b44 ^ b45 ^ b46 ^ b47 ^ b48 ^ b49 ^ b50 ^ b51 ^ b52 ^ b53 ^ b54 ^ b55 ^ b56 ^ b57 ^
           b58 ^ b59 ^ b60 ^ b61 ^ b62 ^ b63 ^ b64 ^ b65 ^ b66 ^ b67 ^ b68 ^ b69;
}

static int deep_callee(int k)
{
    return rv[0] + (rv[1] + (rv[2] + (rv[3] + (rv[4] + (rv[5] + (rv[6] + (rv[7] + (
           rv[8] + (rv[9] + (rv[10] + (rv[11] + (rv[12] + (rv[13] + (rv[14] + (rv[15] + (
           rv[16] + (rv[17] + (rv[18] + (rv[19] + (rv[20] + (rv[21] + (rv[22] + (rv[23] + (
           rv[24] + (rv[25] + (rv[26] + (rv[27] + (rv[28] + (rv[29] + (rv[30] + (rv[31] + (
           rv[32] + (rv[33] + (rv[34] + (rv[35] + (rv[36] + (rv[37] + (rv[38] + (rv[39] + (
           rv[40] + (rv[41] + (rv[42] + (rv[43] + (rv[44] + (rv[45] + (rv[46] + (rv[47] + (
           rv[48] + (rv[49] + (rv[50] + (rv[51] + (rv[52] + (rv[53] + (rv[54] + (
           rv[55] + k)))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

static int across_deep(int n)
{
    int x = rg;
    int s = 0;

    while (n) {
        s += deep_callee(n);
        s += x;
        n--;
    }
    return s;
}

static int between_calls(int n)
{
    int s = 0;

    while (n) {
        int y = rg + n;

        rh = y * y + y;
        s += deep_callee(n);
        n--;
    }
    return s;
}

static int opened(int n)
{
    int a = rv[3] + n;
    int b = rv[5] * n;

    return a * b - a + b;
}

static int hot_loop(int n)
{
    int s = 1;
    int i;

    for (i = 0; i < n; i++) {
        s = s * 3 + rv[i & 63];
    }
    return s;
}

static int top_loop(int n)
{
    int a = rv[1];
    int b = rv[2];
    int s = 7;

    while (n) {
        s = s + a;
        a = a + b;
        n--;
    }
    return s;
}

static int early(int n)
{
    int a;
    int b;

    if (n == 3) {
        return 9;
    }
    a = rv[n];
    b = rv[n + 1];
    return a * b + a - b;
}

static void register_checks(void)
{
    int i;

    for (i = 0; i < 70; i++) {
        rv[i] = i * 7 + 1;
    }
    check((unsigned)twenty(), 0x000000B0u);
    check((unsigned)rh, 0x00000546u);
    check((unsigned)seventy(), 0x000001A9u);
    check((unsigned)rh, 0x0000CAC1u);
    check((unsigned)across_deep(5 * one), 0x0000D3C2u);
    check((unsigned)between_calls(5 * one), 0x0000D3B3u);
    check((unsigned)rh, 0x00000014u);
    check((unsigned)opened(4 * one), 0x00000F16u);
    check((unsigned)hot_loop(100 * one), 0xC1E84907u);
    check((unsigned)top_loop(6 * one), 0x00000118u);
    check((unsigned)early(3 * one), 0x00000009u);
    check((unsigned)early(4 * one), 0x0000040Du);
}

int main(void)
{
    alloc_checks();
    edge_checks();
    register_checks();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
