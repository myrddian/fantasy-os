/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x36A9A3A1
// cc: --no-stack-locals
// asm: table+12
// asm-seq: LIT 4 | SHL | LIT 12 | ADD
// asm-seq: LIT -6 | ADD
// asm-seq: LIT 5 | SHL | LDL -4 | LIT 3 | SHR | LIT 30 | SHR
// asm-seq: LIT 1 | ADD | LOADB | LDL -4 | LIT 2 | ADD | LOADBS | ADD | LDL -8 | LOADH | ADD | LDL -8 | LIT 2 | ADD | LOADHS | ADD | LIT -56 | ADD
// asm-seq: LDL -8 | LT | LEAL -12 | STOREB | LDL -8 | LDL -4 | LE | LEAL -16 | STOREB
// asm-seq: LDL -4 | LDL -8 | LT | LIT 2 | SHL
#include "check.h"

/* Constant folding and the masks of narrow values (peephole_fold.c). */
static int table[6];

/* index * 4 * 4, 3 << 2, NEG, AND and NOT fold, and a constant index joins the addend. */
static int folded(int i)
{
    return i * 4 * 4 + (3 << 2) + table[3] + (-(7 & 5)) + (int)~0u;
}

/* Shifts join only while their counts add up to under 32. */
static unsigned shifts(unsigned x)
{
    return ((x << 3) << 2) + ((x >> 3) >> 30);
}

/* A narrow load needs no mask, and a cast of a byte to a signed byte is LOADBS. */
static int narrow(const unsigned char *p, const unsigned short *h)
{
    return (p[1] & 0xFF) + (signed char)p[2] + (h[0] & 0xFFFF) + (short)h[1] + (signed char)200;
}

/* A compare is already 0 or 1. */
static int bools(int a, int b)
{
    _Bool lt = a < b;
    _Bool ge = (_Bool)(a >= b);

    return (int)lt + (int)ge * 2 + ((a < b) & 1) * 4;
}

int main(void)
{
    static const unsigned char bytes[4] = {0, 0xF0, 0x81, 0};
    static const unsigned short halves[2] = {0xFFFE, 0x8001};
    int i;

    for (i = 0; i < 6; i++) {
        table[i] = i * 3;
    }
    check((unsigned)folded(2), 32u + 12u + 9u - 5u - 1u);
    check(shifts(0xFFFFFFFFu), 0xFFFFFFE0u + 0u);
    check(shifts(0x80000001u), 0x20u);
    check((unsigned)narrow(bytes, halves), 0xF0u - 127u + 0xFFFEu - 0x7FFFu - 56u);
    check((unsigned)bools(1, 2), 1u + 0u + 4u);
    check((unsigned)bools(-1, -2), 2u);
    check((unsigned)bools(7, 7), 2u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
