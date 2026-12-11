/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_IDENTITY_TEXT_H
#define CONS32_TEST_LIBG2_IDENTITY_TEXT_H

#include <cons32.h>
#include <stdint.h>

/* What the twins of identity_text (plan Task 8) both draw in the 1024 mode: text_g1.c with
 * LIBGFX's gfx_text in a buffered session on a V1 machine and text_g2.c as TEXT commands of a
 * draw list on a V2 machine, nine checkpoints. A frame fills the page, then draws its
 * operations; a TEXT operation's glyphs are `count` bytes of text_glyphs from `first`. Frames 4
 * and 5 are the same table, drawn in two consecutive frames (the draw list names one atlas copy,
 * then the other). Before frame 6 both twins change glyph 'A' in Font RAM and reload the font.
 * Frames 7 to 9 change one string in consecutive frames, so each copy is drawn after a change
 * that the other copy saw first: it grows by a glyph, then one of its glyphs changes. */

enum { TEXT_CLIP = 1, TEXT_FILL, TEXT_TEXT };

#define TEXT_PAGE_W 1024
#define TEXT_PAGE_H 768
#define TEXT_OPAQUE 0x10000u /* color: fg in 7:0, bg in 15:8 */
#define TEXT_CHECKPOINTS 9u
#define TEXT_GLYPHS 160u
#define TEXT_OPS 13u /* every operation of every table, by `id` */
#define TEXT_EDITED 75u /* the glyph text_before_frame changes before frame 9 */
#define TEXT_CHANGED 'A'

typedef struct {
    uint8_t id, op, mode;
    int16_t x, y, w, h; /* a TEXT's w is its glyph count */
    uint32_t color;
    uint16_t first;
} TextOp;

typedef struct {
    uint32_t background, count;
    const TextOp *ops;
} TextFrame;

/* One glyph, 'A'. */
static const TextOp text_one[] = {
    {0, TEXT_TEXT, 0, 10, 10, 1, 16, 15u | 4u << 8 | TEXT_OPAQUE, 60},
};

/* Five glyphs, transparent; 128 glyphs, opaque, the page's width. */
static const TextOp text_long[] = {
    {1, TEXT_TEXT, 0, 20, 40, 5, 16, 14u, 1},
    {2, TEXT_TEXT, 0, 0, 100, 128, 16, 2u | 3u << 8 | TEXT_OPAQUE, 6},
};

/* Under a clip whose left edge cuts the first glyph four pixels in. */
static const TextOp text_clipped[] = {
    {3, TEXT_CLIP, 0, 100, 50, 300, 100, 0, 0},
    {4, TEXT_TEXT, 0, 96, 60, 10, 16, 15u | 5u << 8 | TEXT_OPAQUE, 20},
    {5, TEXT_TEXT, 0, 380, 90, 6, 16, 9u, 30},
    {6, TEXT_CLIP, 0, 0, 0, TEXT_PAGE_W, TEXT_PAGE_H, 0, 0},
};

/* Opaque text in XOR over a fill: a FILL of the box and a transparent EXPAND. */
static const TextOp text_xor[] = {
    {7, TEXT_FILL, 0, 20, 20, 200, 40, 0x33u, 0},
    {8, TEXT_TEXT, 1, 30, 30, 12, 16, 0x0Fu | 0xF0u << 8 | TEXT_OPAQUE, 40},
    {9, TEXT_TEXT, 2, 30, 200, 7, 16, 0x81u, 52},
};

/* Glyph 'A' after the font changed: frame 1's command again, whose place the draw list already
 * holds, and new ones, opaque and transparent. */
static const TextOp text_reloaded[] = {
    {0, TEXT_TEXT, 0, 10, 10, 1, 16, 15u | 4u << 8 | TEXT_OPAQUE, 60},
    {10, TEXT_TEXT, 0, 50, 300, 3, 16, 7u | 1u << 8 | TEXT_OPAQUE, 60},
    {11, TEXT_TEXT, 3, 50, 340, 4, 16, 12u, 60},
};

/* One command in three consecutive frames: 10 glyphs, 11, and 11 with glyph 5 changed. */
static const TextOp text_ten[] = {
    {12, TEXT_TEXT, 0, 200, 500, 10, 16, 11u | 6u << 8 | TEXT_OPAQUE, 70},
};
static const TextOp text_eleven[] = {
    {12, TEXT_TEXT, 0, 200, 500, 11, 16, 11u | 6u << 8 | TEXT_OPAQUE, 70},
};

#define TEXT_COUNT(table) (uint32_t)(sizeof(table) / sizeof(table[0]))

static const TextFrame text_frames[TEXT_CHECKPOINTS] = {
    {0x21u, TEXT_COUNT(text_one), text_one},
    {0x30u, TEXT_COUNT(text_long), text_long},
    {0x40u, TEXT_COUNT(text_clipped), text_clipped},
    {0x55u, TEXT_COUNT(text_xor), text_xor},
    {0x55u, TEXT_COUNT(text_xor), text_xor},
    {0x60u, TEXT_COUNT(text_reloaded), text_reloaded},
    {0x70u, TEXT_COUNT(text_ten), text_ten},
    {0x70u, TEXT_COUNT(text_eleven), text_eleven},
    {0x70u, TEXT_COUNT(text_eleven), text_eleven},
};

static uint32_t text_palette[256];
static uint8_t text_glyphs[TEXT_GLYPHS];

/* Every palette entry its own colour; glyphs through the printable range, 'A' at 60 to 63. */
static void text_data(void)
{
    for (uint32_t i = 0; i < 256u; i++) {
        text_palette[i] = ((i * 0x030507u) ^ 0x204060u) & 0xFFFFFFu;
    }
    for (uint32_t i = 0; i < TEXT_GLYPHS; i++) {
        text_glyphs[i] = (uint8_t)(33u + (i * 7u) % 94u);
    }
    for (uint32_t i = 60; i < 64u; i++) {
        text_glyphs[i] = TEXT_CHANGED;
    }
}

/* What both twins change before frame `index`, from 0: Font RAM's glyph 'A' before frame 6,
 * when it returns 1 and the twin reloads its font, and a glyph of frame 9's string. */
static int32_t text_before_frame(uint32_t index)
{
    if (index == 5u) {
        for (uint32_t row = 0; row < 16u; row++) {
            CONS32_FONT_RAM[TEXT_CHANGED * 16u + row] = (uint8_t)(0x81u ^ (row * 0x13u));
        }
        return 1;
    }
    if (index == 8u) {
        text_glyphs[TEXT_EDITED] = 'Z';
    }
    return 0;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
