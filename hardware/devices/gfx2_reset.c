/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_internal.h"
#include "video_regions.h"

#include <string.h>

/* Reset display bindings (peripherals v14 ruling R9). */
static const uint32_t reset_bindings[] = {0x00000000, 0x000c0000, 0x00180000, 0x001cb000};

void gfx2_reset(uint8_t *state)
{
    const uint32_t clip_size = (CONS32_HIRES_HEIGHT << 16) | CONS32_HIRES_WIDTH;
    uint32_t end = gfx2_offset_vram(state) + reg_read(state, VRAM_BYTES);

    /* Part 2 whole: video words, display memories, the bank sets, TRAM and VRAM. */
    memset(state + CONS32_V2_VIDEO_OFFSET, 0, end - CONS32_V2_VIDEO_OFFSET);
    video_write(state, VIDEO_CLIP_SIZE, clip_size);
    video_write(state, VIDEO_DISPLAY_CLIP_SIZE, clip_size);
    palette_reset(state + CONS32_V2_SCENE_PALETTE_OFFSET);
    palette_reset(state + CONS32_V2_SCENE_PALETTE_OFFSET + VIDEO_PALETTE_BYTES);
    cons32_video_glyph_reset(state);
    video_region_reset(state);

    gfx2_word_write(state, GFX2_CONTROL, GFX2_CONTROL_STOP);
    for (uint32_t page = 0; page < 4; page++) {
        gfx2_word_write(state, GFX2_RASTER_PAGE0 + page, reset_bindings[page]);
    }
    gfx2_word_write(state, GFX2_SCENE_SIZE, GFX2_SCENE_SIZE_RESET);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
