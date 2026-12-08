/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

/* The glyph plane's scanout, peripherals v10. On each raster row the plane makes one map read and
 * one glyph-row read per visible cell, as a block-RAM pipeline does, and draws over the raster
 * and scene pixels already composed in that row. */

#define GLYPH_MAP_STRIDE UINT32_C(512)
#define GLYPH_NUMBER_MASK UINT32_C(0xfff)
#define GLYPH_TRANSPARENT (UINT32_C(1) << 28)

/* Bits 11:0 glyph, 19:12 foreground, 27:20 background, 28 transparent. 31:29 are ignored. */
static uint32_t glyph_row_bits(const VideoGlyphFrame *frame, uint32_t cell, uint32_t row)
{
    uint32_t glyph = (frame->font + (cell & GLYPH_NUMBER_MASK)) * frame->glyph_bytes;
    /* The glyph size divides 32,768, so a whole glyph lies on one side of the wrap. */
    const uint8_t *bytes = frame->glyphs + glyph % CONS32_GLYPH_RAM_BYTES;
    if (frame->cell_width == 8) {
        return bytes[row];
    }
    return (uint32_t)bytes[2 * row] << 8 | bytes[2 * row + 1];
}

static void draw_cell_row(const VideoGlyphFrame *frame, const uint8_t *palette, uint8_t *rgb,
                          int32_t left, uint32_t width, uint32_t cell, uint32_t bits)
{
    const uint8_t *foreground = palette + 4 * ((cell >> 12) & 0xff);
    const uint8_t *background = palette + 4 * ((cell >> 20) & 0xff);
    bool opaque = (cell & GLYPH_TRANSPARENT) == 0;
    uint32_t top_bit = UINT32_C(1) << (frame->cell_width - 1);

    for (uint32_t i = 0; i < frame->cell_width; i++) {
        int32_t x = left + (int32_t)i;
        if (x < 0) {
            continue;
        }
        if ((uint32_t)x >= width) {
            return;
        }
        bool set = (bits & (top_bit >> i)) != 0;
        if (set || opaque) {
            video_store_rgb(rgb + 3 * (uint32_t)x, set ? foreground : background);
        }
    }
}

void video_glyph_compose_row(const VideoGlyphFrame *frame, const uint8_t *palette, uint8_t *rgb,
                             int32_t y, uint32_t width)
{
    int32_t py = y - frame->origin_y;
    if (py < 0 || py >= (int32_t)(frame->rows * frame->cell_height)) {
        return;
    }

    uint32_t cy = (uint32_t)py / frame->cell_height;
    uint32_t gy = (uint32_t)py % frame->cell_height;
    const uint8_t *map_row = frame->map + GLYPH_MAP_STRIDE * cy;
    /* Cells wholly left of x 0 are skipped. Cells at or past the right edge are not drawn. */
    uint32_t first = frame->origin_x < 0 ? (uint32_t)(-frame->origin_x) / frame->cell_width : 0;
    for (uint32_t cx = first; cx < frame->columns; cx++) {
        int32_t left = frame->origin_x + (int32_t)(cx * frame->cell_width);
        if (left >= (int32_t)width) {
            return;
        }
        uint32_t cell = le_read(map_row + 4 * cx);
        uint32_t bits = glyph_row_bits(frame, cell, gy);
        draw_cell_row(frame, palette, rgb, left, width, cell, bits);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
