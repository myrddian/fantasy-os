/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo.h"

enum {
    MAP_WIDTH = 64,
    SKY_BANK = 1,
    LAND_BANK = 3,
    SKY_BANDS = 15,
    HILL_EDGE = 16,
    HILL_FILL = 24,
    FAR_HILL_EDGE = 25,
    FAR_HILL_FILL = 33,
    CLOUD_FIRST = 34,
    CLOUD_WIDTH = 6,
    CLOUD_HEIGHT = 3,
};

static const uint32_t sky_colors[SKY_BANDS] = {
    0x3060C0, 0x3568C4, 0x3A70C8, 0x3F78CC, 0x4480D0,
    0x4C8BD5, 0x5496DA, 0x5CA1DF, 0x64ACE4, 0x70B6E6,
    0x7CC0E8, 0x88CAEA, 0x94D4EC, 0xA4DCEC, 0xB4E4EC,
};

static void load_sky(const DemoScenery *scenery)
{
    volatile uint32_t *tiles = scenery->tiles;
    volatile uint16_t *map = scenery->map1;
    volatile uint32_t *palette = scenery->palette + 16 * SKY_BANK;

    for (uint32_t band = 1; band <= SKY_BANDS; ++band) {
        palette[band] = sky_colors[band - 1];
        for (uint32_t row = 0; row < 8; ++row) {
            tiles[band * 8 + row] = band * 0x11111111u;
        }
        uint32_t start = (band - 1) * 2 * MAP_WIDTH;
        for (uint32_t entry = start; entry < start + 2 * MAP_WIDTH; ++entry) {
            map[entry] = (uint16_t)((SKY_BANK << 12) | band);
        }
    }
}

static void load_hills(const DemoScenery *scenery)
{
    volatile uint32_t *tiles = scenery->tiles;
    volatile uint16_t *map = scenery->map0;

    for (uint32_t edge = 0; edge < 8; ++edge) {
        for (uint32_t y = 0; y < 8; ++y) {
            if (y < edge) {
                tiles[(HILL_EDGE + edge) * 8 + y] = 0x88888888u;
            } else {
                tiles[(HILL_EDGE + edge) * 8 + y] = y == edge ? 0x11111111u : 0x22222222u;
                tiles[(FAR_HILL_EDGE + edge) * 8 + y] = y == edge ? 0x66666666u : 0x77777777u;
            }
        }
    }
    for (uint32_t y = 0; y < 8; ++y) {
        tiles[HILL_FILL * 8 + y] = y == 0 ? 0x32323232u : 0x33333333u;
        tiles[FAR_HILL_FILL * 8 + y] = 0x88888888u;
    }
    for (uint32_t x = 0; x < MAP_WIDTH; ++x) {
        // Two ridgelines with different periods and a shared 512-pixel wrap.
        uint32_t near_phase = (x + 4) & 31u;
        uint32_t far_phase = (x + 24) & 63u;
        uint32_t near_rise = near_phase < 16 ? near_phase : 32 - near_phase;
        uint32_t far_rise = far_phase < 32 ? far_phase : 64 - far_phase;
        uint32_t near_y = 210 - 2 * near_rise;
        uint32_t far_y = 168 - far_rise;
        for (uint32_t y = far_y / 8; y < 30; ++y) {
            uint32_t tile = FAR_HILL_FILL;
            if (y >= near_y / 8) {
                tile = y == near_y / 8 ? HILL_EDGE + (near_y & 7u) : HILL_FILL;
            } else if (y == far_y / 8) {
                tile = FAR_HILL_EDGE + (far_y & 7u);
            }
            map[y * MAP_WIDTH + x] = (uint16_t)((LAND_BANK << 12) | tile);
        }
    }
}

static uint32_t cloud_color(int x, int y)
{
    int left = x - 12;
    int center = x - 23;
    int right = x - 34;
    int low = y - 13;
    int high = y - 9;

    if (left * left + low * low <= 81 || center * center + high * high <= 100 ||
        right * right + low * low <= 64 || (x >= 12 && x <= 34 && y >= 11 && y <= 19)) {
        return y >= 16 ? 5 : 4;
    }
    return 0;
}

static void load_clouds(const DemoScenery *scenery)
{
    volatile uint32_t *tiles = scenery->tiles;
    volatile uint16_t *map = scenery->map0;
    uint32_t tile = CLOUD_FIRST;

    for (int ty = 0; ty < CLOUD_HEIGHT; ++ty) {
        for (int tx = 0; tx < CLOUD_WIDTH; ++tx) {
            for (int y = 0; y < 8; ++y) {
                uint32_t pixels = 0;
                for (int x = 0; x < 8; ++x) {
                    pixels |= cloud_color(tx * 8 + x, ty * 8 + y) << (4 * x);
                }
                tiles[tile * 8 + y] = pixels;
            }
            uint16_t entry = (uint16_t)((LAND_BANK << 12) | tile);
            map[(12 + ty) * MAP_WIDTH + 4 + tx] = entry;
            map[(13 + ty) * MAP_WIDTH + 26 + (CLOUD_WIDTH - 1 - tx)] = entry | 0x0400u;
            map[(12 + ty) * MAP_WIDTH + 49 + tx] = entry;
            ++tile;
        }
    }
}

void demo_load_scenery(const DemoScenery *scenery)
{
    volatile uint32_t *palette = scenery->palette + 16 * LAND_BANK;

    palette[1] = 0xA6D481;
    palette[2] = 0x508B66;
    palette[3] = 0x47825F;
    palette[4] = 0xFFF6D8;
    palette[5] = 0xC2DFEB;
    palette[6] = 0x9BBEB1;
    palette[7] = 0x719BA1;
    palette[8] = 0x6C939C;

    load_sky(scenery);
    load_hills(scenery);
    load_clouds(scenery);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
