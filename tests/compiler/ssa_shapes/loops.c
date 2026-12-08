/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Loop-carried values in step 4 (compiler/ssa_sink.c, compiler/ssa_color.c), checked by
// run_ssa.sh. The tree walker writes p++ and n-- as the new value before the old value's last
// use; that increment moves after the use, so the new value takes the old one's position and the
// back edge copies nothing. An argument passed into a loop keeps its position there, so the entry
// copies nothing either. An immediate addition can update the top word directly; the other
// loop-carried updates use PUT.
// ssa-asm-count: copy_words 3 PUT
// ssa-asm-count: sum_words 4 PUT
// ssa-asm-count: count_bytes 2 PUT
// ssa-asm-count: fill_halves 1 PUT
// ssa-asm-count: walk_global 3 PUT
// ssa-asm-count: walk_call 4 PUT

int g;

void copy_words(int *d, const int *s, int n)
{
    while (n-- > 0) {
        *d++ = *s++;
    }
}

int sum_words(const int *p, int n)
{
    int s = 0;

    while (n-- > 0) {
        s += *p++;
    }
    return s;
}

int count_bytes(const char *p)
{
    int n = 0;

    while (*p++) {
        n++;
    }
    return n;
}

void fill_halves(short *d, int v, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        *d++ = (short)(v + i);
    }
}

void walk_global(int *p, int n)
{
    while (n-- > 0) {
        g += *p++;
        g ^= n;
    }
}

int twice(int x)
{
    return x + x;
}

int walk_call(const int *p, int n)
{
    int s = 0;

    while (n-- > 0) {
        s += twice(*p++);
    }
    return s;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
