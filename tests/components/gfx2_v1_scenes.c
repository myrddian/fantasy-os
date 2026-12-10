/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_v1_scenes.h"

#include "video_copper_test.h"

#include "../../hardware/devices/video_internal.h"

#include <stdlib.h>
#include <string.h>

/* The V1 scenes of the equivalence suite, set up through the V1 bus. Tiles and maps hold fixed
 * noise, so a pixel sampled one texel off, from another tile, bank or layer, differs somewhere. */

#define BACKDROP_REG UINT32_C(0xf005c018)
#define BG0_CONTROL_REG UINT32_C(0xf005c040)
#define BG0_SCROLL_REG UINT32_C(0xf005c044)
#define BG1_CONTROL_REG UINT32_C(0xf005c060)
#define BG1_MATRIX_REG UINT32_C(0xf005c068)

#define XY(x, y) ((uint32_t)(y) << 16 | ((uint32_t)(x) & 0xffffu))
#define BG1_BLOCK1 UINT32_C(0x101) /* Enabled at priority 0, 32 x 32 tiles, tile block 1. */
#define BG1_AFFINE UINT32_C(0x1000)
#define BG1_WRAP UINT32_C(0x2000)

uint32_t v1_scene_noise(uint32_t value)
{
    value ^= value >> 16;
    value *= UINT32_C(0x7feb352d);
    value ^= value >> 15;
    value *= UINT32_C(0x846ca68b);
    return value ^ value >> 16;
}

/* A reset V1 machine whose tiles and maps hold noise. One tile pixel in four is transparent, so
 * every layer shows through the ones above it; map entries take every tile, flip and bank. */
uint8_t *v1_scene_machine(void)
{
    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    for (uint32_t i = 0; i < CONS32_MAP_OFFSET - CONS32_TILE_OFFSET; i++) {
        uint32_t noise = v1_scene_noise(i);
        uint32_t low = (noise & 3u) ? (noise >> 8) & 0x0fu : 0;
        uint32_t high = (noise & 12u) ? (noise >> 12) & 0xf0u : 0;
        v1[CONS32_TILE_OFFSET + i] = (uint8_t)(high | low);
    }
    for (uint32_t i = 0; i < CONS32_SPRITE_OFFSET - CONS32_MAP_OFFSET; i++) {
        v1[CONS32_MAP_OFFSET + i] = (uint8_t)v1_scene_noise(UINT32_C(0x40000) + i);
    }
    return v1;
}

/* BG0 64 x 32 tiles at priority 2 with scroll (13, 250), BG1 32 x 32 with tile block 1 at
 * priority 0, and backdrop 21. */
void v1_scene_base(uint8_t *v1)
{
    copper_write(v1, BG0_CONTROL_REG, 0x015);
    copper_write(v1, BG0_SCROLL_REG, XY(13, 250));
    copper_write(v1, BG1_CONTROL_REG, BG1_BLOCK1);
    copper_write(v1, BACKDROP_REG, 0x21);
}

/* BG1 affine over the base scene: a turn of 45 degrees about (-37.5, 12.25). */
static void scene_affine(uint8_t *v1, uint32_t wrap)
{
    static const uint32_t matrix[6] = {0x0000B505, 0xFFFF4AFB, 0x0000B505,
                                       0x0000B505, 0xFFDA8000, 0x000C4000};
    v1_scene_base(v1);
    copper_write(v1, BG1_CONTROL_REG, BG1_BLOCK1 | BG1_AFFINE | wrap);
    for (uint32_t i = 0; i < 6; i++) {
        copper_write(v1, BG1_MATRIX_REG + 4 * i, matrix[i]);
    }
}

void v1_scene_affine_clipped(uint8_t *v1)
{
    scene_affine(v1, 0);
}

void v1_scene_affine_wrapped(uint8_t *v1)
{
    scene_affine(v1, BG1_WRAP);
}

/* Twelve sprites, three to a priority, over the base scene. Word 3 holds the enable in bit 0,
 * affine in 1, the flips in 2 and 3, the priority in 5:4 and the bank in 11:8. Sprites 0, 1, 2
 * and 8 overlap; 3 and 11 start left of and above the scene, 4 and 10 leave it on the right, 5
 * at the bottom, 6 on the left and 7 at the top. Sprite 5's tiles run past 8,191 to tile 0.
 * Sprite 8 is scaled by two about its centre and sprite 9 turned by 45 degrees; 10 is sheared
 * and flipped, and 11 scaled by 1.5. */
static const uint32_t sprite_words[12][10] = {
    {XY(100, 100), 0, 0x03030040, 0x101},
    {XY(110, 110), 0, 0x07070100, 0x205},
    {XY(120, 120), XY(8, 8), 0x01030200, 0x319},
    {XY(-10, -20), 0, 0x07070300, 0x41D},
    {XY(620, 200), 0, 0x03030400, 0x521},
    {XY(300, 470), 0, 0x03031FFE, 0x621},
    {XY(5, 240), XY(20, 3), 0x03030600, 0x731},
    {XY(400, -8), 0, 0x03030700, 0x835},
    {XY(200, 150), XY(16, 16), 0x03030800, 0x903, 0x8000, 0, 0, 0x8000, XY(-32, -32), XY(63, 63)},
    {XY(330, 250), XY(32, 32), 0x07070900, 0xA13, 0x0000B505, 0xFFFF4AFB, 0x0000B505, 0x0000B505,
     XY(-46, -46), XY(91, 91)},
    {XY(630, 210), 0, 0x03030A00, 0xB2F, 0x10000, 0x4000, 0, 0x10000, XY(-20, -10), XY(59, 49)},
    {XY(-5, -5), XY(10, 10), 0x07070B00, 0xC33, 0xAAAB, 0, 0, 0xAAAB, XY(-30, -30), XY(99, 99)},
};

static void put_sprites(uint8_t *v1)
{
    for (uint32_t i = 0; i < 12; i++) {
        uint32_t words[16] = {0};
        memcpy(words, sprite_words[i], sizeof sprite_words[i]);
        assert(put_sprite(v1, 5 * i, words) != NULL);
    }
}

void v1_scene_sprites(uint8_t *v1)
{
    v1_scene_base(v1);
    put_sprites(v1);
}

/* Three 512 x 512 sprites and a small one. The first takes 512 x 480 of the budget of 393,216
 * samples, the second does not fit, and everything after a dropped sprite is dropped. */
void v1_scene_drop(uint8_t *v1)
{
    v1_scene_base(v1);
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t big[16] = {XY(64 * i, 0), 0, 0x3F3F0000 + 64 * i, 0x101 + 0x110 * i};
        assert(put_sprite(v1, i, big) != NULL);
    }
    const uint32_t small[16] = {XY(600, 440), 0, 0x03030040, 0x401};
    assert(put_sprite(v1, 3, small) != NULL);
}

/* A scene Copper list over the wrapped affine scene and the sprites: the backdrop on four
 * lines, BG0's scroll on every eighth line, and on every line of the lower half BG1's PA, REF_X
 * and REF_Y, with PD on the even lines and PB and PC on every eighth. A bank holds 1,023 moves
 * and a line eight, so the six words cannot all move on all 240 lines. */
void v1_scene_copper(uint8_t *v1)
{
    static const uint32_t backdrop_lines[4] = {0, 96, 240, 479};
    uint32_t entry = 0;
    uint32_t backdrop = 0;
    scene_affine(v1, BG1_WRAP);
    put_sprites(v1);
    for (uint32_t y = 0; y < CONS32_SCREEN_HEIGHT; y++) {
        if (backdrop < 4 && y == backdrop_lines[backdrop]) {
            copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BACKDROP, 0x30 + backdrop++);
        }
        if (y % 8 == 0) {
            uint32_t scroll = XY(3 * y, 500 - y);
            copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG0_SCROLL, scroll);
        }
        if (y < CONS32_SCREEN_HEIGHT / 2) {
            continue;
        }
        uint32_t depth = y - CONS32_SCREEN_HEIGHT / 2;
        copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_PA, 0x18000 - 0x180 * depth);
        copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_REF_X, 0xFFF00000 + 0x2A00 * y);
        copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_REF_Y, 0x00700000 - 0x5300 * y);
        if (y % 2 == 0) {
            copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_PD, 0x8000 + 0x230 * depth);
        }
        if (y % 8 == 0) {
            copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_PB, 0xFFFF0000 + 0x400 * y);
            copper_move(v1, COPPER_SCENE_BANK, entry++, y, COPPER_BG1_PC, 0x40 * depth);
        }
    }
    assert(entry == 4 + 60 + 3 * 240 + 120 + 2 * 30);
    copper_write(v1, COPPER_SCENE_SELECT, 1);
}

/* The sprites over the wrapped affine BG1, so a sprite's matrix is in U18-U21 when BG1 is next
 * drawn, at 318 x 200. */
void v1_scene_small(uint8_t *v1)
{
    scene_affine(v1, BG1_WRAP);
    put_sprites(v1);
    copper_write(v1, V1_SCENE_SIZE_REG, V1_SCENE_SMALL);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
