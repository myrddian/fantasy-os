/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tiles.h"

#include <cons32_gfx.h>
#include <stdlib.h>

#include "skater-tiles.h"

static const uint32_t arena_colors[16] = {
    0x0a101b, 0x132534, 0x172b3a, 0x315263, 0x5b7d8c, 0x101b29, 0x253949, 0x364e60,
    0x7195a6, 0x45697a, 0xa2c2ca, 0x070e17, 0x8d542d, 0x1f746f, 0x2e2031, 0x182e34
};

static const uint32_t sprite_colors[4][15] = {
    {0, 0x07111b, 0x19535e, 0x26a797, 0x83ffe0, 0xf2fbdd, 0x27434d, 0xc6fff4,
     0x478088, 0x2974a1, 0xffc970, 0x12343f, 0x58dbba, 0xdb994e, 0xb5d8ef},
    {0, 0x130c19, 0x7b312e, 0xe26942, 0xffc168, 0xfff1be, 0x593644, 0xffe4a7,
     0x9d6974, 0x534c83, 0xffe49c, 0x462637, 0xff9359, 0xee8a38, 0xb5d8ef},
    {0, 0x683c25, 0xb17632, 0xe8b954, 0xffdc82, 0xfff6bf, 0, 0},
    {0, 0x624b29, 0xc89246, 0xffdd84, 0x67ffe1, 0x8ccddd, 0xd8f7ff, 0xf4fdff}
};

static const char *const objects[][8] = {
    {"........", "..1111..", ".134431.", ".245542.", ".244442.", ".134431.", "..1111..", "........"},
    {"........", "........", "...11...", "..1331..", "..1331..", "...11...", "........", "........"},
    {"........", "...44...", "..4444..", ".444444.", "...44...", "........", "........", "........"},
    {"........", ".....7..", "....76..", "...66...", "...5....", "........", "..6.....", "........"},
    {"........", "........", "........", "....7...", "...5....", "........", "........", "........"},
    {"...33...", "..333...", "...33...", "...33...", "...33...", "...33...", ".333333.", "........"},
    {".33333..", "33...33.", ".....33.", "....33..", "..333...", ".33.....", "3333333.", "........"},
    {".33333..", "33...33.", ".....33.", "...333..", ".....33.", "33...33.", ".33333..", "........"}
};

static uint8_t tiles[SKATER][32];
static uint16_t map[32][64];

static void pixel(int tile, int x, int y, int color)
{
    tiles[tile][y * 4 + x / 2] |= (uint8_t)(color << (x % 2 * 4));
}

static int floor_pixel(int tile, int x, int y)
{
    switch (tile) {
    case MIDFIELD:
        return x == 0 ? 9 : x == 1 ? 3 : 1;
    case RAIL:
        return y == 0 ? 10 : y < 3 ? 4 : (x < 2 && y > 4 ? 9 : 7);
    case VOLT_NET:
    case CINDER_NET:
        return (x + y) % 5 == 0 || x == 7 ? (tile == VOLT_NET ? 13 : 12) : 5;
    case METAL:
        return ((x + y) & 7) < 2 ? 6 : 5;
    case MARKING:
        return x == 0 || y == 0 ? 3 : 2;
    case RIVET:
        return x == 3 && y == 3 ? 10 : y == 0 ? 8 : 6;
    case ORBIT:
        return (x + y) % 4 == 0 ? 4 : 2;
    default:
        if (x == 0 && y == 0) {
            return 3;
        }
        return tile == FLOOR_A ? 1 : 2;
    }
}

static int sprite_color(char c)
{
    return c == '.' ? 0 : c - '0';
}

static void build_tiles(void)
{
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            for (int tile = FLOOR_A; tile <= ORBIT; tile++) {
                pixel(tile, x, y, floor_pixel(tile, x, y));
            }
            for (int tile = PUCK; tile <= COUNT_THREE_TILE; tile++) {
                pixel(tile, x, y, sprite_color(objects[tile - PUCK][y][x]));
            }
        }
    }
}

static int floor_tile(int x, int y)
{
    int dx = x * 8 + 4 - MID_X;
    int dy = y * 8 + 4 - MID_Y;
    int radius = dx * dx + dy * dy;
    int left = LEFT_RAIL / 8;
    int right = RIGHT_RAIL / 8;
    int top = TOP_RAIL / 8;
    int bottom = BOTTOM_RAIL / 8;
    if (x < left || x >= right) {
        if (abs(dy) < GOAL_HALF) {
            return x < left ? VOLT_NET : CINDER_NET | 0x400;
        }
        return y % 3 == 0 ? RIVET : METAL;
    }
    if (y < top || y >= bottom) {
        if (y == top - 1 || y == bottom) {
            return RAIL | (y < top ? 0x800 : 0);
        }
        return METAL;
    }
    if (x == left || x == right - 1) {
        return MARKING | (x == right - 1 ? 0x400 : 0);
    }
    if (radius >= 820 && radius <= 1330) {
        return ORBIT;
    }
    if (x == MID_X / 8) {
        return MIDFIELD;
    }
    return ((x / 2 + y / 2) & 1) == 0 ? FLOOR_A : FLOOR_B;
}

uint16_t arena_map_entry(int x, int y)
{
    return map[y][x];
}

bool arena_scroll(int x, int y)
{
    enum { MAP_64_WIDE = 1 << 4, BG_ENABLE = 1, BACK_PRIORITY = 3 << 1 };
    const Cons32GfxBackground floor = {MAP_64_WIDE | BG_ENABLE | BACK_PRIORITY, x, y, {0}, 0, 0};
    return gfx_scene_background(0, &floor) == CONS32_DEVICE_OK;
}

bool arena_load_tiles(void)
{
    const Cons32GfxBackground off = {0};
    build_tiles();
    for (int y = 0; y < ARENA_H / 8; y++) {
        for (int x = 0; x < ARENA_W / 8; x++) {
            map[y][x] = (uint16_t)floor_tile(x, y);
        }
    }
    for (uint32_t i = 0; i < 16; i++) {
        if (gfx_scene_palette_set(i, arena_colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (uint32_t bank = 0; bank < 4; bank++) {
        uint32_t count = bank < 2 ? sizeof(sprite_colors[0]) / sizeof(sprite_colors[0][0]) : 8;
        for (uint32_t i = 1; i < count; i++) {
            if (gfx_scene_palette_set((bank + 1) * 16 + i, sprite_colors[bank][i]) !=
                CONS32_DEVICE_OK) {
                return false;
            }
        }
    }
    return gfx_tile_upload(0, &tiles[0][0], sizeof(tiles)) == CONS32_DEVICE_OK &&
           gfx_tile_upload(SKATER, skater_tiles, sizeof(skater_tiles)) == CONS32_DEVICE_OK &&
           gfx_map_upload(0, 0, &map[0][0], sizeof(map)) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &off) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
