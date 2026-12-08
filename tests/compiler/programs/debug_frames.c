/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ssa-asm: ENTER
// ssa-asm-seq: LEAVE | RET
// expect: 0x2A
// cc: --frames --frameless-leaves
// asm-seq: __cc_toplevel: | ENTER 0 | LEAVE | RET

/* main records its frame before the two calls the optimiser could otherwise leave frameless.
 * A third function follows the saved pointers back to it. */
static unsigned stop_at;

static int count_frames(void)
{
    unsigned fp = __builtin_rdctx(6);
    int count = 0;

    while (fp != stop_at && count < 6) {
        fp = *(unsigned *)fp;
        count++;
    }
    return count;
}

static int middle(int n)
{
    return n + count_frames();
}

static int outer(int n)
{
    return middle(n + 1);
}

int main(void)
{
    stop_at = __builtin_rdctx(6);
    return outer(38);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
