/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <string.h>

#define MAP_WIDTH 64u
#define GLYPH_TOP 19
#define GLYPH_LEFT 8
#define GLYPH_PITCH 18
#define GLYPH_SCALE 3
#define LETTER_COUNT 14
#define LOGO_TILES_W (LOGO_WIDTH / 8)
#define LOGO_TILES_H (LOGO_HEIGHT / 8)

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

static uint32_t logo_tiles[8 * (1 + LOGO_TILES_W * LOGO_TILES_H)];
static uint16_t logo_map[MAP_WIDTH * LOGO_TILES_H];

static const uint8_t title[LETTER_COUNT] = {0, 1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 9, 3, 4};

static void plot(uint32_t x, uint32_t y, uint32_t color)
{
    uint32_t tile = 1 + (y >> 3) * LOGO_TILES_W + (x >> 3);
    uint32_t offset = 32 * tile + 4 * (y & 7u) + ((x & 7u) >> 1);
    uint32_t shift = (x & 1u) * 4;
    uint8_t *tiles = (uint8_t *)logo_tiles;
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

static void build_logo(void)
{
    uint32_t tile = 1;

    memset(logo_tiles, 0, sizeof(logo_tiles));
    for (uint32_t row = 0; row < LOGO_TILES_H; row++) {
        for (uint32_t column = 0; column < MAP_WIDTH; column++) {
            logo_map[row * MAP_WIDTH + column] = column < LOGO_TILES_W ? (uint16_t)tile++ : 0;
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

bool demo_setup_logo(void)
{
    Cons32GfxBackground logo = {CONS32_BG_CTRL(1, 0, 1, 0, 0, 0, 0), 0, 0, {0, 0, 0, 0}, 0, 0};
    Cons32GfxBackground disabled = {0, 0, 0, {0, 0, 0, 0}, 0, 0};
    build_logo();
    return gfx_scene_size(LOGO_WIDTH, LOGO_HEIGHT, 0) == CONS32_DEVICE_OK &&
           gfx_scene_background(0, &logo) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &disabled) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK &&
           gfx_tile_upload(0, (const uint8_t *)logo_tiles, sizeof(logo_tiles)) == CONS32_DEVICE_OK &&
           gfx_map_upload(0, 0, logo_map, sizeof(logo_map)) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
