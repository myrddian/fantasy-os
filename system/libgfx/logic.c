/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The session's logic mode on the CPU paths (spec/abi/libgfx-v1.md#blitter-v2). The Blitter
 * combines each written byte with the old one through the same 2-bit function, so a call gives
 * the same bytes whichever path draws it. The function is bitwise, so it serves a byte or a word
 * of four bytes alike. */
uint32_t gfx_logic(uint32_t old, uint32_t incoming)
{
    switch (gfx_state.logic) {
    case CONS32_GFX_XOR:
        return old ^ incoming;
    case CONS32_GFX_AND:
        return old & incoming;
    case CONS32_GFX_OR:
        return old | incoming;
    }
    return incoming;
}

/* Writes one byte in the session's mode: a store in replace, a read-modify-write otherwise. */
void gfx_plot(uint32_t address, uint32_t value)
{
    volatile uint8_t *pixel = (volatile uint8_t *)address;
    if (gfx_state.logic == CONS32_GFX_REPLACE) {
        *pixel = (uint8_t)value;
        return;
    }
    *pixel = (uint8_t)gfx_logic(*pixel, value);
}

/* Whole words of a span in a logic mode, with the mode chosen once for the run. XOR, the mode
 * that rubber-banding uses, is unrolled four words a pass, since a loop pass costs about as much
 * as several stores; AND and OR keep a plain loop, which keeps the library small (every byte of
 * it costs a program's load). The caller never passes replace. */
static void words_logic(volatile uint32_t *pixels, uint32_t count, uint32_t word)
{
    volatile uint32_t *end = pixels + count;
    if (gfx_state.logic == CONS32_GFX_XOR) {
        for (; end - pixels >= 4; pixels += 4) {
            pixels[0] ^= word;
            pixels[1] ^= word;
            pixels[2] ^= word;
            pixels[3] ^= word;
        }
        for (; pixels != end; ++pixels) {
            *pixels ^= word;
        }
        return;
    }
    bool masking = gfx_state.logic == CONS32_GFX_AND;
    for (; pixels != end; ++pixels) {
        *pixels = masking ? *pixels & word : *pixels | word;
    }
}

/* A span in a logic mode: bytes to a word boundary, then whole words, then the tail. */
void gfx_span_logic(uint32_t address, uint32_t width, uint32_t color)
{
    while (width && (address & 3u)) {
        gfx_plot(address++, color);
        --width;
    }
    uint32_t words = width / 4u;
    words_logic((volatile uint32_t *)address, words, color * 0x01010101u);
    address += 4u * words;
    width -= 4u * words;
    while (width) {
        gfx_plot(address++, color);
        --width;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
