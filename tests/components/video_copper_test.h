/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_COPPER_TEST_H
#define CONS32_VIDEO_COPPER_TEST_H

#include "video_test.h"

#include <assert.h>

#define COPPER_SCENE_SELECT UINT32_C(0xf005c094)
#define COPPER_SCENE_STATUS UINT32_C(0xf005c098)
#define COPPER_DISPLAY_SELECT UINT32_C(0xf005c09c)
#define COPPER_DISPLAY_STATUS UINT32_C(0xf005c0a0)
#define COPPER_SCENE_BANK UINT32_C(0xf0254000)
#define COPPER_DISPLAY_BANK UINT32_C(0xf0258000)
#define COPPER_BANK_SIZE UINT32_C(8192)

static inline void copper_write(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vwrite(state, address, value) == CONS32_BUS_READY);
}

static inline void copper_move(uint8_t *state, uint32_t bank, uint32_t entry, uint32_t line,
                               uint32_t target, uint32_t value)
{
    copper_write(state, bank + 8 * entry, 0x80000000 | (target << 10) | line);
    copper_write(state, bank + 8 * entry + 4, value);
}

static inline void copper_word(uint8_t *state, uint32_t address, uint32_t expected)
{
    assert(vread(state, address) == (CONS32_BUS_READY | expected));
}

static inline void copper_tick(uint8_t *state, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        cons32_devices_tick(state);
    }
}

static inline void copper_compose(const uint8_t *state, uint8_t *pixels, uint32_t width,
                                  uint32_t height)
{
    uint32_t actual_width, actual_height;
    assert(cons32_video_compose(state, pixels, 3 * width * height, &actual_width, &actual_height));
    assert(actual_width == width && actual_height == height);
}

static inline void copper_rgb(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y,
                              uint32_t expected)
{
    const uint8_t *pixel = pixels + 3 * (width * y + x);
    uint32_t rgb = (uint32_t)pixel[0] << 16 | (uint32_t)pixel[1] << 8 | pixel[2];
    assert(rgb == expected);
}

/* Ticks until the frame counter advances, so the edge that ends the loop was a vertical blank. */
static inline void copper_vblank(uint8_t *state)
{
    uint64_t frame = vread(state, 0xf005c008);
    while (vread(state, 0xf005c008) == frame) {
        cons32_devices_tick(state);
    }
}

/* Raster palette entry i becomes grey i, so every index composes to its own colour. */
static inline void copper_grey_palette(uint8_t *state)
{
    for (uint32_t i = 0; i < 256; i++) {
        copper_write(state, 0xf0050000 + 4 * i, i * UINT32_C(0x010101));
    }
}

/* The raster test pattern. Indices 251 to 255 never occur, so they are free for keys. */
static inline uint8_t copper_pattern(uint32_t x, uint32_t y)
{
    return (uint8_t)((x + 5 * y) % 251);
}

static inline void copper_fill_pattern(uint8_t *raster, uint32_t width, uint32_t height)
{
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            raster[width * y + x] = copper_pattern(x, y);
        }
    }
}

static inline void copper_grey(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y,
                               uint32_t index)
{
    copper_rgb(pixels, width, x, y, index * UINT32_C(0x010101));
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
