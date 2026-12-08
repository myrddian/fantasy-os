/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit_test.h"

#include <stdlib.h>

static void expect_first_pixel(const uint8_t *state, uint8_t *rgb, uint32_t raster_width,
                               uint32_t raster_height, uint32_t color)
{
    uint32_t width, height;
    assert(cons32_video_compose(state, rgb, CONS32_COMPOSE_MAX_BYTES, &width, &height) == 1);
    assert(width == raster_width && height == raster_height);
    assert(rgb[0] == (uint8_t)(color >> 16));
    assert(rgb[1] == (uint8_t)(color >> 8));
    assert(rgb[2] == (uint8_t)color);
}

static void retire_at_vblank(uint8_t *state, uint8_t *rgb, bool release)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, 0xf0050000 + 4 * 5, 0x112233);
    write_word(state, 0xf0050000 + 4 * 7, 0x456789);
    write_word(state, FB_640, 5);
    write_word(state, REG_BUFFER_CONTROL, 1);
    assert(vwrite(state, REG_FLIP, 1) == BUS_FAILURE);
    expect_first_pixel(state, rgb, 640, 480, 0x112233);
    tick(state, FIRST_VBLANK);
    expect_word(state, REG_BUFFER_STATUS, 1);
    assert(vwrite(state, REG_FLIP, 0) == BUS_FAILURE);
    assert(vwrite(state, REG_FLIP, 3) == BUS_FAILURE);
    expect_word(state, REG_BUFFER_STATUS, 1);
    expect_first_pixel(state, rgb, 640, 480, 0);

    tick(state, FIRST_VBLANK - 42);
    set_blit_destination(state, FB_640, 0, 0);
    write_word(state, REG_BLIT_COLOR, 7);
    write_word(state, REG_BLIT_SIZE, 0x00010002);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_EDGES, 42);
    write_word(state, REG_FLIP, 1);
    write_word(state, REG_FLIP, 1);
    tick(state, 41);
    expect_word(state, REG_FRAME, 1);
    expect_word(state, REG_BLIT_REMAINING, 1);
    expect_word(state, REG_BUFFER_STATUS, 0x101);
    assert(vread(state, FB_640) == 0);
    assert(vwrite(state, FB_640, 0) == 0);
    expect_first_pixel(state, rgb, 640, 480, 0);

    if (release) {
        write_word(state, REG_SCENE_COPPER, 3);
        write_word(state, REG_DISPLAY_COPPER, 3);
        assert(vwrite(state, REG_RELEASE, 2) == BUS_FAILURE);
        write_word(state, REG_RELEASE, 1);
        expect_word(state, REG_SCENE_COPPER, 0);
        expect_word(state, REG_DISPLAY_COPPER, 0);
        expect_word(state, REG_BUFFER_CONTROL, 0);
        expect_word(state, REG_BUFFER_STATUS, 1);
        expect_word(state, REG_BLIT_REMAINING, 1);
        assert(vread(state, FB_640) == 0);
    }
    tick(state, 1);
    expect_word(state, REG_FRAME, 2);
    expect_word(state, REG_BLIT_REMAINING, 0);
    expect_word(state, REG_BUFFER_STATUS, release ? 0 : 0x11);
    expect_word(state, REG_FLIPS_640, release ? 0 : 1);
    expect_word(state, FB_640, release ? 5 : 0);
    expect_first_pixel(state, rgb, 640, 480, release ? 0x112233 : 0x456789);
}

static void toggle_during_long_blit(uint8_t *state, uint8_t *rgb)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, 0xf0050000 + 4 * 5, 0x112233);
    write_word(state, 0xf0050000 + 4 * 6, 0x223344);
    write_word(state, 0xf0050000 + 4 * 7, 0x456789);
    write_word(state, REG_RASTER, 1);
    write_word(state, FB_1024, 5);
    write_word(state, REG_BUFFER_CONTROL, 2);
    tick(state, FIRST_VBLANK);
    write_word(state, FB_1024, 6);
    write_word(state, REG_FLIP, 2);
    tick(state, FIRST_VBLANK);
    expect_word(state, REG_BUFFER_STATUS, 0x22);
    expect_first_pixel(state, rgb, 1024, 768, 0x223344);

    tick(state, FIRST_VBLANK - 2);
    set_blit_destination(state, FB_1024, 0, 0);
    write_word(state, REG_BLIT_COLOR, 7);
    write_word(state, REG_BLIT_SIZE, 0x03000400);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_EDGES, 792608);
    write_word(state, REG_FLIP, 2);
    tick(state, 1);
    expect_word(state, REG_FRAME, 3);
    expect_word(state, REG_BUFFER_STATUS, 0x222);
    expect_word(state, REG_FLIPS_1024, 1);

    write_word(state, REG_BUFFER_CONTROL, 0);
    tick(state, FIRST_VBLANK);
    expect_word(state, REG_BUFFER_STATUS, 0x20);
    expect_word(state, FB_1024, 5);
    expect_first_pixel(state, rgb, 1024, 768, 0x112233);

    write_word(state, REG_BUFFER_CONTROL, 2);
    tick(state, FIRST_VBLANK);
    expect_word(state, REG_BUFFER_STATUS, 0x22);
    expect_word(state, REG_BLIT_REMAINING, 259273);
    assert(vread(state, FB_1024) == 0);
    expect_first_pixel(state, rgb, 1024, 768, 0x223344);

    tick(state, 259273);
    expect_word(state, FB_1024, 0x07070707);
    write_word(state, REG_FLIP, 2);
    expect_word(state, FB_1024, 0x07070707);
    assert(vwrite(state, FB_1024, 0) == BUS_FAILURE);
    write_word(state, REG_BLIT_DST_XY, 0x7fff7fff);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 0x60);
    expect_word(state, REG_BLIT_EDGES, 792608);
    tick(state, 7393);
    expect_word(state, REG_FRAME, 6);
    expect_word(state, REG_BUFFER_STATUS, 2);
    expect_word(state, REG_FLIPS_1024, 2);
    expect_first_pixel(state, rgb, 1024, 768, 0x456789);
}

static void source_lock_follows_physical_store(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, FB_1024, 0x11223344);
    set_blit_source(state, FB_1024, 0, 0);
    set_blit_destination(state, SCRATCH, 0, 341);
    write_word(state, REG_BLIT_SIZE, 0x03000155);
    tick(state, FIRST_VBLANK - 1);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_EDGES, 531488);
    assert(vwrite(state, FB_1024, 0) == 0);
    expect_word(state, FB_1024, 0x11223344);

    write_word(state, REG_BUFFER_CONTROL, 2);
    tick(state, 1);
    write_word(state, FB_1024, 0x12345678);
    write_word(state, REG_BUFFER_CONTROL, 0);
    tick(state, FIRST_VBLANK);
    expect_word(state, REG_BLIT_REMAINING, 264820);
    assert(vwrite(state, FB_1024, 0) == 0);
    expect_word(state, FB_1024, 0x11223344);
    tick(state, 264820);
    expect_word(state, SCRATCH, 0x11223344);
    write_word(state, FB_1024, 0);
}

void test_video_raster(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    uint8_t *rgb = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state != NULL && rgb != NULL);
    retire_at_vblank(state, rgb, false);
    retire_at_vblank(state, rgb, true);
    toggle_during_long_blit(state, rgb);
    source_lock_follows_physical_store(state);
    free(rgb);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
