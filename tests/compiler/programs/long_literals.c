/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x9E8AD080
#include "check.h"

/* Literals that need a LIT.long, in loops: layout may move one before the other operand of a
 * commutative operation so that it starts at an even half-word (compiler/image_parity.c). Each
 * expected value is the plain C99 result. */
static int table[16] = { 3, -1, 4, 1, -5, 9, 2, -6, 5, 3, -5, 8, 9, -7, 9, 3 };
static unsigned char bytes[24];
static volatile int tick;

static int bump(int x)
{
    tick++;
    return x + 1;
}

/* A symbol's address and wide masks in one loop: ADD, AND, OR, XOR and MUL take the literal as
 * either operand. */
static unsigned mix(int n)
{
    unsigned h = 0x811C9DC5u;
    int i;

    for (i = 0; i < n; i++) {
        h = (h ^ (unsigned)table[i & 15]) * 0x01000193u;
        h = (h & 0x7FFFFFFFu) + ((unsigned)i | 0x10000u);
        h = h ^ 0xDEADBEEFu;
    }
    return h;
}

/* Signed comparisons against wide literals, both ways round. */
static int compare(int n)
{
    int count = 0;
    int i;

    for (i = -n; i < n; i++) {
        int x = i * 40000;

        count += x < 100000;
        count += 100000 < x;
        count += x > -300000;
        count += (x == 280000) * 10;
    }
    return count;
}

/* Nested loops that read the same literal, and a call in the loop. */
static int nested(int n)
{
    int s = 0;
    int i;
    int j;

    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            s += (i * j) & 0x5555;
            bytes[(i + j) & 15] = (unsigned char)(s + 0x1234);
        }
        s = bump(s) ^ 0x5555;
    }
    return s;
}

/* More wide literals than a loop has room for. */
static unsigned many(int n)
{
    unsigned a = 0;
    unsigned b = 0;
    unsigned c = 0;
    int i;

    for (i = 0; i < n; i++) {
        a += 0x11111111u ^ (unsigned)i;
        b += 0x22222222u | (unsigned)(i << 3);
        c += (a & 0x33333333u) + (b & 0x44444444u) + 0x55555555u + 0x66666666u * (unsigned)i;
        c ^= 0x77777777u + (unsigned)table[i & 15] * 0x88888888u;
    }
    return a ^ b ^ c;
}

int main(void)
{
    check(mix(40), 3005750926u);
    check(mix(0), 0x811C9DC5u);
    check((unsigned)compare(30), 107u);
    check((unsigned)nested(9), 22340u);
    check((unsigned)tick, 9u);
    check((unsigned)bytes[3] + bytes[7] * 256u, 42044u);
    check(many(50), 4021563059u);
    check(many(0), 0u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
