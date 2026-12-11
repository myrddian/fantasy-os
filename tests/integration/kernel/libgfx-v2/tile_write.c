/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_block.h>
#include <kernel.h>

/* block_tile_write (Graphics V2 Stage 7, Task 8): one tile moved to V1's tile RAM with MOVER,
 * which v2 scene sessions allow (spec/abi/libgfx-v3.md, item 8 of "What callers observe"). A V1
 * machine takes it. A V2 machine has no tile RAM: the address is unmapped, so the program ends
 * in a bus error before it prints. */
int32_t main(void)
{
    static uint32_t tile[8];
    Cons32Rect rectangle;

    cons32_rect_set(&rectangle, (void *)0xF0200000u, tile, 32, 32, 32, 1);
    if (cons32_copy_rect(&rectangle) == 0) {
        Print("tile RAM written\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
