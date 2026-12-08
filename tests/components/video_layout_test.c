/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void layout_constants(void)
{
    assert(CONS32_VIDEO_OFFSET == 35986944);
    assert(CONS32_VIDEO_WORDS == 64);
    assert(CONS32_HIRES_OFFSET == 35987200);
    assert(CONS32_TILE_OFFSET == 36773632);
    assert(CONS32_MAP_OFFSET == 37035776);
    assert(CONS32_SPRITE_OFFSET == 37101312);
    assert(CONS32_SCENE_PALETTE_OFFSET == 37109504);
    assert(CONS32_SCENE_OFFSET == 37111552);
    assert(CONS32_VIDEO_EXTENSION_OFFSET == 37725952);
    assert(CONS32_VIDEO_EXTENSION_WORDS == 32);
    assert(CONS32_COPPER_PALETTE_OFFSET == 37726080);
    assert(CONS32_COPPER_BANK_OFFSET == 37727104);
    assert(CONS32_BLIT_SCRATCH_OFFSET == 37759872);
    assert(CONS32_RASTER_640_PAGE0_OFFSET == 38022016);
    assert(CONS32_RASTER_640_PAGE1_OFFSET == 38329216);
    assert(CONS32_RASTER_1024_PAGE0_OFFSET == 38636416);
    assert(CONS32_RASTER_1024_PAGE1_OFFSET == 39422848);
    assert(CONS32_GLYPH_MAP_OFFSET == 40209280);
    assert(CONS32_GLYPH_RAM_OFFSET == 40258432);
    assert(CONS32_REGION_OFFSET == 40291200);
    assert(CONS32_DEVICE_BYTES == 40294272);
    assert(cons32_cpu_abi_version() == 21);
}

static void video_reset_values(uint8_t *state)
{
    const uint32_t expected[64] = {
        [VIDEO_SCENE_SIZE] = 0x01e00280,
        [VIDEO_BG1_PA] = 0x00010000,
        [VIDEO_BG1_PD] = 0x00010000,
        [VIDEO_CLIP_SIZE] = 0x03000400,
        [VIDEO_DISPLAY_CLIP_SIZE] = 0x03000400,
        [VIDEO_BACK_SIZE] = 0x01e00280,
        [VIDEO_FRONT_SIZE] = 0x01e00280,
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t word = 0; word < 64; word++) {
        assert(video_read(state, (enum video_word)word) == expected[word]);
    }
    for (uint32_t copy = 0; copy < 2; copy++) {
        const uint8_t *palette = state + CONS32_SCENE_PALETTE_OFFSET + copy * 1024;
        assert(le_read(palette + 255 * 4) == 0x00ffffff);
        assert(le_read(palette + 3 * 4) == 0x000000ff);
    }
    assert(cons32_devices_valid(state) == 1);
}

static void video_reset_clears_vram(uint8_t *state)
{
    uint32_t disk = CONS32_DISK_OFFSET + CONS32_DISK_BYTES - 1;
    uint32_t sample = CONS32_VIDEO_OFFSET - 1;
    state[disk] = 0x5a;
    state[sample] = 0xa5;
    memset(state + CONS32_VIDEO_OFFSET, 0xff, CONS32_DEVICE_BYTES - CONS32_VIDEO_OFFSET);
    video_reset_values(state);
    for (uint32_t i = CONS32_HIRES_OFFSET; i < CONS32_SCENE_PALETTE_OFFSET; i++) {
        assert(state[i] == 0);
    }
    for (uint32_t i = CONS32_SCENE_OFFSET; i < CONS32_GLYPH_RAM_OFFSET; i++) {
        assert(state[i] == 0);
    }
    /* Glyph RAM resets to the boot font, which Font RAM also holds, and zero above it. */
    assert(memcmp(state + CONS32_GLYPH_RAM_OFFSET, state + CONS32_FONT_OFFSET,
                  CONS32_FONT_BYTES) == 0);
    for (uint32_t i = CONS32_GLYPH_RAM_OFFSET + CONS32_FONT_BYTES; i < CONS32_REGION_OFFSET; i++) {
        assert(state[i] == 0);
    }
    /* Region 0's size word, working and latched, is 1024 x 768, and the rest of the table 0. */
    for (uint32_t i = 0; i < CONS32_REGION_BYTES; i += 4) {
        uint32_t expected = i == 4 || i == 260 ? 0x03000400 : 0;
        assert(le_read(state + CONS32_REGION_OFFSET + i) == expected);
    }
    assert(state[disk] == 0x5a);
    assert(state[sample] == 0xa5);
}

static void irq_enable_eight_bits(uint8_t *state)
{
    uint32_t enable = 0xf005a004;
    assert(cons32_devices_bus(state, CONS32_BUS_WRITE, enable, 0xffffffe5, 15) == CONS32_BUS_READY);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, enable, 0, 15) == (CONS32_BUS_READY | 0xe5));
}

static void video_word_validation(uint8_t *state)
{
    const struct {
        enum video_word word;
        uint32_t value;
    } invalid[] = {
        {VIDEO_SCENE_SIZE, 0x01e00281},    {VIDEO_BG1_CONTROL, 0x30},     {VIDEO_DISPLAY_KEY, 256},
        {VIDEO_SPRITE_RESULT, 0x00100071}, {VIDEO_ACCUMULATOR, 16000000}, {(enum video_word)63, 1},
        {VIDEO_GLYPH_CONTROL, 7},          {VIDEO_DISPLAY_GLYPH_CONTROL, 8},
        {VIDEO_GLYPH_FONT, 0x1000},        {VIDEO_DISPLAY_GLYPH_FONT, 0x1000},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        enum video_word word = invalid[i].word;
        uint32_t saved = video_read(state, word);
        video_write(state, word, invalid[i].value);
        assert(cons32_devices_valid(state) == 0);
        video_write(state, word, saved);
    }
    assert(cons32_devices_valid(state) == 1);
}

void test_video_layout(void)
{
    layout_constants();
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    video_reset_values(state);
    video_reset_clears_vram(state);
    irq_enable_eight_bits(state);
    video_word_validation(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
