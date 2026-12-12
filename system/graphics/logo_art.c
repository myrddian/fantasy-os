/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "logo_art.h"

#include <string.h>

/* The COPPER-BLITTER title, drawn into tiles at start, for the V1 demo's scene layer (logo.c)
 * and the V2 demo's bitmap asset (v2/copblit_v2.c). */

#define GLYPH_TOP 19
#define GLYPH_LEFT 8
#define GLYPH_PITCH 18
#define GLYPH_SCALE 3
#define LETTER_COUNT 14

/* The letters use a five-bit row, with the leftmost pixel in bit 4. */
static const uint8_t glyphs[10][7] = {
    {15, 24, 16, 16, 16, 24, 15}, /* C */
    {14, 27, 17, 17, 17, 27, 14}, /* O */
    {30, 19, 19, 30, 16, 16, 16}, /* P */
    {31, 16, 16, 30, 16, 16, 31}, /* E */
    {30, 19, 19, 30, 22, 19, 17}, /* R */
    {0, 0, 0, 31, 0, 0, 0},       /* - */
    {30, 19, 19, 30, 19, 19, 30}, /* B */
    {16, 16, 16, 16, 16, 16, 31}, /* L */
    {31, 4, 4, 4, 4, 4, 31},      /* I */
    {31, 4, 4, 4, 4, 4, 4},       /* T */
};

static const uint8_t title[LETTER_COUNT] = {0, 1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 9, 3, 4};

static uint32_t *tiles_out;

static void plot(uint32_t x, uint32_t y, uint32_t color)
{
    uint32_t tile = 1 + (y >> 3) * LOGO_TILES_W + (x >> 3);
    uint32_t offset = 32 * tile + 4 * (y & 7u) + ((x & 7u) >> 1);
    uint32_t shift = (x & 1u) * 4;
    uint8_t *tiles = (uint8_t *)tiles_out;
    uint32_t old = tiles[offset];
    tiles[offset] = (uint8_t)((old & ~(15u << shift)) | (color << shift));
}

static void glyph_block(uint32_t x, uint32_t y, bool shadow, bool top, bool left)
{
    for (uint32_t row = 0; row < GLYPH_SCALE; row++) {
        for (uint32_t column = 0; column < GLYPH_SCALE; column++) {
            uint32_t color = ((row == 0 && top) || (column == 0 && left)) ? 3 : 1;
            plot(x + column, y + row, shadow ? 2 : color);
        }
    }
}

static void paint_glyph(const uint8_t *glyph, uint32_t x, uint32_t y, bool shadow)
{
    for (uint32_t row = 0; row < 7; row++) {
        uint32_t above = row == 0 ? 0 : glyph[row - 1];
        uint32_t bits = glyph[row];
        for (uint32_t column = 0; column < 5; column++) {
            uint32_t mask = 16u >> column;
            if ((bits & mask) != 0) {
                glyph_block(x + GLYPH_SCALE * column, y + GLYPH_SCALE * row, shadow,
                            (above & mask) == 0, (bits & (mask << 1)) == 0);
            }
        }
    }
}

/* The logo as 4-bit tiles (tile 0 blank) and a map of LOGO_MAP_WIDTH columns: a drop shadow in
 * colour 2 under letters of colour 1 with colour 3 on their top and left edges. */
void demo_logo_build(uint32_t *tiles, uint16_t *map)
{
    uint32_t tile = 1;

    tiles_out = tiles;
    memset(tiles, 0, LOGO_TILE_WORDS * sizeof(uint32_t));
    for (uint32_t row = 0; row < LOGO_TILES_H; row++) {
        for (uint32_t column = 0; column < LOGO_MAP_WIDTH; column++) {
            map[row * LOGO_MAP_WIDTH + column] = column < LOGO_TILES_W ? (uint16_t)tile++ : 0;
        }
    }
    for (uint32_t letter = 0; letter < LETTER_COUNT; letter++) {
        uint32_t x = GLYPH_LEFT + GLYPH_PITCH * letter;
        paint_glyph(glyphs[title[letter]], x + 2, GLYPH_TOP + 2, true);
    }
    for (uint32_t letter = 0; letter < LETTER_COUNT; letter++) {
        uint32_t x = GLYPH_LEFT + GLYPH_PITCH * letter;
        paint_glyph(glyphs[title[letter]], x, GLYPH_TOP, false);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
