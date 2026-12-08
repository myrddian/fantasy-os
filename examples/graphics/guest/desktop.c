/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../demo.h"

#include <cons32_gfx.h>
#include <kernel.h>
#include <stdbool.h>
#include <stddef.h>

enum {
    RASTER_WIDTH = 1024,
    RASTER_HEIGHT = 768,
    CLIENT_X = 104,
    CLIENT_Y = 112,
    CLIENT_WIDTH = 2 * DEMO_SCENE_WIDTH,
    CLIENT_HEIGHT = 2 * DEMO_SCENE_HEIGHT,
    CLIENT_KEY = 0xFE,
};

static uint32_t scenery_tiles[DEMO_SCENERY_TILES * 8];
static uint32_t emblem_tiles[DEMO_EMBLEM_TILES * DEMO_EMBLEM_TILES * 8];
static uint16_t map0[DEMO_MAP_ENTRIES];
static uint16_t map1[DEMO_MAP_ENTRIES];
static uint32_t palette[57];
static Cons32GfxBackground hills = {CONS32_BG_CTRL(1, 2, 1, 0, 0, 0, 0), 0, 0, {0, 0, 0, 0}, 0, 0};
static Cons32GfxSprite emblem = {
    DEMO_SCENE_WIDTH / 2, DEMO_SCENE_HEIGHT / 2, DEMO_EMBLEM_PIVOT, DEMO_EMBLEM_PIVOT,
    DEMO_EMBLEM_BASE, DEMO_EMBLEM_TILES, DEMO_EMBLEM_TILES,
    CONS32_GFX_SPRITE_ENABLE | CONS32_GFX_SPRITE_AFFINE, 1, 2,
    {0, 0, 0, 0}, {0, 0, 0, 0},
};

static bool draw_desktop(void)
{
    Cons32GfxComposition composition = {
        3, CLIENT_X, CLIENT_Y, {CLIENT_X, CLIENT_Y, CLIENT_WIDTH, CLIENT_HEIGHT}, CLIENT_KEY,
    };
    return gfx_fill(0, 0, RASTER_WIDTH, RASTER_HEIGHT, 0x49) == CONS32_DEVICE_OK &&
           gfx_fill(96, 88, 656, 512, 0x6d) == CONS32_DEVICE_OK &&
           gfx_fill(CLIENT_X, CLIENT_Y, CLIENT_WIDTH, CLIENT_HEIGHT, CLIENT_KEY) == CONS32_DEVICE_OK &&
           gfx_fill(600, 400, 360, 300, 0x92) == CONS32_DEVICE_OK &&
           gfx_scene_compose(&composition) == CONS32_DEVICE_OK;
}

static bool load_palette(void)
{
    for (uint32_t index = 0; index < 57u; index++) {
        if (palette[index] != 0 && gfx_scene_palette_set(index, palette[index]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static bool load_scene(void)
{
    DemoScenery scenery = {scenery_tiles, map0, map1, palette};
    Cons32GfxBackground sky = {
        CONS32_BG_CTRL(1, 3, 1, 0, 0, 0, 0), 0, 0, {65536, 0, 0, 65536}, 0, 0,
    };
    demo_load_scenery(&scenery);
    demo_load_emblem(emblem_tiles, palette);
    return gfx_scene_size(DEMO_SCENE_WIDTH, DEMO_SCENE_HEIGHT, 0) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &sky) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK && load_palette() &&
           gfx_tile_upload(0, (const uint8_t *)scenery_tiles, sizeof(scenery_tiles)) == CONS32_DEVICE_OK &&
           gfx_tile_upload(DEMO_EMBLEM_BASE, (const uint8_t *)emblem_tiles,
                           sizeof(emblem_tiles)) == CONS32_DEVICE_OK &&
           gfx_map_upload(0, 0, map0, sizeof(map0)) == CONS32_DEVICE_OK &&
           gfx_map_upload(1, 0, map1, sizeof(map1)) == CONS32_DEVICE_OK;
}

static bool draw_scene(uint32_t frame)
{
    uint32_t angle = (frame * 3u) << 8;
    uint32_t phase = frame & 127u;
    uint32_t denominator = 128u + (phase > 64u ? 128u - phase : phase);
    int32_t sine = gfx_sin((int32_t)angle) * 256 / (int32_t)denominator;
    int32_t cosine = gfx_cos((int32_t)angle) * 256 / (int32_t)denominator;
    Cons32GfxMatrix matrix = {cosine, sine, -sine, cosine};
    uint32_t fence;

    hills.scroll_x = frame & 65535u;
    emblem.matrix = matrix;
    return gfx_scene_background(0, &hills) == CONS32_DEVICE_OK &&
           gfx_sprite_box(&matrix, DEMO_EMBLEM_SIZE, DEMO_EMBLEM_SIZE, DEMO_EMBLEM_PIVOT,
                          DEMO_EMBLEM_PIVOT, &emblem.box) == CONS32_DEVICE_OK &&
           gfx_scene_sprite(0, &emblem) == CONS32_DEVICE_OK &&
           gfx_scene_submit(&fence) == CONS32_DEVICE_OK && gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

int main(void)
{
    if (gfx_open(CONS32_GFX_DIRECT_1024, 0) != CONS32_DEVICE_OK) {
        return 1;
    }
    uint32_t frame;
    bool ready = draw_desktop() && load_scene() && gfx_wait_frame(&frame) == CONS32_DEVICE_OK;
    while (ready) {
        if (KeyAvail()) {
            int32_t key = GetChar();
            if (key == 'q' || key == 'Q' || key == 3) {
                return gfx_close() == CONS32_DEVICE_OK ? 0 : 1;
            }
        }
        ready = draw_scene(frame);
        frame = *CONS32_VIDEO_FRAME;
    }
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
