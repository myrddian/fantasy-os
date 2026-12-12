/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_IDENTITY_SCENE_ASSETS_H
#define CONS32_TEST_LIBGFX_IDENTITY_SCENE_ASSETS_H

#include "identity.h"

/* What the scene identity programs draw with: 64 tiles, two maps, the calls that set a layer
 * or a sprite, and the session's start and first scenes, which both programs have. Tile 0 is
 * transparent and tile 1 solid; the others have every colour of a bank and transparent pixels.
 * A map entry flips its tile and picks its bank by its place. */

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

#define BG_ON(priority, width, block) CONS32_BG_CTRL(1, priority, width, 0, block, 0, 0)
#define BG_AFFINE 0x1000u
#define BG_WRAP 0x2000u

static const Cons32GfxMatrix turned = {0xC000, 0x5000, -0x5000, 0xC000};
static const Cons32GfxMatrix shrunk = {0x28000, 0x4000, -0x4000, 0x28000};

/* The raster, on both pages: the key colour with bars of other colours over it, which cover the
 * scene where they lie. */
static int32_t raster(void)
{
    for (uint32_t page = 0; page < 2u; page++) {
        OK(gfx_fill(0, 0, 640, 480, KEY));
        for (int32_t i = 0; i < 8; i++) {
            OK(gfx_fill(80 * i + 10, 0, 12, 480, 0x20u + 9u * (uint32_t)i));
            OK(gfx_fill(0, 60 * i + 20, 640, 3, 0x90u + 5u * (uint32_t)i));
        }
        OK(gfx_present(NULL));
    }
    return 0;
}

static int32_t whole_screen(void)
{
    Cons32GfxComposition whole = {1, 0, 0, {0, 0, 640, 480}, KEY};

    OK(gfx_scene_compose(&whole));
    return 0;
}

/* Checkpoints 1 to 3. */
static int32_t layers(void)
{
    OK(gfx_scene_size(640, 480, 0x53));
    PART(whole_screen());
    PART(scene_show(1));
    PART(layer_set(0, BG_ON(2, 0, 0), 13, 7, NULL));
    PART(scene_show(2));
    PART(layer_set(0, 0, 0, 0, NULL));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE | BG_WRAP, 0, 0, &turned));
    return scene_show(3);
}

/* Checkpoint n: map entries 1 to 4, an odd start and an even end, then twenty single entries
 * at odd places, which is more than the V2 driver stages at once. One of them is written twice,
 * and whole words are then written over the last two, which the driver still has staged. */
static int32_t odd_entries(uint32_t n)
{
    static const uint16_t four[4] = {0x1003, 0x2407, 0x3809, 0x4C0B};
    uint16_t entry;

    OK(gfx_sprites_disable(0, 128));
    PART(layer_set(1, 0, 0, 0, NULL));
    PART(layer_set(0, BG_ON(2, 0, 0), 0, 0, NULL));
    OK(gfx_map_upload(0, 1, four, sizeof(four)));
    for (uint32_t i = 0; i < 20u; i++) {
        entry = (uint16_t)(0x5001u + 3u * i);
        OK(gfx_map_upload(0, 33u + 2u * i, &entry, 2));
    }
    entry = 0x7002;
    OK(gfx_map_upload(0, 35, &entry, 2));
    OK(gfx_map_upload(0, 68, four, sizeof(four)));
    return scene_show(n);
}

/* A buffered 640 session with both palettes set, the raster drawn and the stores filled. */
static int32_t scene_session(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(identity_palette());
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_scene_palette_set(i, ((i * 0x070B0Du) ^ 0x503010u) & 0xFFFFFFu));
    }
    PART(raster());
    return stores_fill();
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
