/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

#define GLYPH_WIDTH UINT32_C(8)
#define GLYPH_HEIGHT UINT32_C(16)

static void put_pixel(uint8_t *rgb, uint32_t x, uint32_t y, const uint8_t *entry)
{
    video_store_rgb(rgb + 3 * (CONS32_SCREEN_WIDTH * y + x), entry);
}

static const uint8_t *text_cell(const uint8_t *state, uint32_t x, uint32_t y)
{
    return state + CONS32_TEXT_OFFSET + 2 * (CONS32_TEXT_COLUMNS * y + x);
}

static void draw_cell(const uint8_t *state, uint8_t *rgb, uint32_t x, uint32_t y, bool opaque)
{
    const uint8_t *cell = text_cell(state, x, y);
    const uint8_t *palette = state + CONS32_PALETTE_OFFSET;
    const uint8_t *foreground = palette + 4 * (cell[1] & 15);
    const uint8_t *background = palette + 4 * (cell[1] >> 4);
    const uint8_t *glyph = state + CONS32_FONT_OFFSET + GLYPH_HEIGHT * cell[0];

    for (uint32_t row = 0; row < GLYPH_HEIGHT; row++) {
        for (uint32_t column = 0; column < GLYPH_WIDTH; column++) {
            bool set = (glyph[row] & (0x80u >> column)) != 0;
            if (set || opaque) {
                put_pixel(rgb, GLYPH_WIDTH * x + column, GLYPH_HEIGHT * y + row,
                          set ? foreground : background);
            }
        }
    }
}

static void draw_cursor(const uint8_t *state, uint8_t *rgb)
{
    uint32_t position = reg_read(state, CURSOR);
    uint32_t style = reg_read(state, CURSOR_STYLE);
    uint32_t x = position & 0xff;
    uint32_t y = (position >> 8) & 0xff;

    /* A visible blinking cursor is always shown in an exported frame. */
    if ((style & 1) == 0 || x >= CONS32_TEXT_COLUMNS || y >= CONS32_TEXT_ROWS) {
        return;
    }

    uint32_t first = (style >> 8) & 15;
    uint32_t last = (style >> 12) & 15;
    const uint8_t *cell = text_cell(state, x, y);
    const uint8_t *color = state + CONS32_PALETTE_OFFSET + 4 * (cell[1] & 15);
    for (uint32_t row = first; row <= last; row++) {
        for (uint32_t column = 0; column < GLYPH_WIDTH; column++) {
            put_pixel(rgb, GLYPH_WIDTH * x + column, GLYPH_HEIGHT * y + row, color);
        }
    }
}

void video_draw_text(const uint8_t *state, uint8_t *rgb, bool opaque)
{
    for (uint32_t y = 0; y < CONS32_TEXT_ROWS; y++) {
        for (uint32_t x = 0; x < CONS32_TEXT_COLUMNS; x++) {
            draw_cell(state, rgb, x, y, opaque);
        }
    }
    draw_cursor(state, rgb);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
