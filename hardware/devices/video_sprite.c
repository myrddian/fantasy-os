/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

static int32_t source_extent(uint32_t size_field)
{
    return 8 * (1 + (int32_t)(size_field & 0x3f));
}

static Video_Box sprite_box(const uint8_t *descriptor, uint32_t control)
{
    uint32_t position = le_read(descriptor);
    int32_t x = video_signed_halfword(position);
    int32_t y = video_signed_halfword(position >> 16);
    int32_t left, top, width, height;

    if (control & VIDEO_SPRITE_AFFINE) {
        uint32_t offset = le_read(descriptor + 32);
        uint32_t size = le_read(descriptor + 36);
        left = x + video_signed_halfword(offset);
        top = y + video_signed_halfword(offset >> 16);
        width = 1 + (int32_t)(size & 0x7ff);
        height = 1 + (int32_t)((size >> 16) & 0x7ff);
    } else {
        uint32_t pivot = le_read(descriptor + 4);
        uint32_t source = le_read(descriptor + 8);
        left = x - video_signed_halfword(pivot);
        top = y - video_signed_halfword(pivot >> 16);
        width = source_extent(source >> 16);
        height = source_extent(source >> 24);
    }
    return (Video_Box){left, top, left + width, top + height};
}

uint32_t video_sprite_box(const uint8_t *descriptor, uint32_t scene_size, Video_Box *clipped)
{
    *clipped = (Video_Box){0};
    uint32_t control = le_read(descriptor + 12);
    if (!(control & VIDEO_SPRITE_ENABLE)) {
        return 0;
    }

    Video_Box viewport = {0, 0, (int32_t)(scene_size & 0xffff), (int32_t)(scene_size >> 16)};
    Video_Box box = video_intersect(sprite_box(descriptor, control), viewport);
    if (box.left >= box.right || box.top >= box.bottom) {
        return 0;
    }
    *clipped = box;
    return (uint32_t)(box.right - box.left) * (uint32_t)(box.bottom - box.top);
}

static int64_t affine_coordinate(const uint8_t *row, int32_t pivot, int64_t center_x,
                                 int64_t center_y)
{
    int64_t x_coefficient = video_signed_word(le_read(row));
    int64_t y_coefficient = video_signed_word(le_read(row + 4));

    /* The pivot is in whole pixels and can be added after flooring. */
    return pivot + video_floor_div17(x_coefficient * center_x + y_coefficient * center_y);
}

uint32_t video_sprite_sample(const uint8_t *state, const uint8_t *descriptor, int32_t dx,
                             int32_t dy)
{
    uint32_t control = le_read(descriptor + 12);
    if (!(control & VIDEO_SPRITE_ENABLE)) {
        return 0;
    }
    Video_Box box = sprite_box(descriptor, control);
    if (dx < box.left || dx >= box.right || dy < box.top || dy >= box.bottom) {
        return 0;
    }

    uint32_t source = le_read(descriptor + 8);
    int32_t width = source_extent(source >> 16);
    int32_t height = source_extent(source >> 24);
    int64_t x = dx - box.left;
    int64_t y = dy - box.top;
    if (control & VIDEO_SPRITE_AFFINE) {
        uint32_t position = le_read(descriptor);
        uint32_t pivot = le_read(descriptor + 4);
        /* Double the pixel centers relative to the scene pivot. */
        int64_t center_x = 2 * ((int64_t)dx - video_signed_halfword(position)) + 1;
        int64_t center_y = 2 * ((int64_t)dy - video_signed_halfword(position >> 16)) + 1;
        x = affine_coordinate(descriptor + 16, video_signed_halfword(pivot), center_x, center_y);
        y = affine_coordinate(descriptor + 24, video_signed_halfword(pivot >> 16), center_x,
                              center_y);
        if (x < 0 || y < 0 || x >= width || y >= height) {
            return 0;
        }
    }
    if (control & 4u) {
        x = width - 1 - x;
    }
    if (control & 8u) {
        y = height - 1 - y;
    }

    uint32_t sx = (uint32_t)x;
    uint32_t sy = (uint32_t)y;
    uint32_t tile = (source & 0x1fff) + (sy / 8) * ((uint32_t)width / 8) + sx / 8;
    uint32_t nibble = video_tile_pixel(state, tile, sx % 8, sy % 8);
    return nibble == 0 ? 0 : 16 * ((control >> 8) & 0xf) + nibble;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
