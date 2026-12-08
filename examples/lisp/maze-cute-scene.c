/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "maze-cute-scene.h"

#include <cons32_gfx.h>
#include <string.h>

static int32_t hex_digit(uint32_t ch)
{
    if (ch >= '0' && ch <= '9') {
        return (int32_t)(ch - '0');
    }
    if (ch >= 'a' && ch <= 'f') {
        return (int32_t)(ch - 'a' + 10u);
    }
    return -1;
}

static uint32_t unpack(LispWorld *world, LispValue value, uint8_t *out, uint32_t capacity)
{
    const LispValue *text = lisp_object(world, value, LISP_STRING);
    if (text == NULL || text[0] > 2 * capacity || (text[0] & 1u) != 0) {
        return 0;
    }
    uint32_t length = text[0] / 2u;
    for (uint32_t i = 0; i < length; i++) {
        int32_t high = hex_digit(text[1u + 2u * i]);
        int32_t low = hex_digit(text[2u + 2u * i]);
        if (high < 0 || low < 0) {
            return 0;
        }
        out[i] = (uint8_t)(16 * high + low);
    }
    return length;
}

static bool upload(LispWorld *world, const LispValue *tiles, const LispValue *rows)
{
    uint32_t words[24];
    uint8_t *bytes = (uint8_t *)words;
    for (uint32_t i = 0; i < tiles[0]; i++) {
        uint32_t size = unpack(world, tiles[i + 1u], bytes, sizeof(words));
        if (size == 0 || gfx_tile_upload(3u * i, bytes, size) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (uint32_t i = 0; i < rows[0]; i++) {
        uint32_t size = unpack(world, rows[i + 1u], bytes, sizeof(words));
        if (size != 68u ||
            gfx_map_upload(0, 64u * i, (const uint16_t *)words, size) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static bool label(int32_t x, int32_t y, const char *text, uint32_t color)
{
    return gfx_text(x, y, (const uint8_t *)text, (uint32_t)strlen(text),
                    color, CONS32_GFX_TRANSPARENT) == CONS32_DEVICE_OK;
}

static bool hud(uint32_t generation, uint32_t solved)
{
    char footer[] = "GEN 0    SOLVED 0/8";
    footer[4] = (char)('0' + generation);
    footer[16] = (char)('0' + solved);
    return gfx_palette_set(16, 0x090f1e) == CONS32_DEVICE_OK &&
           gfx_palette_set(18, 0x21364a) == CONS32_DEVICE_OK &&
           gfx_palette_set(20, 0x9db6c9) == CONS32_DEVICE_OK &&
           gfx_palette_set(21, 0xe1eef3) == CONS32_DEVICE_OK &&
           gfx_palette_set(22, 0x56e8c6) == CONS32_DEVICE_OK &&
           gfx_fill(0, 0, 640, 480, 16) == CONS32_DEVICE_OK &&
           gfx_fill(43, 63, 554, 362, 18) == CONS32_DEVICE_OK &&
           gfx_fill(48, 68, 544, 352, 60) == CONS32_DEVICE_OK &&
           label(48, 17, "STAR SEEKER", 21) &&
           label(48, 39, "SPACE PLAY/PAUSE   R RESTART   Q QUIT", 20) &&
           label(372, 17, "READY", 20) && label(440, 17, "PLAYING", 20) &&
           label(526, 17, "PAUSED", 20) &&
           gfx_fill(372, 35, 40, 2, 61) == CONS32_DEVICE_OK &&
           gfx_fill(440, 35, 56, 2, 62) == CONS32_DEVICE_OK &&
           gfx_fill(526, 35, 48, 2, 63) == CONS32_DEVICE_OK &&
           label(48, 442, footer, 22) &&
           label(440, 442, "STAR FOUND!", 64);
}

bool maze_cute_setup(LispWorld *world, LispValue assets, uint32_t generation, uint32_t solved)
{
    const LispValue *bundle = lisp_object(world, assets, LISP_VECTOR);
    if (bundle == NULL || bundle[0] != 3) {
        return false;
    }
    const LispValue *palette = lisp_object(world, bundle[1], LISP_VECTOR);
    const LispValue *tiles = lisp_object(world, bundle[2], LISP_VECTOR);
    const LispValue *rows = lisp_object(world, bundle[3], LISP_VECTOR);
    if (palette == NULL || palette[0] != 16 || tiles == NULL || tiles[0] != 6 ||
        rows == NULL || rows[0] != 22 || gfx_scene_size(272, 176, 0) != CONS32_DEVICE_OK ||
        gfx_sprites_disable(0, 128) != CONS32_DEVICE_OK) {
        return false;
    }
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t color = (uint32_t)lisp_number(palette[i + 1u]);
        if ((palette[i + 1u] & 3u) != 0 || color > 0xffffffu ||
            gfx_scene_palette_set(i, color) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    Cons32GfxBackground primary = {0}, disabled = {0};
    primary.control = 23;
    Cons32GfxComposition window = {3, 48, 68, {48, 68, 544, 352}, 60};
    return upload(world, tiles, rows) &&
           gfx_scene_background(0, &primary) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &disabled) == CONS32_DEVICE_OK &&
           gfx_scene_compose(&window) == CONS32_DEVICE_OK &&
           hud(generation, solved);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
