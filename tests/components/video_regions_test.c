/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_regions_test.h"

#include <stdlib.h>
#include <string.h>

/* Raster regions at F005C200-F005C2FF and display Copper targets 040-07F (peripherals v11). */

static void regions_registers(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t i = 0; i < 16; i++) {
        for (uint32_t j = 0; j < 4; j++) {
            copper_word(state, REGION_REG(i, j), i == 0 && j == 1 ? 0x03000400 : 0);
        }
    }
    copper_write(state, REGION_REG(15, 3), 0xffffffff);
    copper_word(state, REGION_REG(15, 3), 0xffffffff);
    uint64_t width = CONS32_BUS_READY | CONS32_BUS_REFUSED |
                     (uint64_t)CONS32_REFUSAL_WIDTH << CONS32_BUS_REFUSAL_SHIFT;
    assert(cons32_devices_bus_profile(state, CONS32_BUS_WRITE, REGION_REG(3, 2), 1, 3,
                                      CONS32_BUS_PROFILE_V5_1) == width);
    assert(cons32_devices_bus_profile(state, CONS32_BUS_READ, 0xf005c300, 0, 15,
                                      CONS32_BUS_PROFILE_V5_1) ==
           (CONS32_BUS_READY | CONS32_BUS_ERROR));
    copper_word(state, REGION_REG(3, 2), 0);
    assert(cons32_devices_valid(state) == 1);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_word(state, REGION_REG(15, 3), 0);
}

/* Region 0 at reset is the identity in raster 1 and invalid, so disabled, in raster 0. */
static void regions_identity(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    const TestRegion none[16] = {0};
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);
    expect_frame(pixels, none, raster, 1024, 768);
    uint8_t *saved = malloc(3 * 1024 * 768);
    assert(saved);
    memcpy(saved, pixels, 3 * 1024 * 768);
    copper_write(state, REGION_REG(0, 1), 0);
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);
    assert(memcmp(saved, pixels, 3 * 1024 * 768) == 0);
    free(saved);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_grey_palette(state);
    copper_fill_pattern(state, 640, 480);
    copper_vblank(state);
    copper_compose(state, pixels, 640, 480);
    expect_frame(pixels, none, state, 640, 480);
}

/* Region 0 at reset is the background, so panes in regions 1 and 2 show over it, each rotating
 * its own source in place, and the pixels between them come from region 0. */
static void regions_side_by_side(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    TestRegion regions[16] = {
        {0, 0, 1024, 768, 0, 0, 0, 0},
        {100, 100, 200, 300, 100, 100, 0, 10},
        {400, 100, 200, 300, 400, 100, 0, 37},
    };
    region_set(state, 1, regions[1]);
    region_set(state, 2, regions[2]);
    /* The words are latched at vertical blank. */
    copper_compose(state, pixels, 1024, 768);
    copper_grey(pixels, 1024, 100, 100, copper_pattern(100, 100));
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);
    expect_frame(pixels, regions, raster, 1024, 768);
    copper_grey(pixels, 1024, 100, 100, copper_pattern(100, 110));
    copper_grey(pixels, 1024, 299, 389, copper_pattern(299, 399));
    copper_grey(pixels, 1024, 299, 390, copper_pattern(299, 100));
    copper_grey(pixels, 1024, 350, 200, copper_pattern(350, 200));
    copper_grey(pixels, 1024, 400, 362, copper_pattern(400, 399));
    copper_grey(pixels, 1024, 400, 363, copper_pattern(400, 100));
    copper_grey(pixels, 1024, 700, 200, copper_pattern(700, 200));
}

/* Region 1 wins over region 0 and over region 2 where they overlap, with region 0 scrolled so
 * that every source is visible. */
static void regions_priority_over_background(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    TestRegion regions[16] = {
        {0, 0, 1024, 768, 0, 0, 5, 7},
        {100, 100, 100, 100, 500, 500, 0, 0},
        {150, 150, 100, 100, 0, 600, 0, 0},
    };
    for (uint32_t i = 0; i < 3; i++) {
        region_set(state, i, regions[i]);
    }
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);
    expect_frame(pixels, regions, raster, 1024, 768);
    copper_grey(pixels, 1024, 50, 50, copper_pattern(55, 57));
    copper_grey(pixels, 1024, 100, 100, copper_pattern(500, 500));
    copper_grey(pixels, 1024, 160, 160, copper_pattern(560, 560));
    copper_grey(pixels, 1024, 210, 210, copper_pattern(60, 660));
}

static void regions_priority_and_invalid(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    TestRegion regions[16] = {
        {0, 0, 0, 0, 0, 0, 0, 0},
        {50, 50, 100, 100, 500, 500, 3, 4},
        {100, 100, 100, 100, 0, 600, 0, 0},
        {300, 300, 50, 50, 0, 0, 50, 0},
        {400, 400, 50, 50, 1000, 0, 0, 0},
        {500, 0, 10, 10, 0, 760, 0, 0},
        {600, 600, 50, 50, 974, 718, 49, 49},
        {1000, 700, 100, 100, 0, 0, 7, 9},
        {0, 0, 0, 100, 0, 0, 0, 0},
        {200, 300, 30, 30, 10, 10, 0, 30},
    };
    for (uint32_t i = 0; i < 16; i++) {
        region_set(state, i, regions[i]);
    }
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);
    expect_frame(pixels, regions, raster, 1024, 768);
    copper_grey(pixels, 1024, 120, 120, raster[1024 * (500 + 74) + 500 + 73]);
    copper_grey(pixels, 1024, 310, 310, copper_pattern(310, 310));
    copper_grey(pixels, 1024, 600, 600, raster[1024 * 767 + 1023]);
    assert(cons32_devices_valid(state) == 1);
}

/* Ruling B-R4: a moved word is checked from its row. An invalid region is disabled until a later
 * move makes it valid, and the next frame starts again from the latched words. */
static void regions_per_band(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    TestRegion regions[16] = {
        {0, 0, 1024, 768, 0, 0, 0, 0},
        {100, 100, 200, 400, 100, 100, 0, 0},
        {400, 0, 64, 64, 400, 200, 0, 70},
        {600, 0, 64, 64, 600, 100, 0, 0},
    };
    for (uint32_t i = 0; i < 4; i++) {
        region_set(state, i, regions[i]);
    }
    copper_move(state, COPPER_DISPLAY_BANK, 0, 20, REGION_TARGET(3, 3), PACK(64, 0));
    copper_move(state, COPPER_DISPLAY_BANK, 1, 30, REGION_TARGET(2, 3), PACK(0, 5));
    copper_move(state, COPPER_DISPLAY_BANK, 2, 40, REGION_TARGET(3, 3), PACK(1, 0));
    copper_move(state, COPPER_DISPLAY_BANK, 3, 300, REGION_TARGET(1, 3), PACK(0, 25));
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_vblank(state);
    copper_word(state, COPPER_DISPLAY_STATUS, 1);
    copper_compose(state, pixels, 1024, 768);

    for (uint32_t y = 0; y < 768; y++) {
        regions[3].scroll_x = y >= 20 && y < 40 ? 64 : y >= 40 ? 1 : 0;
        regions[2].scroll_y = y >= 30 ? 5 : 70;
        regions[1].scroll_y = y >= 300 ? 25 : 0;
        expect_row(pixels, regions, raster, 1024, 768, y);
    }
    copper_grey(pixels, 1024, 100, 299, copper_pattern(100, 299));
    copper_grey(pixels, 1024, 100, 300, copper_pattern(100, 325));
    copper_grey(pixels, 1024, 400, 29, copper_pattern(400, 29));
    copper_grey(pixels, 1024, 400, 30, copper_pattern(400, 235));
    /* The register still reads the latched value: Copper moves change no register. */
    copper_word(state, REGION_REG(1, 3), 0);
}

/* The scene window and the glyph plane keep their own origins while region 1 scrolls. */
static void regions_leave_scene_and_glyphs(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    for (uint32_t y = 100; y < 500; y++) {
        memset(raster + 1024 * y + 150, 255, 20);
    }
    TestRegion regions[16] = {
        {0, 0, 1024, 768, 0, 0, 0, 0},
        {100, 100, 200, 400, 100, 100, 0, 0},
    };
    region_set(state, 0, regions[0]);
    region_set(state, 1, regions[1]);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 300, REGION_TARGET(1, 3), PACK(0, 25));
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_write(state, 0xf0252000, 0x123456);
    copper_write(state, 0xf005c080, 1);
    copper_write(state, 0xf005c084, PACK(150, 320));
    copper_write(state, 0xf005c088, PACK(150, 320));
    copper_write(state, 0xf005c08c, PACK(20, 20));
    copper_write(state, 0xf005c090, 255);
    uint32_t transparent = 1u | 1u << 28;
    for (uint32_t i = 0; i < CONS32_GLYPH_MAP_BYTES / 4; i++) {
        le_write(state + CONS32_GLYPH_MAP_OFFSET + 4 * i, transparent);
    }
    memset(state + CONS32_GLYPH_RAM_OFFSET + 16, 0, 16);
    memset(state + CONS32_GLYPH_RAM_OFFSET + 16 * 257, 0xff, 16);
    le_write(state + CONS32_GLYPH_MAP_OFFSET + 512 * 22 + 4 * 30, 257 | 200u << 12);
    copper_write(state, 0xf005c0f0, 1);
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);

    copper_rgb(pixels, 1024, 150, 320, 0x123456);
    copper_rgb(pixels, 1024, 169, 339, 0x123456);
    copper_grey(pixels, 1024, 149, 320, copper_pattern(149, 345));
    copper_grey(pixels, 1024, 150, 319, 255);
    copper_grey(pixels, 1024, 170, 320, copper_pattern(170, 345));
    copper_grey(pixels, 1024, 240, 352, 200);
    copper_grey(pixels, 1024, 247, 367, 200);
    copper_grey(pixels, 1024, 239, 352, copper_pattern(239, 377));
    copper_grey(pixels, 1024, 240, 368, copper_pattern(240, 393));
}

/* The key test reads the region-mapped pixel (ruling B-R13): region 1 scrolled 30 columns shows
 * the key column of framebuffer x 150-169 on screen x 120-139, so the scene shows there and not
 * over the unmapped key column. */
static void regions_move_the_key_holes(uint8_t *state, uint8_t *pixels)
{
    uint8_t *raster = hires_fixture(state);
    for (uint32_t y = 100; y < 500; y++) {
        memset(raster + 1024 * y + 150, 255, 20);
    }
    TestRegion pane = {100, 100, 200, 400, 100, 100, 30, 0};
    region_set(state, 1, pane);
    copper_write(state, 0xf0252000, 0x123456);
    copper_write(state, 0xf005c080, 1);
    copper_write(state, 0xf005c084, PACK(120, 200));
    copper_write(state, 0xf005c088, PACK(120, 200));
    copper_write(state, 0xf005c08c, PACK(50, 20));
    copper_write(state, 0xf005c090, 255);
    copper_vblank(state);
    copper_compose(state, pixels, 1024, 768);

    copper_rgb(pixels, 1024, 120, 200, 0x123456);
    copper_rgb(pixels, 1024, 139, 219, 0x123456);
    copper_grey(pixels, 1024, 140, 200, copper_pattern(170, 200));
    copper_grey(pixels, 1024, 150, 200, copper_pattern(180, 200));
    copper_grey(pixels, 1024, 169, 219, copper_pattern(199, 219));
    copper_grey(pixels, 1024, 119, 200, copper_pattern(149, 200));
}

/* In raster 0 the source must fit 640 x 480. */
static void regions_raster0(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_grey_palette(state);
    copper_fill_pattern(state, 640, 480);
    TestRegion regions[16] = {
        {0, 0, 1024, 768, 0, 0, 0, 0},
        {10, 10, 100, 100, 300, 300, 50, 99},
        {200, 0, 100, 10, 600, 0, 0, 0},
    };
    region_set(state, 1, regions[1]);
    region_set(state, 2, regions[2]);
    copper_vblank(state);
    copper_compose(state, pixels, 640, 480);
    expect_frame(pixels, regions, state, 640, 480);
    copper_grey(pixels, 640, 10, 10, copper_pattern(350, 399));
}

void test_video_regions(void)
{
    uint8_t *state = calloc(1, CONS32_DEVICE_BYTES);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state && pixels);
    regions_registers(state);
    regions_identity(state, pixels);
    regions_side_by_side(state, pixels);
    regions_priority_over_background(state, pixels);
    regions_priority_and_invalid(state, pixels);
    regions_per_band(state, pixels);
    regions_leave_scene_and_glyphs(state, pixels);
    regions_move_the_key_holes(state, pixels);
    regions_raster0(state, pixels);
    free(pixels);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
