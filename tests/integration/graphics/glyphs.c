/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "glyphs.h"

/* The LIBGFX glyph plane calls (spec/abi/libgfx-v1.md#glyph-plane). The program leaves HELLO in
 * map row 3 from column 2 in colours 15 on 1, prints its result, waits for a key and exits
 * without gfx_close, so libgfx_glyphs.sh can read the cells through MCP glyph_read while the
 * plane is shown and again after the kernel's task-end restore. */

static uint32_t hello[5];

static int32_t without_session(void)
{
    Cons32GfxGlyphs config = {1, 0, 0, 0, 0};
    static const uint8_t bits[16] = {0};

    INVALID(gfx_glyphs(&config));
    INVALID(gfx_glyph_cells(0, 0, hello, 1));
    INVALID(gfx_glyph_load(0, bits, 16));
    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    INVALID(gfx_glyphs(&config));
    INVALID(gfx_glyph_cells(0, 0, hello, 1));
    INVALID(gfx_glyph_load(0, bits, 16));
    OK(gfx_close());
    CHECK(*CONS32_GLYPH_CONTROL == 0);
    return 0;
}

static int32_t packing(void)
{
    CHECK(gfx_glyph_cell(65, 15, 1, 0) == 0x0010F041u);
    CHECK(gfx_glyph_cell(65, 15, 1, 1) == 0x1010F041u);
    CHECK(gfx_glyph_cell(0x1041u, 0x10Fu, 0x101u, 2) == 0x1010F041u);
    return 0;
}

static int32_t configuration(void)
{
    Cons32GfxGlyphs config = {1, 3, 0, 0, 0};

    INVALID(gfx_glyphs(&config));
    config.cell = 0;
    config.enabled = 2;
    INVALID(gfx_glyphs(&config));
    config.enabled = 1;
    config.font = 0x1000u;
    INVALID(gfx_glyphs(&config));
    config.font = 0;
    config.origin_x = 32768;
    INVALID(gfx_glyphs(&config));
    config.origin_x = -32768;
    config.origin_y = -32769;
    INVALID(gfx_glyphs(&config));
    INVALID(gfx_glyphs((const Cons32GfxGlyphs *)2));
    CHECK(*CONS32_GLYPH_CONTROL == 0 && *CONS32_GLYPH_ORIGIN == 0);

    config.cell = 2;
    config.font = 0xFFFu;
    config.origin_y = 32767;
    OK(gfx_glyphs(&config));
    CHECK(*CONS32_GLYPH_CONTROL == 5u && *CONS32_GLYPH_FONT == 0xFFFu &&
          *CONS32_GLYPH_ORIGIN == 0x7FFF8000u);
    Cons32GfxGlyphs text = {1, 0, 0, 0, 0};
    OK(gfx_glyphs(&text));
    CHECK(*CONS32_GLYPH_CONTROL == 1u && *CONS32_GLYPH_FONT == 0 && *CONS32_GLYPH_ORIGIN == 0);
    return 0;
}

static int32_t cells(void)
{
    static const uint8_t word[5] = {'H', 'E', 'L', 'L', 'O'};

    for (uint32_t i = 0; i < 5; ++i) {
        hello[i] = gfx_glyph_cell(word[i], 15, 1, 0);
    }
    OK(gfx_glyph_cells(2, 3, hello, 5));
    CHECK(CONS32_GLYPH_MAP[3 * 128 + 2] == hello[0] && CONS32_GLYPH_MAP[3 * 128 + 6] == hello[4]);
    INVALID(gfx_glyph_cells(124, 95, hello, 5));
    INVALID(gfx_glyph_cells(128, 95, hello, 0));
    INVALID(gfx_glyph_cells(0, 96, hello, 1));
    INVALID(gfx_glyph_cells(0, 95, (const uint32_t *)((uint32_t)hello + 2u), 1));
    CHECK(CONS32_GLYPH_MAP[95 * 128 + 124] == 0);
    OK(gfx_glyph_cells(123, 95, hello, 5));
    OK(gfx_glyph_cells(0, 95, hello, 0));
    CHECK(CONS32_GLYPH_MAP[95 * 128 + 127] == hello[4]);

    uint32_t row[128];
    for (uint32_t i = 0; i < 128; ++i) {
        row[i] = gfx_glyph_cell(i, 7, 0, 1);
    }
    OK(gfx_glyph_cells(0, 94, row, 128));
    CHECK(CONS32_GLYPH_MAP[94 * 128] == row[0] && CONS32_GLYPH_MAP[94 * 128 + 127] == row[127]);
    return 0;
}

static int32_t glyph_ram(void)
{
    uint8_t bits[19];

    for (uint32_t i = 0; i < 19; ++i) {
        bits[i] = (uint8_t)(0xA0u + i);
    }
    OK(gfx_glyph_load(300, bits, 16));
    CHECK(CONS32_GLYPH_RAM[300 * 16] == 0xA0u && CONS32_GLYPH_RAM[300 * 16 + 15] == 0xAFu);
    OK(gfx_glyph_load(301, bits + 1, 19 - 1));
    CHECK(CONS32_GLYPH_RAM[301 * 16] == 0xA1u && CONS32_GLYPH_RAM[302 * 16 + 1] == 0xB2u);
    CHECK(CONS32_GLYPH_RAM[65 * 16 + 3] != 0); /* the boot font's 'A' is intact */
    INVALID(gfx_glyph_load(2047, bits, 17));
    INVALID(gfx_glyph_load(2048, bits, 0));
    INVALID(gfx_glyph_load(0, (const uint8_t *)0, 1));
    OK(gfx_glyph_load(2047, bits, 16));
    CHECK(CONS32_GLYPH_RAM[32767] == 0xAFu);
    return 0;
}

static int32_t run(void)
{
    int32_t result = without_session();
    if (result == 0) {
        result = packing();
    }
    if (result == 0) {
        CHECK(gfx_open(CONS32_GFX_BUFFERED_1024, 0) == CONS32_DEVICE_OK);
        result = configuration();
    }
    if (result == 0) {
        result = cells();
    }
    if (result == 0) {
        result = glyph_ram();
    }
    if (result == 0) {
        result = blit_wait_checks();
    }
    if (result == 0) {
        result = queue_checks();
    }
    if (result == 0) {
        result = rubber_band_checks();
    }
    if (result == 0) {
        OK(gfx_present(0));
    }
    return result;
}

int32_t main(void)
{
    int32_t result = run();

    if (result != 0) {
        Print("GLYPHS check %d\n", result);
        return 1;
    }
    Print("GLYPHS checks passed\n");
    GetChar();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
