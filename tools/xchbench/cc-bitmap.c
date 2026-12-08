/* lisp_bitmap_has (system/lisp/heap_bits.c), copied, called COUNT times in a loop that drops
 * each result, as bitmap-today.s32, for cons32cc to compile. Built with COUNT 20 and 220. */
#include <stdbool.h>
#include <stdint.h>

static uint32_t words[16];

bool lisp_bitmap_has(const uint32_t *words, uint32_t index)
{
    return (words[index / 32u] & (1u << (index % 32u))) != 0;
}

int _start(void)
{
    uint32_t i;

    for (i = COUNT; i != 0; i--) {
        lisp_bitmap_has(words, i);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
