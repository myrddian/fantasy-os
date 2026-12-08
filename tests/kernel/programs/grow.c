/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>

/* A growing heap (spec/abi/kernel-v2.md#task-heaps): 8 MiB in 128 pieces of 64 KiB, from the
 * default 16-page start. Each piece is 8 bytes short of 64 KiB and takes one 64 KiB buddy block,
 * as an exact 64 KiB piece does (GROWPOW). Every piece is written as it is taken and checked once
 * all are taken, then all are freed, and the pool must then hold no more pages than before the
 * first malloc, because the heap gives back every arena it grew. Exits 0, or 1 when MemInfo
 * fails, 2 when malloc fails, 3 when a word differs and 4 when the pool kept pages. */

#define PIECES 128u
#define PIECE_BYTES (65536u - 8u)
#define PIECE_WORDS (PIECE_BYTES / 4u)
#define STRIDE 256u /* the words from one checked word to the next, 1 KiB */

static uint32_t *pieces[PIECES];

/* Word i of a piece is its seed ^ i, with a seed for each piece. Every 256th word is written, from
 * the first, so four in each page, and the last: writing all 8 MiB and reading it back would take
 * some 1,600,000,000 clocks. */
static uint32_t seed(uint32_t piece)
{
    return (piece << 16) ^ 0xA5A5A5A5u;
}

static void fill(uint32_t piece)
{
    uint32_t *p = pieces[piece];
    uint32_t s = seed(piece);
    uint32_t i;

    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        p[i] = s ^ i;
    }
    p[PIECE_WORDS - 1u] = ~s;
}

static bool holds(uint32_t piece)
{
    const uint32_t *p = pieces[piece];
    uint32_t s = seed(piece);
    uint32_t i;

    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        if (p[i] != (s ^ i)) {
            return false;
        }
    }
    return p[PIECE_WORDS - 1u] == ~s;
}

int main(void)
{
    KMemInfo before;
    KMemInfo after;
    uint32_t i;

    if (MemInfo(&before) != 0) {
        return 1;
    }
    for (i = 0; i < PIECES; i++) {
        pieces[i] = malloc(PIECE_BYTES);
        if (pieces[i] == NULL) {
            return 2;
        }
        fill(i);
    }
    for (i = 0; i < PIECES; i++) {
        if (!holds(i)) {
            return 3;
        }
    }
    for (i = 0; i < PIECES; i++) {
        free(pieces[i]);
    }
    if (MemInfo(&after) != 0) {
        return 1;
    }
    return after.pool_pages_used == before.pool_pages_used ? 0 : 4;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
