/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "block.h"

/* The console's block path (ADR 0028 Amendment 1 §A5): the presenter copies a run of cells into
 * text RAM with one MOVEW, and blanks cells, in the grid or on the screen, with one FILLW. Text RAM
 * is device memory, which may refuse a store; the block operation then returns the words it left,
 * and the loop here stores them, so the cells end the same either way. vcon_refusal_hook, NULL
 * but in a test, stands in for such refusals: it is given each operation's word count and returns
 * how many of the last words to refuse. Called with the lock held. These run for every row a
 * repaint copies and every run of characters printed on the shown console, so each does its
 * block operation itself rather than through a further call. A count of 0 is a block operation
 * that does nothing. */

uint32_t (*vcon_refusal_hook)(uint32_t n);

/* The words of an operation of n words that the test hook refuses, at most n. Its callers call it
 * only when the hook is set. */
static uint32_t refused(uint32_t n)
{
    uint32_t left = vcon_refusal_hook(n);

    return left < n ? left : n;
}

/* Copies n words, n - left by MOVEW and the words it leaves by the loop. */
void vcon_move_words(volatile uint32_t *to, const volatile uint32_t *from, int32_t n)
{
    uint32_t left;

    if (n <= 0) {
        return;
    }
    left = vcon_refusal_hook != NULL ? refused((uint32_t)n) : 0u;
    left += kernel_move_words(to, from, (uint32_t)n - left);
    to += (uint32_t)n - left;
    from += (uint32_t)n - left;
    for (; left > 0; left--) {
        *to++ = *from++;
    }
}

/* Copies count cells from from to to. When both start a half word into a word, as an odd cell of
 * an even-width grid and of the screen do, the first cell is copied alone; the whole words go by
 * one MOVEW and an odd last cell alone. Cells whose words do not line up, as an odd row of an
 * odd-width grid does against the screen, are copied a byte at a time. */
void vcon_copy_cells(uint8_t *to, const uint8_t *from, int32_t count)
{
    uint32_t words;
    uint32_t left;
    int32_t i;

    if ((((uint32_t)to ^ (uint32_t)from) & 3u) != 0) {
        for (i = 0; i < VCON_CELL_BYTES * count; i++) {
            to[i] = from[i];
        }
        return;
    }
    if (count > 0 && ((uint32_t)to & 3u) != 0) {
        to[0] = from[0];
        to[1] = from[1];
        to += VCON_CELL_BYTES;
        from += VCON_CELL_BYTES;
        count--;
    }
    words = count > 0 ? (uint32_t)count / 2u : 0u;
    left = vcon_refusal_hook != NULL ? refused(words) : 0u;
    left += kernel_move_words((uint32_t *)to, (const uint32_t *)from, words - left);
    for (i = (int32_t)(words - left); i < (int32_t)words; i++) {
        ((uint32_t *)to)[i] = ((const uint32_t *)from)[i];
    }
    if (count > 0 && count % 2 != 0) {
        to += VCON_CELL_BYTES * (count - 1);
        from += VCON_CELL_BYTES * (count - 1);
        to[0] = from[0];
        to[1] = from[1];
    }
}

/* Blanks count cells from bytes, a cell of the grid or the screen, with attribute attr. Both are
 * word-aligned, so a cell starts a word or the half word after one: a first cell in a half word
 * and a last one that ends one are written alone, and the whole words by one FILLW. */
void vcon_blank_cells(uint8_t *bytes, uint8_t attr, int32_t count)
{
    uint32_t pair = VCON_BLANK | ((uint32_t)attr << 8);
    uint32_t words;
    uint32_t left;
    uint32_t *at;

    if (count <= 0) {
        return;
    }
    if (((uint32_t)bytes & 3u) != 0) {
        bytes[0] = VCON_BLANK;
        bytes[1] = attr;
        bytes += VCON_CELL_BYTES;
        count--;
    }
    pair |= pair << 16;
    words = (uint32_t)count / 2u;
    left = vcon_refusal_hook != NULL ? refused(words) : 0u;
    left += kernel_fill_words((uint32_t *)bytes, pair, words - left);
    for (at = (uint32_t *)bytes + (words - left); left > 0; left--) {
        *at++ = pair;
    }
    if (count % 2 != 0) {
        bytes += VCON_CELL_BYTES * (count - 1);
        bytes[0] = VCON_BLANK;
        bytes[1] = attr;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
