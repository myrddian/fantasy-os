/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>

/* Power-of-two requests (spec/abi/kernel-v2.md#task-heaps): 128 pieces of exactly 64 KiB, 8 MiB
 * in all, on the 16 MiB board. A block has no header, so each piece is one 64 KiB block and all
 * of them fit the pool. Each piece's first and last words are written as it is taken and checked
 * once all are taken, then all are freed, and the pool must then hold no more pages than before
 * the first malloc. Exits 0, or 1 when MemInfo fails, 2 when malloc fails, 3 when a word differs
 * and 4 when the pool kept pages. */

#define PIECES 128u
#define PIECE_BYTES 65536u
#define PIECE_WORDS (PIECE_BYTES / 4u)

static uint32_t *pieces[PIECES];

static uint32_t seed(uint32_t piece)
{
    return (piece << 16) ^ 0x5A5A5A5Au;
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
        pieces[i][0] = seed(i);
        pieces[i][PIECE_WORDS - 1u] = ~seed(i);
    }
    for (i = 0; i < PIECES; i++) {
        if (pieces[i][0] != seed(i) || pieces[i][PIECE_WORDS - 1u] != ~seed(i)) {
            return 3;
        }
        free(pieces[i]);
    }
    if (MemInfo(&after) != 0) {
        return 1;
    }
    return after.pool_pages_used == before.pool_pages_used ? 0 : 4;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
