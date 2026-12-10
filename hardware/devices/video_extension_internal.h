/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_EXTENSION_INTERNAL_H
#define CONS32_VIDEO_EXTENSION_INTERNAL_H

#include "graphics_layout.h"
#include "internal.h"

enum video_extension_word {
    VIDEO_SCENE_COPPER_SELECT,
    VIDEO_DISPLAY_COPPER_SELECT,
    VIDEO_SCENE_COPPER_ERROR,
    VIDEO_DISPLAY_COPPER_EFFECTIVE,
    VIDEO_DISPLAY_COPPER_ERROR,
    VIDEO_SCENE_COPPER_EFFECTIVE,
    VIDEO_BUFFER_REQUESTED,
    VIDEO_BUFFER_ACTIVE,
    VIDEO_BUFFER_FRONT,
    VIDEO_BUFFER_PENDING,
    VIDEO_FLIPS_640,
    VIDEO_FLIPS_1024,
    VIDEO_BLIT_SRC,
    VIDEO_BLIT_DST,
    VIDEO_BLIT_SRC_XY,
    VIDEO_BLIT_DST_XY,
    VIDEO_BLIT_SRC_STRIDE,
    VIDEO_BLIT_DST_STRIDE,
    VIDEO_BLIT_SIZE,
    VIDEO_BLIT_COLOR,
    VIDEO_BLIT_RESULT,
    VIDEO_BLIT_EDGES,
    VIDEO_BLIT_REMAINING,
    VIDEO_BLIT_ACTIVE_SRC,
    VIDEO_BLIT_ACTIVE_DST,
    VIDEO_BLIT_ACTIVE_SRC_OFFSET,
    VIDEO_BLIT_ACTIVE_DST_OFFSET,
    VIDEO_BLIT_ACTIVE_SRC_STRIDE,
    VIDEO_BLIT_ACTIVE_DST_STRIDE,
    VIDEO_BLIT_ACTIVE_SIZE,
    VIDEO_BLIT_ACTIVE_COMMAND,
    VIDEO_EXTENSION_RESERVED,
};

enum video_extension_register {
    VIDEO_SCENE_COPPER_REG = 0x094,
    VIDEO_SCENE_COPPER_STATUS_REG = 0x098,
    VIDEO_DISPLAY_COPPER_REG = 0x09c,
    VIDEO_DISPLAY_COPPER_STATUS_REG = 0x0a0,
    VIDEO_BUFFER_CONTROL_REG = 0x0a4,
    VIDEO_BUFFER_STATUS_REG = 0x0a8,
    VIDEO_FLIP_REG = 0x0ac,
    VIDEO_GRAPHICS_RELEASE_REG = 0x0b0,
    VIDEO_FLIPS_640_REG = 0x0b4,
    VIDEO_FLIPS_1024_REG = 0x0b8,
    VIDEO_BLIT_STATUS_REG = 0x0c0,
    VIDEO_BLIT_START_REG = 0x0c4,
    VIDEO_BLIT_EDGES_REG = 0x0c8,
    VIDEO_BLIT_REMAINING_REG = 0x0cc,
    VIDEO_BLIT_SRC_REG = 0x0d0,
    VIDEO_BLIT_DST_REG = 0x0d4,
    VIDEO_BLIT_SRC_XY_REG = 0x0d8,
    VIDEO_BLIT_DST_XY_REG = 0x0dc,
    VIDEO_BLIT_SRC_STRIDE_REG = 0x0e0,
    VIDEO_BLIT_DST_STRIDE_REG = 0x0e4,
    VIDEO_BLIT_SIZE_REG = 0x0e8,
    VIDEO_BLIT_COLOR_REG = 0x0ec,
};

enum video_surface {
    VIDEO_SURFACE_NONE,
    VIDEO_SURFACE_640_DIRECT,
    VIDEO_SURFACE_640_PAGE0,
    VIDEO_SURFACE_640_PAGE1,
    VIDEO_SURFACE_1024_DIRECT,
    VIDEO_SURFACE_1024_PAGE0,
    VIDEO_SURFACE_1024_PAGE1,
    VIDEO_SURFACE_TILE,
    VIDEO_SURFACE_BG0,
    VIDEO_SURFACE_BG1,
    VIDEO_SURFACE_SCRATCH,
};

typedef struct {
    uint32_t offset;
    uint32_t bytes;
} VideoSurfaceRegion;

static inline uint32_t video_extension_read(const uint8_t *state, enum video_extension_word word)
{
    return le_read(state + graphics_layout(state)->extension + 4 * word);
}

static inline void video_extension_write(uint8_t *state, enum video_extension_word word,
                                         uint32_t value)
{
    le_write(state + graphics_layout(state)->extension + 4 * word, value);
}

VideoSurfaceRegion video_surface_region(enum video_surface surface);
enum video_surface video_raster_surface(const uint8_t *state, bool hires, bool front);
enum video_surface video_surface_resolve(const uint8_t *state, uint32_t address, uint32_t *offset);
bool video_surface_blit_claimed(const uint8_t *state, enum video_surface surface);
uint64_t video_surface_transfer(uint8_t *state, enum video_surface surface, uint32_t offset,
                                bool write, uint32_t data, uint32_t lanes);
/* An access to the four Copper banks at F0254000-F025BFFF, by offset from F0254000. */
uint64_t video_copper_window(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                             uint32_t lanes);
bool video_extension_register_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
bool video_extension_register_mapped(const uint8_t *state, uint32_t offset);
bool video_extension_register_write_only(uint32_t offset);
uint64_t video_extension_register_write(uint8_t *state, uint32_t offset, uint32_t value);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
