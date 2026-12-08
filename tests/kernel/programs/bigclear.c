/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>

/* calloc's clear and realloc's copy run outside the program lock (spec/abi/kernel-v2.md#program-
 * lock), which holds interrupts off. BIG makes either operation span several timer ticks even
 * with a packed block transfer. TimeMs must advance by MIN_MS across the call: with interrupts
 * off it would advance by at most one tick, the tick taken at the unlock. Exits 0, 1 when calloc
 * fails or leaves a byte set, 2 when calloc sees too few ticks, 3 when realloc fails or loses a
 * byte and 4 when realloc sees too few ticks. */

#define BIG 0x100000u /* 1 MiB */
#define MIN_MS 30u   /* three ticks */

static int check_calloc(void)
{
    uint32_t start = TimeMs();
    unsigned char *p = calloc(1, BIG);

    if (p == NULL || p[0] != 0 || p[BIG / 2u] != 0 || p[BIG - 1u] != 0) {
        return 1;
    }
    if (TimeMs() - start < MIN_MS) {
        return 2;
    }
    free(p);
    return 0;
}

static int check_realloc(void)
{
    unsigned char *p = malloc(BIG);
    unsigned char *q;
    uint32_t start;

    if (p == NULL) {
        return 3;
    }
    p[0] = 1;
    p[BIG - 1u] = 2;
    start = TimeMs();
    q = realloc(p, 2u * BIG);
    if (q == NULL || q[0] != 1 || q[BIG - 1u] != 2) {
        return 3;
    }
    if (TimeMs() - start < MIN_MS) {
        return 4;
    }
    free(q);
    return 0;
}

int main(void)
{
    int code = check_calloc();

    return code != 0 ? code : check_realloc();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
