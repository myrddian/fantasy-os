/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_IDENTITY_SCENE_ASSETS_H
#define CONS32_TEST_LIBGFX_IDENTITY_SCENE_ASSETS_H

#include "identity.h"

/* What the scene identity programs draw with: 64 tiles, two maps and the calls that set a
 * layer or a sprite. Tile 0 is transparent and tile 1 solid; the others have every colour of a
 * bank and transparent pixels. A map entry flips its tile and picks its bank by its place. */

#define ART_TILES 64u
#define SPRITE_TILE 3000u /* sprites take their tiles from here, in no background's block */
#define KEY 5u /* the raster colour that the scene shows through */
#define PART(call) do { int32_t line_ = (call); if (line_ != 0) return line_; } while (0)

static uint32_t art[ART_TILES][8];
static uint16_t cells[64u * 32u];

static void art_make(void)
{
    uint32_t seed = 0x2F6E2B1Du;

    for (uint32_t t = 2; t < ART_TILES; t++) {
        for (uint32_t row = 0; row < 8u; row++) {
            seed = seed * 1664525u + 1013904223u;
            art[t][row] = seed ^ (seed >> 11);
        }
        art[t][t & 7u] &= 0x0FF00FF0u;
    }
    for (uint32_t row = 0; row < 8u; row++) {
        art[1][row] = 0x11111111u;
    }
}

static void cells_make(uint32_t count, uint32_t salt)
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t tile = (i * 7u + salt) % ART_TILES;
        cells[i] = (uint16_t)(tile | ((i / 5u) & 3u) << 10 | ((i / 3u + salt) & 15u) << 12);
    }
}

/* The art in block 0, in block 1 from another tile on, and where the sprites read it. BG0's map
 * is 32 x 32 and BG1's 64 x 32. */
static int32_t stores_fill(void)
{
    art_make();
    OK(gfx_tile_upload(0, (const uint8_t *)art, sizeof(art)));
    OK(gfx_tile_upload(1024, (const uint8_t *)art[9], sizeof(art) - 9u * 32u));
    OK(gfx_tile_upload(SPRITE_TILE, (const uint8_t *)art, sizeof(art)));
    cells_make(32u * 32u, 0);
    OK(gfx_map_upload(0, 0, cells, 2u * 32u * 32u));
    cells_make(64u * 32u, 11);
    OK(gfx_map_upload(1, 0, cells, 2u * 64u * 32u));
    return 0;
}

static int32_t layer_set(uint32_t layer, uint32_t control, uint32_t x, uint32_t y,
                         const Cons32GfxMatrix *matrix)
{
    Cons32GfxBackground background = {control, x, y, {65536, 0, 0, 65536}, 40 << 16, 25 << 16};

    if (matrix != NULL) {
        background.matrix = *matrix;
    }
    OK(gfx_scene_background(layer, &background));
    return 0;
}

/* A square sprite of `size` tiles with its pivot at (4, 4). */
static int32_t sprite_set(uint32_t index, int32_t x, int32_t y, uint32_t size, uint32_t flags,
                          uint32_t priority)
{
    Cons32GfxSprite sprite = {x, y, 4, 4, SPRITE_TILE + (index & 3u) * 5u, size, size,
                              CONS32_GFX_SPRITE_ENABLE | flags, priority, index & 15u,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_scene_sprite(index, &sprite));
    return 0;
}

/* Submits the scene, waits until it is shown and posts checkpoint n. */
static int32_t scene_show(uint32_t n)
{
    uint32_t fence = 0;

    OK(gfx_scene_submit(&fence));
    OK(gfx_scene_wait(fence));
    (void)gfx_checkpoint(n);
    return 0;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
