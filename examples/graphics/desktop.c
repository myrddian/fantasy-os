/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo.h"

#include <cons32_affine.h>

enum {
    RASTER_WIDTH = 1024,
    RASTER_HEIGHT = 768,
    CLIENT_X = 104,
    CLIENT_Y = 112,
    CLIENT_WIDTH = 2 * DEMO_SCENE_WIDTH,
    CLIENT_HEIGHT = 2 * DEMO_SCENE_HEIGHT,
    CLIENT_KEY = 0xFE,
};

static void fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t index)
{
    volatile uint32_t *raster = (volatile uint32_t *)CONS32_HIRES_FRAMEBUFFER;
    uint32_t pixels = index * 0x01010101u;
    uint32_t words = width / 4;
    volatile uint32_t *start = raster + y * (RASTER_WIDTH / 4) + x / 4;

    // All rectangle boundaries are word-aligned. Set up each row's pointers
    // once so the inner loop only writes consecutive raster words.
    for (uint32_t row = 0; row < height; ++row) {
        volatile uint32_t *pixel = start;
        volatile uint32_t *end = start + words;
        for (; pixel != end; ++pixel) {
            *pixel = pixels;
        }
        start += RASTER_WIDTH / 4;
    }
}

static void draw_desktop(void)
{
    *CONS32_VIDEO_RASTER = 1;
    fill_rect(0, 0, RASTER_WIDTH, RASTER_HEIGHT, 0x49);
    fill_rect(96, 88, 656, 512, 0x6D);
    fill_rect(CLIENT_X, CLIENT_Y, CLIENT_WIDTH, CLIENT_HEIGHT, CLIENT_KEY);
    fill_rect(600, 400, 360, 300, 0x92);

    *CONS32_VIDEO_SCENE_SIZE = CONS32_PACK_XY(DEMO_SCENE_WIDTH, DEMO_SCENE_HEIGHT);
    *CONS32_PRESENT_ORIGIN = CONS32_PACK_XY(CLIENT_X, CLIENT_Y);
    *CONS32_PRESENT_CLIP_ORIGIN = CONS32_PACK_XY(CLIENT_X, CLIENT_Y);
    *CONS32_PRESENT_CLIP_SIZE = CONS32_PACK_XY(CLIENT_WIDTH, CLIENT_HEIGHT);
    *CONS32_PRESENT_KEY = CLIENT_KEY;
    *CONS32_PRESENT_CONTROL = 3;
}

static void submit_scene(uint32_t frame)
{
    volatile uint32_t *sprite = CONS32_SPRITE(0);
    int32_t matrix[4];
    uint32_t box[2];

    *CONS32_BG_SCROLL(0) = CONS32_PACK_XY(frame, 0);
    demo_sprite_matrix(frame, matrix);
    cons32_sprite_affine_box(matrix, DEMO_EMBLEM_SIZE, DEMO_EMBLEM_SIZE,
                             DEMO_EMBLEM_PIVOT, DEMO_EMBLEM_PIVOT, box);
    for (int word = 0; word < 4; ++word) {
        sprite[4 + word] = (uint32_t)matrix[word];
    }
    sprite[8] = box[0];
    sprite[9] = box[1];
    *CONS32_VIDEO_SUBMIT = 1;
}

int main(void)
{
    draw_desktop();
    DemoScenery scenery = {
        (volatile uint32_t *)CONS32_TILE_RAM, CONS32_MAP(0), CONS32_MAP(1), CONS32_SCENE_PALETTE,
    };
    demo_load_scenery(&scenery);
    demo_load_emblem(scenery.tiles + 8 * DEMO_EMBLEM_BASE, scenery.palette);
    *CONS32_BG_CONTROL(0) = CONS32_BG_CTRL(1, 2, 1, 0, 0, 0, 0);
    *CONS32_BG_CONTROL(1) = CONS32_BG_CTRL(1, 3, 1, 0, 0, 0, 0);
    volatile uint32_t *sprite = CONS32_SPRITE(0);
    sprite[0] = CONS32_PACK_XY(DEMO_SCENE_WIDTH / 2, DEMO_SCENE_HEIGHT / 2);
    sprite[1] = CONS32_PACK_XY(DEMO_EMBLEM_PIVOT, DEMO_EMBLEM_PIVOT);
    sprite[2] = CONS32_SPRITE_SIZE(DEMO_EMBLEM_BASE, DEMO_EMBLEM_TILES, DEMO_EMBLEM_TILES);
    sprite[3] = CONS32_SPRITE_CTRL(1, 1, 0, 0, 1, 2);

    for (;;) {
        while ((*CONS32_VIDEO_STATUS & 3u) != 0) {
        }
        uint32_t frame = *CONS32_VIDEO_FRAME;
        submit_scene(frame);
        while (*CONS32_VIDEO_FRAME == frame) {
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
