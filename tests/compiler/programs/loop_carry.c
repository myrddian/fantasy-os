/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x940FD8E0
#include "check.h"

/* Loops whose values come around the back edge: pointer walks written p++, counters written n--,
 * several values carried at once, rotations and swaps, a call and a volatile access in the loop,
 * and values read after the loop. The SSA path moves each increment after the old value's last
 * use and gives a loop parameter the position of the values passed to it (compiler/ssa_sink.c,
 * compiler/ssa_color.c). Each expected value is the plain C99 result. */
static int src[12] = { 5, -3, 8, 1, 0, 9, -7, 4, 2, 6, -1, 3 };
static int dst[12];
static short half[8];
static volatile int tick;

static int twice(int x)
{
    return x + x;
}

static void copy_words(int *d, const int *s, int n)
{
    while (n-- > 0) {
        *d++ = *s++;
    }
}

static int sum_twice(const int *p, int n)
{
    int s = 0;

    while (n-- > 0) {
        s += twice(*p++);
        tick = s;
    }
    return s * 100 + n;
}

static int count_until(const char *p)
{
    const char *q = p;

    while (*p++) {
    }
    return (int)(p - q);
}

static int rotate(int a, int b, int c, int n)
{
    int t;

    while (n-- > 0) {
        t = a;
        a = b;
        b = c;
        c = t + n;
    }
    return a * 10000 + b * 100 + c;
}

static int swap_walk(int n)
{
    int *p = src;
    int *q = src + 11;
    int x = 0;
    int y = 1;
    int t;

    while (p < q) {
        x += *p++ * y;
        y -= *q-- + x;
        t = x;
        x = y;
        y = t;
        if (--n == 0) {
            break;
        }
    }
    return x * 7 + y + (int)(q - p);
}

static int fill(short *d, int v, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        *d++ = (short)(v + i * 3);
    }
    return i + (int)(d - half);
}

static int fib_pair(int n)
{
    int a = 0;
    int b = 1;

    do {
        int c = a + b;

        a = b;
        b = c;
    } while (--n > 0);
    return a + b * 3;
}

int main(void)
{
    int i;
    int s = 0;

    copy_words(dst, src + 2, 9);
    for (i = 0; i < 12; i++) {
        s = s * 3 + dst[i];
    }
    check((unsigned)s, 1523826u);
    check((unsigned)sum_twice(src, 7), 2599u);
    check((unsigned)tick, 26u);
    check((unsigned)sum_twice(src, 0), (unsigned)-1);
    check((unsigned)count_until("cons32"), 7u);
    check((unsigned)count_until(""), 1u);
    check((unsigned)rotate(1, 2, 3, 4), 40404u);
    check((unsigned)rotate(7, 8, 9, 0), 70809u);
    check((unsigned)swap_walk(100), 5242u);
    check((unsigned)swap_walk(2), 181u);
    check((unsigned)fill(half, -5, 6), 12u);
    check((unsigned)(half[0] + half[5] * 10), 95u);
    check((unsigned)fib_pair(1), 4u);
    check((unsigned)fib_pair(10), 322u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
