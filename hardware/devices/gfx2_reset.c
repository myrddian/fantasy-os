/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_extension_internal.h"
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

/* Video words that keep a meaning on a V2 machine (format v19, Video words). */
static bool video_word_kept(uint32_t word)
{
    return word == VIDEO_RASTER || (word >= VIDEO_PRESENT_CONTROL && word <= VIDEO_DISPLAY_KEY) ||
           word == VIDEO_ACCUMULATOR || word == VIDEO_FRAME ||
           (word >= VIDEO_GLYPH_CONTROL && word <= VIDEO_DISPLAY_GLYPH_ORIGIN);
}

static bool video_words_valid(const uint8_t *state)
{
    for (uint32_t word = 0; word < CONS32_VIDEO_WORDS; word++) {
        uint32_t value = video_read(state, (enum video_word)word);
        bool kept = video_word_kept(word);
        if ((kept && !video_word_valid((enum video_word)word, value)) || (!kept && value != 0)) {
            return false;
        }
    }
    for (uint32_t word = 0; word <= VIDEO_EXTENSION_RESERVED; word++) {
        bool kept = word == VIDEO_DISPLAY_COPPER_SELECT || word == VIDEO_DISPLAY_COPPER_EFFECTIVE ||
                    word == VIDEO_DISPLAY_COPPER_ERROR;
        if (!kept && video_extension_read(state, (enum video_extension_word)word) != 0) {
            return false;
        }
    }
    return video_extension_read(state, VIDEO_DISPLAY_COPPER_SELECT) <= 3 &&
           video_copper_state_valid(state, true, true);
}

/* Graphics V2 words 19, 25-31, 42-47 and 64-255 are reserved. */
static bool gfx2_word_reserved(uint32_t word)
{
    return word == 19 || (word >= 25 && word <= 31) || (word >= 42 && word <= 47) || word >= 64;
}

/* The most each word may hold. Reserved words hold zero, and counters anything. */
static uint32_t gfx2_word_limit(uint32_t word)
{
    if (gfx2_word_reserved(word)) {
        return 0;
    }
    switch (word) {
    case GFX2_CONTROL:
    case GFX2_COMMIT_STATE:
        return 3;
    case GFX2_FRAME_STATE:
    case GFX2_UPLOAD_STATE:
        return 2;
    case GFX2_DEFERRED:
    case GFX2_RASTER_FRONT:
    case GFX2_SCENE_FRONT:
    case GFX2_RELEASE_IN_WINDOW:
    case GFX2_LONG_ACCESS:
        return 1;
    case GFX2_COPY_WINDOW:
        return GFX2_BANK_COPY_EDGES;
    case GFX2_UPLOAD_RESULT:
        return 4;
    case GFX2_UPLOAD_NEXT_DRAIN:
        /* 3 only inside a push edge, before its tick (gfx2_between_edges_valid). */
        return GFX2_UPLOAD_DRAIN_EDGES + 1;
    default:
        return UINT32_MAX;
    }
}

static bool page_valid(uint32_t address, uint32_t bytes, uint32_t vram)
{
    return (address & 3) == 0 && address <= vram - bytes;
}

static bool bindings_valid(const uint8_t *state)
{
    uint32_t vram = reg_read(state, VRAM_BYTES);
    return page_valid(gfx2_word(state, GFX2_RASTER_PAGE0), GFX2_RASTER_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_RASTER_PAGE1), GFX2_RASTER_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_SCENE_PAGE0), GFX2_SCENE_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_SCENE_PAGE1), GFX2_SCENE_PAGE_BYTES, vram) &&
           gfx2_scene_size_valid(gfx2_word(state, GFX2_SCENE_SIZE));
}

bool gfx2_valid(const uint8_t *state)
{
    for (uint32_t i = 0; i < CONS32_FRAME_BYTES; i++) {
        if (state[i] != 0) {
            return false;
        }
    }
    for (uint32_t word = 0; word < CONS32_V2_GFX_WORDS; word++) {
        if (gfx2_word(state, word) > gfx2_word_limit(word)) {
            return false;
        }
    }
    /* Source 7, BLIT, never rises in peripherals v14. */
    return (reg_read(state, IRQ_PENDING) & (UINT32_C(1) << IRQ_BLIT)) == 0 &&
           video_words_valid(state) && bindings_valid(state) && gfx2_state_valid(state) &&
           gfx2_upload_valid(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
