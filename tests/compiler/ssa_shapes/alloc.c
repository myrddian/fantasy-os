/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Stack allocation and lowering (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step
// 4), checked by run_ssa.sh, which also refuses a PICK, PUT or XCH past depth 62 in any --ssa code.
// The arguments stay where the caller pushed them and a frameless function keeps no ENTER. A swap
// of two loop-carried values at the back edge is one XCH. Twelve values live at once fit the
// register cap (SSA_REG_CAP); with thirteen one goes to the frame, and with seventy the least used
// do. In deep_expression the argument is read under 70 pending loads of distinct words, past PICK's
// near reach, so it goes to the frame and is read with LDL. A value live across a call to the
// deep callee in a loop costs as much spilled as in the frame, ENTER and LEAVE included, and a
// tie goes to the frame (across_deep; ssa_shapes/calls.c has the other cases). One live only
// between calls stays (between_calls). The slots of opened are opened by their first stores, not by LIT 0; so are those of top_loop, whose
// loop-carried values are pushed at the entry's exit copy, and an early return in early drops
// only the argument, before the other slots are opened. wide has more argument words than
// positions, so ssa_alloc refuses it and it takes the normal path's code (ENTER 256), not step 2's
// lowering (ENTER 512).
// ssa-asm: swap_loop XCH
// ssa-asm-not: swap_loop ENTER
// ssa-asm-not: swap_loop LDL
// ssa-asm-not: twelve ENTER
// ssa-asm-not: twelve STL
// ssa-asm: thirteen ENTER
// ssa-asm: thirteen STL
// ssa-asm: seventy ENTER
// ssa-asm: seventy LDL
// ssa-asm-not: seventy PICK.long
// ssa-asm: deep_expression LDL
// ssa-asm-not: deep_expression PICK.long
// ssa-asm: across_deep LDL
// ssa-asm-not: between_calls LDL
// ssa-asm-not: between_calls STL
// ssa-asm-not: opened LIT.short 0
// ssa-asm-not: top_loop LIT.short 0
// ssa-asm-not: early LIT.short 0
// ssa-asm: wide ENTER 256
// ssa-asm-not: wide ENTER 512

int g;
int h;
int t[70];
int d[70];

int swap_loop(int a, int b, int n)
{
    while (n) {
        int s = a;

        a = b;
        b = s;
        n--;
    }
    return a - b;
}

int twelve(void)
{
    int a0 = t[0], a1 = t[1], a2 = t[2], a3 = t[3], a4 = t[4], a5 = t[5], a6 = t[6];
    int a7 = t[7], a8 = t[8], a9 = t[9], a10 = t[10], a11 = t[11];

    g = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11;
    return a0 * a1 * a2 * a3 * a4 * a5 * a6 * a7 * a8 * a9 * a10 * a11;
}

int thirteen(void)
{
    int a0 = t[0], a1 = t[1], a2 = t[2], a3 = t[3], a4 = t[4], a5 = t[5], a6 = t[6];
    int a7 = t[7], a8 = t[8], a9 = t[9], a10 = t[10], a11 = t[11], a12 = t[12];

    g = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12;
    return a0 * a1 * a2 * a3 * a4 * a5 * a6 * a7 * a8 * a9 * a10 * a11 * a12;
}

int deep_expression(int x)
{
    return d[0] + (d[1] + (d[2] + (d[3] + (d[4] + (d[5] + (d[6] + (d[7] + (d[8] + (d[9] + (
           d[10] + (d[11] + (d[12] + (d[13] + (d[14] + (d[15] + (d[16] + (d[17] + (d[18] + (
           d[19] + (d[20] + (d[21] + (d[22] + (d[23] + (d[24] + (d[25] + (d[26] + (d[27] + (
           d[28] + (d[29] + (d[30] + (d[31] + (d[32] + (d[33] + (d[34] + (d[35] + (d[36] + (
           d[37] + (d[38] + (d[39] + (d[40] + (d[41] + (d[42] + (d[43] + (d[44] + (d[45] + (
           d[46] + (d[47] + (d[48] + (d[49] + (d[50] + (d[51] + (d[52] + (d[53] + (d[54] + (
           d[55] + (d[56] + (d[57] + (d[58] + (d[59] + (d[60] + (d[61] + (d[62] + (d[63] + (
           d[64] + (d[65] + (d[66] + (d[67] + (d[68] + (d[69] + (
           x * x + x))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

int seventy(void)
{
    int b0 = t[0], b1 = t[1], b2 = t[2], b3 = t[3], b4 = t[4], b5 = t[5], b6 = t[6],
        b7 = t[7], b8 = t[8], b9 = t[9], b10 = t[10], b11 = t[11], b12 = t[12], b13 = t[13],
        b14 = t[14], b15 = t[15], b16 = t[16], b17 = t[17], b18 = t[18], b19 = t[19],
        b20 = t[20], b21 = t[21], b22 = t[22], b23 = t[23], b24 = t[24], b25 = t[25],
        b26 = t[26], b27 = t[27], b28 = t[28], b29 = t[29], b30 = t[30], b31 = t[31],
        b32 = t[32], b33 = t[33], b34 = t[34], b35 = t[35], b36 = t[36], b37 = t[37],
        b38 = t[38], b39 = t[39], b40 = t[40], b41 = t[41], b42 = t[42], b43 = t[43],
        b44 = t[44], b45 = t[45], b46 = t[46], b47 = t[47], b48 = t[48], b49 = t[49],
        b50 = t[50], b51 = t[51], b52 = t[52], b53 = t[53], b54 = t[54], b55 = t[55],
        b56 = t[56], b57 = t[57], b58 = t[58], b59 = t[59], b60 = t[60], b61 = t[61],
        b62 = t[62], b63 = t[63], b64 = t[64], b65 = t[65], b66 = t[66], b67 = t[67],
        b68 = t[68], b69 = t[69];

    h = b0 * 1 + b1 * 2 + b2 * 3 + b3 * 4 + b4 * 5 + b5 * 1 + b6 * 2 + b7 * 3 + b8 * 4 + b9 * 5 +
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

int deep_callee(int k)
{
    return t[0] + (t[1] + (t[2] + (t[3] + (t[4] + (t[5] + (t[6] + (t[7] + (
           t[8] + (t[9] + (t[10] + (t[11] + (t[12] + (t[13] + (t[14] + (t[15] + (
           t[16] + (t[17] + (t[18] + (t[19] + (t[20] + (t[21] + (t[22] + (t[23] + (
           t[24] + (t[25] + (t[26] + (t[27] + (t[28] + (t[29] + (t[30] + (t[31] + (
           t[32] + (t[33] + (t[34] + (t[35] + (t[36] + (t[37] + (t[38] + (t[39] + (
           t[40] + (t[41] + (t[42] + (t[43] + (t[44] + (t[45] + (t[46] + (t[47] + (
           t[48] + (t[49] + (t[50] + (t[51] + (t[52] + (t[53] + (t[54] + (
           t[55] + k)))))))))))))))))))))))))))))))))))))))))))))))))))))));
}

int across_deep(int n)
{
    int x = g;
    int s = 0;

    while (n) {
        s += deep_callee(n);
        s += x;
        n--;
    }
    return s;
}

int between_calls(int n)
{
    int s = 0;

    while (n) {
        int y = g + n;

        h = y * y + y;
        s += deep_callee(n);
        n--;
    }
    return s;
}

int opened(int n)
{
    int a = t[3] + n;
    int b = t[5] * n;

    return a * b - a + b;
}

int top_loop(int n)
{
    int a = t[1];
    int b = t[2];
    int s = 7;

    while (n) {
        s = s + a;
        a = a + b;
        n--;
    }
    return s;
}

int early(int n)
{
    int a;
    int b;

    if (n == 3) {
        return 9;
    }
    a = t[n];
    b = t[n + 1];
    return a * b + a - b;
}

int wide(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10,
         int a11, int a12, int a13, int a14, int a15, int a16, int a17, int a18, int a19, int a20,
         int a21, int a22, int a23, int a24, int a25, int a26, int a27, int a28, int a29, int a30,
         int a31, int a32, int a33, int a34, int a35, int a36, int a37, int a38, int a39, int a40,
         int a41, int a42, int a43, int a44, int a45, int a46, int a47, int a48, int a49, int a50,
         int a51, int a52, int a53, int a54, int a55, int a56, int a57, int a58, int a59, int a60,
         int a61, int a62, int a63)
{
    return a0 + a63;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
