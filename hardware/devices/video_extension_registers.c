/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_extension_internal.h"

#include "video_blit.h"
#include "video_raster.h"

typedef struct {
    enum video_extension_word word;
    uint32_t write_mask;
    bool mapped;
} ExtensionRegister;

static const ExtensionRegister registers[0x100 / 4] = {
    [VIDEO_SCENE_COPPER_REG / 4] = {VIDEO_SCENE_COPPER_SELECT, 3, true},
    [VIDEO_DISPLAY_COPPER_REG / 4] = {VIDEO_DISPLAY_COPPER_SELECT, 3, true},
    [VIDEO_BUFFER_CONTROL_REG / 4] = {VIDEO_BUFFER_REQUESTED, 3, true},
    [VIDEO_FLIPS_640_REG / 4] = {VIDEO_FLIPS_640, 0, true},
    [VIDEO_FLIPS_1024_REG / 4] = {VIDEO_FLIPS_1024, 0, true},
    [VIDEO_BLIT_EDGES_REG / 4] = {VIDEO_BLIT_EDGES, 0, true},
    [VIDEO_BLIT_REMAINING_REG / 4] = {VIDEO_BLIT_REMAINING, 0, true},
    [VIDEO_BLIT_SRC_REG / 4] = {VIDEO_BLIT_SRC, UINT32_MAX, true},
    [VIDEO_BLIT_DST_REG / 4] = {VIDEO_BLIT_DST, UINT32_MAX, true},
    [VIDEO_BLIT_SRC_XY_REG / 4] = {VIDEO_BLIT_SRC_XY, UINT32_MAX, true},
    [VIDEO_BLIT_DST_XY_REG / 4] = {VIDEO_BLIT_DST_XY, UINT32_MAX, true},
    [VIDEO_BLIT_SRC_STRIDE_REG / 4] = {VIDEO_BLIT_SRC_STRIDE, UINT32_MAX, true},
    [VIDEO_BLIT_DST_STRIDE_REG / 4] = {VIDEO_BLIT_DST_STRIDE, UINT32_MAX, true},
    [VIDEO_BLIT_SIZE_REG / 4] = {VIDEO_BLIT_SIZE, UINT32_MAX, true},
    [VIDEO_BLIT_COLOR_REG / 4] = {VIDEO_BLIT_COLOR, 0xff, true},
};

static ExtensionRegister decode(uint32_t offset)
{
    if ((offset & 3) || offset >= 0x100) {
        return (ExtensionRegister){0};
    }
    return registers[offset / 4];
}

bool video_extension_register_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    switch (offset) {
    case VIDEO_SCENE_COPPER_STATUS_REG:
        *value = video_extension_read(state, VIDEO_SCENE_COPPER_EFFECTIVE) |
                 video_extension_read(state, VIDEO_SCENE_COPPER_ERROR);
        return true;
    case VIDEO_DISPLAY_COPPER_STATUS_REG:
        *value = video_extension_read(state, VIDEO_DISPLAY_COPPER_EFFECTIVE) |
                 video_extension_read(state, VIDEO_DISPLAY_COPPER_ERROR);
        return true;
    case VIDEO_BUFFER_STATUS_REG:
        *value = video_extension_read(state, VIDEO_BUFFER_ACTIVE) |
                 video_extension_read(state, VIDEO_BUFFER_FRONT) << 4 |
                 video_extension_read(state, VIDEO_BUFFER_PENDING) << 8;
        return true;
    case VIDEO_BLIT_STATUS_REG:
        *value = (uint32_t)video_blit_status_busy(state) |
                 video_extension_read(state, VIDEO_BLIT_RESULT) << 4;
        return true;
    }

    ExtensionRegister reg = decode(offset);
    if (!reg.mapped) {
        return false;
    }
    *value = video_extension_read(state, reg.word);
    return true;
}

bool video_extension_register_write_only(uint32_t offset)
{
    return offset == VIDEO_BLIT_START_REG || offset == VIDEO_FLIP_REG ||
           offset == VIDEO_GRAPHICS_RELEASE_REG;
}

bool video_extension_register_mapped(const uint8_t *state, uint32_t offset)
{
    uint32_t ignored;
    return video_extension_register_write_only(offset) ||
           video_extension_register_peek(state, offset, &ignored);
}

uint64_t video_extension_register_write(uint8_t *state, uint32_t offset, uint32_t value)
{
    switch (offset) {
    case VIDEO_BLIT_START_REG:
        return video_blit_start(state, value);
    case VIDEO_FLIP_REG:
        return video_flip_request(state, value);
    case VIDEO_GRAPHICS_RELEASE_REG:
        return video_graphics_release(state, value);
    }

    ExtensionRegister reg = decode(offset);
    if (!video_extension_register_mapped(state, offset)) {
        return BUS_FAILURE;
    }
    if (reg.write_mask == 0) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (value & ~reg.write_mask) {
        return BUS_REFUSAL(VALUE);
    }
    video_extension_write(state, reg.word, value);
    return CONS32_BUS_READY;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
