/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
#include <limits.h>

/* Volatile divisors exercise the native instructions as an independent execution path. */
static volatile unsigned ud;
static volatile int sd;
static unsigned calls;

static int unsigned_results(unsigned x)
{
    ud = 26u;
    if (x / (13u * 2u) != x / ud || x % 26u != x % ud) {
        return 0;
    }
    ud = 8u;
    if (x / 8u != x / ud || x % 8u != x % ud) {
        return 0;
    }
    ud = 1u << 31;
    if (x / (1u << 31) != x / ud || x % (1u << 31) != x % ud) {
        return 0;
    }
    ud = 7u;
    return x / 7u == x / ud && x % 7u == x % ud;
}

static int signed_results(int x)
{
    sd = -26;
    if (x / -26 != x / sd || x % -26 != x % sd) {
        return 0;
    }
    sd = 2;
    if (x / 2 != x / sd || x % 2 != x % sd) {
        return 0;
    }
    sd = -2;
    if (x / -2 != x / sd || x % -2 != x % sd) {
        return 0;
    }
    sd = 8;
    if (x / 8 != x / sd || x % 8 != x % sd) {
        return 0;
    }
    sd = -8;
    if (x / -8 != x / sd || x % -8 != x % sd) {
        return 0;
    }
    sd = INT_MIN;
    if (x / INT_MIN != x / sd || x % INT_MIN != x % sd) {
        return 0;
    }
    sd = -1;
    return x / -1 == x / sd && x % -1 == x % sd;
}

static unsigned counted(unsigned x)
{
    calls++;
    return x;
}

static int effects(void)
{
    volatile unsigned values[2] = { 81u, 79u };
    int i = 0;

    if ((values[i++] /= 26u) != 3u || (values[i++] %= 26u) != 1u || i != 2) {
        return 0;
    }
    if (counted(49u) / 26u != 1u || counted(49u) % 1u != 0u || calls != 2u) {
        return 0;
    }
    return values[0] == 3u && values[1] == 1u;
}

int main(void)
{
    static const unsigned edge[] = {
        0u, 1u, 7u, 8u, 25u, 26u, 27u, 65535u, 65536u, 65537u,
        0x7FFFFFFFu, 0x80000000u, 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu
    };
    unsigned x = 0xA5A5u;
    unsigned i;

    for (i = 0; i < sizeof edge / sizeof edge[0]; i++) {
        if (!unsigned_results(edge[i]) || !signed_results((int)edge[i])) {
            return 1;
        }
    }
    for (i = 0; i < 180u; i++) {
        x = x * 1664525u + 1013904223u;
        if (!unsigned_results(x) || !signed_results((int)x)) {
            return 2;
        }
    }
    if (!effects() || 80 / 2 != 40 || (-81 % (2 * 13)) != -3) {
        return 3;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
