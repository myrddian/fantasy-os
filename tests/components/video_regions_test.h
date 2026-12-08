/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_REGIONS_TEST_H
#define CONS32_VIDEO_REGIONS_TEST_H

#include "video_copper_test.h"

#include "../../hardware/devices/video_internal.h"

#include <stdbool.h>
#include <string.h>

/* Helpers and an independent pixel model for the raster region tests (peripherals v11). */

#define REGION_REG(i, j) (UINT32_C(0xf005c200) + 16 * (i) + 4 * (j))
#define REGION_TARGET(i, j) (UINT32_C(0x40) + 4 * (i) + (j))
#define PACK(low, high) ((uint32_t)(low) | (uint32_t)(high) << 16)

typedef struct {
    uint32_t x, y, w, h, source_x, source_y, scroll_x, scroll_y;
} TestRegion;

static inline void region_set(uint8_t *state, uint32_t index, TestRegion r)
{
    copper_write(state, REGION_REG(index, 0), PACK(r.x, r.y));
    copper_write(state, REGION_REG(index, 1), PACK(r.w, r.h));
    copper_write(state, REGION_REG(index, 2), PACK(r.source_x, r.source_y));
    copper_write(state, REGION_REG(index, 3), PACK(r.scroll_x, r.scroll_y));
}

static inline bool region_valid(const TestRegion *r, uint32_t width, uint32_t height)
{
    return r->w != 0 && r->h != 0 && r->scroll_x < r->w && r->scroll_y < r->h &&
           r->source_x + r->w <= width && r->source_y + r->h <= height;
}

/* An independent per-pixel model (ruling B-R12): the lowest valid region of 1-15 containing the
 * pixel wins, then region 0, the background. */
static inline uint8_t expected_index(const TestRegion regions[16], const uint8_t *raster,
                                     uint32_t width, uint32_t height, uint32_t x, uint32_t y)
{
    for (uint32_t k = 1; k <= 16; k++) {
        const TestRegion *r = &regions[k % 16];
        if (!region_valid(r, width, height) || x < r->x || x >= r->x + r->w || y < r->y ||
            y >= r->y + r->h) {
            continue;
        }
        uint32_t u = x - r->x + r->scroll_x;
        uint32_t v = y - r->y + r->scroll_y;
        u -= u >= r->w ? r->w : 0;
        v -= v >= r->h ? r->h : 0;
        return raster[width * (r->source_y + v) + r->source_x + u];
    }
    return raster[width * y + x];
}

static inline void expect_row(const uint8_t *pixels, const TestRegion regions[16],
                              const uint8_t *raster, uint32_t width, uint32_t height, uint32_t y)
{
    for (uint32_t x = 0; x < width; x++) {
        copper_grey(pixels, width, x, y, expected_index(regions, raster, width, height, x, y));
    }
}

static inline void expect_frame(const uint8_t *pixels, const TestRegion regions[16],
                                const uint8_t *raster, uint32_t width, uint32_t height)
{
    for (uint32_t y = 0; y < height; y++) {
        expect_row(pixels, regions, raster, width, height, y);
    }
}

static inline uint8_t *hires_fixture(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c010, 1);
    copper_grey_palette(state);
    copper_fill_pattern(state + CONS32_HIRES_OFFSET, 1024, 768);
    return state + CONS32_HIRES_OFFSET;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
