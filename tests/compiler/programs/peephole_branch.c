/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x940FD8E0
// cc: --no-stack-locals
// asm-seq: LDL -4 | LOADB
// asm-seq: LDL -4 | LOADH
// asm-seq: ADD | LOADH | LIT 0 | EQ
// asm-seq: LDL -8 | LIT 1 | ADD | LEAVE
// asm-seq: LDL -8 | LDL -4 | ULT
// asm-seq: LDL -16 | LDL -12 | LE
// asm-seq: LDL -8 | LIT 10 | ULT
// asm-seq: LIT 3 | LDL -8 | ULT
// asm-seq: LDL -4 | LIT 0 | ULT | LIT 1 | XOR
// asm-seq: LIT -1 | LDL -4 | ULT | LIT 1 | XOR
// asm-seq: LDL -12 | LDL -16 | LE
// asm-seq: LDL -4 | LDL -8 | ULT | LIT 7 | SHL
// asm-seq: LOADBS | LIT 47 | GT
// asm-seq: LIT 3 | SUB
// asm-seq-not: GT | LIT 0 | EQ
// asm-seq-not: LIT 1 | JZ
// asm-seq-not: LIT 0 | JZ
#include "check.h"

/* Compares, conditional jumps and operand order (peephole_branch.c). */
static unsigned values[4];
static int calls;

static unsigned next(void)
{
    calls++;
    return values[calls - 1];
}

/* A signed byte or halfword that only feeds a zero test loads unsigned. */
static int length(const char *s)
{
    int n = 0;

    while (*s) {
        s++;
        n++;
    }
    return n;
}

static int halves(const short *h)
{
    int n = 0;

    for (;;) {
        if (*h == 0) {
            break;
        }
        if (!h[1]) {
            return n + 100 - 99 - 1 + 1;
        }
        h++;
        n += 2;
    }
    return n;
}

/* Pure operands are pushed in the other order instead of swapped, and a compare with a
 * constant absorbs the negation of >= and <=. */
static int order(void)
{
    unsigned offset = next();
    unsigned limit = next();
    int a = (int)next();
    int b = (int)next();
    int r = 0;

    if (offset > limit) {
        r += 1;
    }
    if (a >= b) {
        r += 2;
    }
    if (limit <= 9u) {
        r += 4;
    }
    if (limit >= 4u) {
        r += 8;
    }
    if (offset >= 0u) {
        r += 16;
    }
    if (offset <= 0xFFFFFFFFu) {
        r += 32;
    }
    if (!(a > b)) {
        r += 64;
    }
    return r + !(offset >= limit) * 128;
}

/* A signed compare with a constant on the left needs no SWAP. */
static int digits(const char *s)
{
    int n = 0;

    while (*s >= '0' && *s <= '9') {
        s++;
        n++;
    }
    return n;
}

/* x >= INT_MIN is always true, so it has no x > k - 1 form. */
static int most_negative(void)
{
    calls++;
    return (int)0x80000000u;
}

static int at_least_min(void)
{
    if (most_negative() >= (int)0x80000000u) {
        return 1;
    }
    return 0;
}

/* A constant condition is a jump or nothing. */
static int constants(void)
{
    int n = 0;

    while (1) {
        if (0) {
            n += 100;
        }
        n++;
        if (n == 3) {
            break;
        }
    }
    return n;
}

static int trail;

static int note(int digit, int value)
{
    trail = trail * 10 + digit;
    return value;
}

/* The value of && and || comes from their jumps. */
static int value_of(int a, int b)
{
    int v = note(1, a) && note(2, b);

    return v + (note(3, a) || note(4, b));
}

int main(void)
{
    static const short h[4] = {-1, (short)0x8000, 0, 0};

    check((unsigned)length("peephole"), 8u);
    check((unsigned)length("\x80\xFF"), 2u);
    check((unsigned)halves(h), 3u);
    check((unsigned)halves(h + 2), 0u);
    values[0] = 5u;
    values[1] = 4u;
    values[2] = 0xFFFFFFFFu;
    values[3] = 0u;
    check((unsigned)order(), 1u + 4u + 8u + 16u + 32u + 64u);
    calls = 0;
    values[0] = 0u;
    values[1] = 0xFFFFFFFFu;
    values[2] = 3u;
    values[3] = 3u;
    check((unsigned)order(), 2u + 8u + 16u + 32u + 64u + 128u);
    check((unsigned)constants(), 3u);
    check((unsigned)at_least_min(), 1u);
    check((unsigned)digits("12\x80"), 2u);
    check((unsigned)digits("907/"), 3u);
    trail = 0;
    check((unsigned)value_of(2, 0), 1u);
    check((unsigned)trail, 123u);
    trail = 0;
    check((unsigned)value_of(0, 0), 0u);
    check((unsigned)trail, 134u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
