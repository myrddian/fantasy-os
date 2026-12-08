/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_copper_test.h"

#include "../../hardware/devices/video_internal.h"

#include <stdlib.h>
#include <string.h>

/* Display Copper targets 005-007 move the glyph plane per raster row (peripherals v11). */

#define GLYPH_CONTROL_TARGET 5
#define GLYPH_FONT_TARGET 6
#define GLYPH_ORIGIN_TARGET 7
#define BLANK_GLYPH 1
#define FOREGROUND 200
#define BACKGROUND 100

/* Raster 1 with the test pattern, every cell an opaque blank glyph 1 and glyph 257 solid, and
 * the glyph plane on in 8 x 16 cells. */
static void glyph_fixture(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c010, 1);
    copper_grey_palette(state);
    copper_fill_pattern(state + CONS32_HIRES_OFFSET, 1024, 768);
    memset(state + CONS32_GLYPH_RAM_OFFSET + 16 * BLANK_GLYPH, 0, 16);
    memset(state + CONS32_GLYPH_RAM_OFFSET + 16 * (256 + BLANK_GLYPH), 0xff, 16);
    uint32_t cell = BLANK_GLYPH | FOREGROUND << 12 | BACKGROUND << 20;
    for (uint32_t i = 0; i < CONS32_GLYPH_MAP_BYTES / 4; i++) {
        le_write(state + CONS32_GLYPH_MAP_OFFSET + 4 * i, cell);
    }
    copper_write(state, 0xf005c0f0, 1);
}

static void glyph_run(uint8_t *state, uint8_t *pixels)
{
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_vblank(state);
    copper_word(state, COPPER_DISPLAY_STATUS, 1);
    copper_compose(state, pixels, 1024, 768);
}

static void glyph_font_per_band(uint8_t *state, uint8_t *pixels)
{
    glyph_fixture(state);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 400, GLYPH_FONT_TARGET, 256);
    glyph_run(state, pixels);
    copper_grey(pixels, 1024, 0, 0, BACKGROUND);
    copper_grey(pixels, 1024, 7, 399, BACKGROUND);
    copper_grey(pixels, 1024, 0, 400, FOREGROUND);
    copper_grey(pixels, 1024, 1023, 767, FOREGROUND);
    /* The working and display registers keep their own values. */
    copper_word(state, 0xf005c0f4, 0);
}

/* Review Focus 5: cell row 25 covers raster rows 400-415, and a move at row 408 splits it. */
static void glyph_font_mid_cell(uint8_t *state, uint8_t *pixels)
{
    glyph_fixture(state);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 408, GLYPH_FONT_TARGET, 256);
    glyph_run(state, pixels);
    copper_grey(pixels, 1024, 0, 400, BACKGROUND);
    copper_grey(pixels, 1024, 5, 407, BACKGROUND);
    copper_grey(pixels, 1024, 0, 408, FOREGROUND);
    copper_grey(pixels, 1024, 7, 415, FOREGROUND);
    copper_grey(pixels, 1024, 0, 416, FOREGROUND);
}

static void glyph_control_and_origin(uint8_t *state, uint8_t *pixels)
{
    glyph_fixture(state);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 100, GLYPH_CONTROL_TARGET, 0);
    copper_move(state, COPPER_DISPLAY_BANK, 1, 200, GLYPH_CONTROL_TARGET, 1);
    copper_move(state, COPPER_DISPLAY_BANK, 2, 300, GLYPH_ORIGIN_TARGET, 4);
    copper_move(state, COPPER_DISPLAY_BANK, 3, 340, GLYPH_ORIGIN_TARGET, 0);
    glyph_run(state, pixels);

    copper_grey(pixels, 1024, 3, 99, BACKGROUND);
    copper_grey(pixels, 1024, 3, 100, copper_pattern(3, 100));
    copper_grey(pixels, 1024, 900, 199, copper_pattern(900, 199));
    copper_grey(pixels, 1024, 3, 200, BACKGROUND);
    /* Origin X 4 over rows 300-339 leaves columns 0-3 of that band to the raster. */
    copper_grey(pixels, 1024, 3, 299, BACKGROUND);
    copper_grey(pixels, 1024, 0, 300, copper_pattern(0, 300));
    copper_grey(pixels, 1024, 3, 339, copper_pattern(3, 339));
    copper_grey(pixels, 1024, 4, 300, BACKGROUND);
    copper_grey(pixels, 1024, 1023, 320, BACKGROUND);
    copper_grey(pixels, 1024, 0, 340, BACKGROUND);
}

static void expect_bad_move(uint8_t *state, uint32_t target, uint32_t value)
{
    glyph_fixture(state);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 0, GLYPH_ORIGIN_TARGET, 4);
    copper_move(state, COPPER_DISPLAY_BANK, 1, 10, target, value);
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_vblank(state);
    copper_word(state, COPPER_DISPLAY_STATUS, 0x00010100);
}

static void glyph_bad_values(uint8_t *state, uint8_t *pixels)
{
    expect_bad_move(state, GLYPH_CONTROL_TARGET, 7);
    expect_bad_move(state, GLYPH_CONTROL_TARGET, 8);
    expect_bad_move(state, GLYPH_FONT_TARGET, 0x1000);
    expect_bad_move(state, 8, 0);
    expect_bad_move(state, 0x3f, 0);
    expect_bad_move(state, 0x80, 0);
    /* The invalid list falls back to the base settings: origin 0, so column 0 is a cell. */
    copper_compose(state, pixels, 1024, 768);
    copper_grey(pixels, 1024, 0, 0, BACKGROUND);

    /* Every origin and every region word is a valid value. */
    glyph_fixture(state);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 0, GLYPH_CONTROL_TARGET, 5);
    copper_move(state, COPPER_DISPLAY_BANK, 1, 0, GLYPH_FONT_TARGET, 0xfff);
    copper_move(state, COPPER_DISPLAY_BANK, 2, 0, GLYPH_ORIGIN_TARGET, 0xffffffff);
    copper_move(state, COPPER_DISPLAY_BANK, 3, 1, 0x40, 0xffffffff);
    copper_move(state, COPPER_DISPLAY_BANK, 4, 1, 0x7f, 0xffffffff);
    glyph_run(state, pixels);
    assert(cons32_devices_valid(state) == 1);
}

void test_video_copper_glyph(void)
{
    uint8_t *state = calloc(1, CONS32_DEVICE_BYTES);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state && pixels);
    glyph_font_per_band(state, pixels);
    glyph_font_mid_cell(state, pixels);
    glyph_control_and_origin(state, pixels);
    glyph_bad_values(state, pixels);
    free(pixels);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
