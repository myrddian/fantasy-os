/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

int64_t video_floor_div17(int64_t value)
{
    const int64_t divisor = INT64_C(1) << 17;
    return value / divisor - (value % divisor < 0);
}

uint32_t video_mod(int64_t value, uint32_t modulus)
{
    int64_t remainder = value % (int64_t)modulus;
    if (remainder < 0) {
        remainder += modulus;
    }
    return (uint32_t)remainder;
}

static uint32_t map_pixel(const uint8_t *map, const uint8_t *state, uint32_t control,
                          uint32_t width, uint32_t sx, uint32_t sy)
{
    uint32_t offset = 2 * ((sy / 8) * width + sx / 8);
    /* Each entry occupies one half of an aligned little-endian word. */
    uint32_t entry = (le_read(map + (offset & ~3u)) >> (8 * (offset & 2u))) & 0xffffu;
    uint32_t tile = 1024 * ((control >> 8) & 7u) + (entry & 0x3ffu);
    uint32_t x = sx % 8;
    uint32_t y = sy % 8;

    if (entry & 0x400u) {
        x = 7 - x;
    }
    if (entry & 0x800u) {
        y = 7 - y;
    }

    uint32_t nibble = video_tile_pixel(state, tile, x, y);
    return nibble == 0 ? 0 : 16 * (entry >> 12) + nibble;
}

static int64_t affine_coordinate(const VideoSceneRow *row, enum video_scene_target reference,
                                 enum video_scene_target matrix, int64_t center_x, int64_t center_y)
{
    int64_t origin = video_signed_word(row->values[reference]);
    int64_t x_coefficient = video_signed_word(row->values[matrix]);
    int64_t y_coefficient = video_signed_word(row->values[matrix + 1]);

    return video_floor_div17(2 * origin + x_coefficient * center_x + y_coefficient * center_y);
}

uint32_t video_background_sample_row(const uint8_t *state, const VideoSceneRow *row, uint32_t layer,
                                     uint32_t dx, uint32_t dy)
{
    if (layer > 1) {
        return 0;
    }

    uint32_t control = video_read(state, layer == 0 ? VIDEO_BG0_CONTROL : VIDEO_BG1_CONTROL);
    if (!(control & 1u)) {
        return 0;
    }

    uint32_t width = 32u << ((control >> 4) & 3u);
    uint32_t height = 32u << ((control >> 6) & 3u);
    int64_t sx, sy;
    if (control & 0x1000u) {
        if (layer != 1 || dx >= CONS32_SCENE_STRIDE || dy >= CONS32_SCREEN_HEIGHT) {
            return 0;
        }

        /* Double pixel centers before applying the signed 16.16 matrix. */
        int64_t center_x = 2 * (int64_t)dx + 1;
        int64_t center_y = 2 * (int64_t)dy + 1;
        sx = affine_coordinate(row, COPPER_BG1_REF_X, COPPER_BG1_PA, center_x, center_y);
        sy = affine_coordinate(row, COPPER_BG1_REF_Y, COPPER_BG1_PC, center_x, center_y);
        if (control & 0x2000u) {
            sx = video_mod(sx, 8 * width);
            sy = video_mod(sy, 8 * height);
        } else if (sx < 0 || sy < 0 || sx >= 8 * width || sy >= 8 * height) {
            return 0;
        }
    } else {
        uint32_t scroll = row->values[layer == 0 ? COPPER_BG0_SCROLL : COPPER_BG1_SCROLL];
        sx = (int64_t)(((uint64_t)dx + (scroll & 0xffffu)) % (8 * width));
        sy = (int64_t)(((uint64_t)dy + (scroll >> 16)) % (8 * height));
    }

    const uint32_t map_bytes = (CONS32_SPRITE_OFFSET - CONS32_MAP_OFFSET) / 2;
    const uint8_t *map = state + CONS32_MAP_OFFSET + layer * map_bytes;
    return map_pixel(map, state, control, width, (uint32_t)sx, (uint32_t)sy);
}

uint32_t video_background_sample(const uint8_t *state, uint32_t layer, uint32_t dx, uint32_t dy)
{
    VideoSceneRow row = video_copper_scene_base(state);
    return video_background_sample_row(state, &row, layer, dx, dy);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
