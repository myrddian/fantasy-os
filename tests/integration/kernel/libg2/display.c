/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's palette and display calls (spec/abi/libg2-v1.md#palette-and-display) on a V2 machine:
 * the palettes, the presentation registers, a region, the glyph plane, the reads of glyph RAM
 * and Font RAM, a lent screen and the Display Copper (display_copper.c). The suite puts
 * build/font8x16.bin on the disk at FONT_FILE. */

#define SCENE_PALETTE ((volatile uint32_t *)0xF0252000)
#define RASTER_PALETTE ((volatile uint32_t *)0xF0050000)
#define PRESENT(n) GFX_REGISTER(0x080u + 4u * (uint32_t)(n))
#define GLYPH_FONT GFX_REGISTER(0x0F4u)
#define GLYPH_ORIGIN GFX_REGISTER(0x0F8u)
#define REGION_WORD(i, j) GFX_REGISTER(0x200u + 16u * (uint32_t)(i) + 4u * (uint32_t)(j))
#define GLYPH_MAP ((volatile uint32_t *)0xF02A0000)
#define FONT_FILE "/BIN/TST/FONT.BIN"

static uint32_t colours[256];
static uint32_t back[256];

/* palette: 256 raster entries and a run of scene entries are written and read back; a bad
 * palette, range or colour is INVALID and writes nothing. */
static int32_t palette(void)
{
    for (uint32_t i = 0; i < 256u; i++) {
        colours[i] = ((i * 0x010203u) ^ 0x405060u) & 0xFFFFFFu;
    }
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, colours, 256u));
    OK(g2_palette_get(CONS32_G2_PALETTE_RASTER, 0, back, 256u));
    CHECK(memcmp(colours, back, sizeof(colours)) == 0 && RASTER_PALETTE[200] == colours[200]);
    OK(g2_palette_set(CONS32_G2_PALETTE_SCENE, 3, colours + 10, 40u));
    CHECK(SCENE_PALETTE[3] == colours[10] && SCENE_PALETTE[42] == colours[49]);
    OK(g2_palette_get(CONS32_G2_PALETTE_SCENE, 42, back, 1u));
    CHECK(back[0] == colours[49]);
    uint32_t first = colours[0];
    colours[0] = 0x123456u;
    colours[5] = 0x1000000u;
    CHECK(g2_palette_set(0, 0, colours, 6u) == CONS32_DEVICE_INVALID && RASTER_PALETTE[0] == first);
    CHECK(g2_palette_set(2u, 0, colours, 1u) == CONS32_DEVICE_INVALID);
    CHECK(g2_palette_set(0, 250u, colours, 7u) == CONS32_DEVICE_INVALID);
    CHECK(g2_palette_get(0, 0, (uint32_t *)((uint32_t)back + 2u), 1u) == CONS32_DEVICE_INVALID);
    return 0;
}

/* present and region: the registers read as written; bad values are INVALID. */
static int32_t present_region(void)
{
    Cons32G2Present p = {3u, CONS32_PACK_XY(-4, 2), CONS32_PACK_XY(8, 6),
                         CONS32_PACK_XY(613, 409), 77u};
    Cons32G2Region r = {10u, 20u, 300u, 200u, 5u, 6u, 7u, 65535u};

    OK(g2_present(&p));
    CHECK(*PRESENT(0) == 3u && *PRESENT(1) == p.origin && *PRESENT(2) == p.clip_origin);
    CHECK(*PRESENT(3) == p.clip_size && *PRESENT(4) == 77u);
    p.control = 4u;
    CHECK(g2_present(&p) == CONS32_DEVICE_INVALID);
    p.control = 0;
    p.key = 256u;
    CHECK(g2_present(&p) == CONS32_DEVICE_INVALID && *PRESENT(0) == 3u);
    OK(g2_region_set(3u, &r));
    CHECK(*REGION_WORD(3, 0) == CONS32_PACK_XY(10, 20));
    CHECK(*REGION_WORD(3, 1) == CONS32_PACK_XY(300, 200));
    CHECK(*REGION_WORD(3, 2) == CONS32_PACK_XY(5, 6));
    CHECK(*REGION_WORD(3, 3) == CONS32_PACK_XY(7, 65535));
    CHECK(g2_region_set(16u, &r) == CONS32_DEVICE_INVALID);
    r.w = 65536u;
    CHECK(g2_region_set(2u, &r) == CONS32_DEVICE_INVALID);
    r.w = 0;
    OK(g2_region_set(3u, &r));
    return 0;
}

/* glyphs: the registers, cells, rows and a move, read back from the map. */
static int32_t glyphs(void)
{
    Cons32G2Glyphs config = {1u, 2u, 17u, -3, 5};
    uint32_t cells[40];

    OK(g2_glyphs(&config));
    CHECK(*GLYPH_CONTROL == 5u && *GLYPH_FONT == 17u && *GLYPH_ORIGIN == CONS32_PACK_XY(-3, 5));
    config.cell = 3u;
    CHECK(g2_glyphs(&config) == CONS32_DEVICE_INVALID);
    config.cell = 0;
    config.font = 0;
    config.origin_x = 0;
    config.origin_y = 0;
    OK(g2_glyphs(&config));
    for (uint32_t i = 0; i < 40u; i++) {
        cells[i] = 0x100000u * i + 0x1000u + i;
    }
    OK(g2_glyph_cells(100u, 2u, cells, 28u));
    CHECK(GLYPH_MAP[2u * 128u + 100u] == cells[0] && GLYPH_MAP[2u * 128u + 127u] == cells[27]);
    CHECK(g2_glyph_cells(100u, 2u, cells, 29u) == CONS32_DEVICE_INVALID);
    CHECK(g2_glyph_cells(0, 0, NULL, 0) == CONS32_DEVICE_INVALID);
    OK(g2_glyph_rows(1u, 10u, cells, 20u, 18u, 2u));
    CHECK(GLYPH_MAP[10u * 128u + 1u] == cells[0] && GLYPH_MAP[11u * 128u + 18u] == cells[37]);
    OK(g2_glyph_move(50u, 11u, 1u, 10u, 18u, 2u));
    CHECK(GLYPH_MAP[11u * 128u + 50u] == cells[0] && GLYPH_MAP[12u * 128u + 67u] == cells[37]);
    CHECK(g2_glyph_move(5u, 10u, 1u, 10u, 18u, 1u) == CONS32_DEVICE_INVALID);
    return 0;
}

/* reads: Font RAM against the file, and glyph RAM after a load at glyph 4 of the 8 x 16 cell. */
static int32_t reads(void)
{
    uint8_t rows[32];
    uint8_t bits[32];
    uint8_t file[16];

    CHECK(FileReadAt(FONT_FILE, file, 16u, 1040u) == 4096);
    OK(g2_font_read(65u, rows, 1u));
    CHECK(memcmp(rows, file, 16u) == 0);
    CHECK(g2_font_read(255u, rows, 2u) == CONS32_DEVICE_INVALID);
    for (uint32_t i = 0; i < 32u; i++) {
        bits[i] = (uint8_t)(i * 37u + 11u);
    }
    OK(g2_glyph_load(4u, bits, 32u));
    memset(rows, 0, sizeof(rows));
    OK(g2_glyph_read(64u, rows, 32u));
    CHECK(memcmp(rows, bits, 32u) == 0);
    CHECK(g2_glyph_read(32767u, rows, 2u) == CONS32_DEVICE_INVALID);
    OK(g2_glyph_read(32767u, rows, 1u));
    return 0;
}

static volatile int32_t borrowed, give_back;

/* The type-9 returned event, which kernel v9 posts once HOLD has bound the lender's display. */
static bool returned_event(void)
{
    for (uint32_t i = 0; i < 64u; i++) {
        uint32_t e = (uint32_t)GetEvent();

        if ((e >> 24) == 9u && (e & 0xFFu) == 3u) {
            return true;
        }
    }
    return false;
}

static void borrower(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    borrowed = 1;
    while (give_back == 0) {
        TaskSleep(10);
    }
    TaskExit(0);
}

/* lent: while a thread borrows the screen (kernel v9: GraphicsOwned reads 0), every call is
 * CONFLICT, before its arguments are checked, and writes nothing. Once the screen is back the
 * epoch has moved on, so the session is LOST until g2_restore (plan Task 14); its close works.
 * It runs last. */
static int32_t lent(void)
{
    uint32_t entry = RASTER_PALETTE[9];
    uint32_t one = entry ^ 0x00FF00u;
    Cons32G2Region r = {0, 0, 1024u, 768u, 0, 0, 0, 0};

    OK(GraphicsLend(1) == 0 ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID);
    int32_t id = TaskSpawnFn(&borrower, "g2borrow", TASK_INTERACTIVE, 0);
    for (uint32_t i = 0; i < 200u && borrowed == 0; i++) {
        TaskSleep(10);
    }
    CHECK(id > 0 && borrowed == 1);
    CHECK(g2_palette_set(0, 9u, &one, 1u) == CONS32_DEVICE_CONFLICT && RASTER_PALETTE[9] == entry);
    CHECK(g2_region_set(0, &r) == CONS32_DEVICE_CONFLICT);
    CHECK(g2_palette_set(2u, 0, &one, 1u) == CONS32_DEVICE_CONFLICT);
    CHECK(g2_glyph_read(0, (uint8_t *)&one, 4u) == CONS32_DEVICE_CONFLICT);
    give_back = 1;
    CHECK(TaskWait(id) == 0 && returned_event());
    CHECK(GraphicsLend(0) == 0);
    CHECK(g2_palette_set(0, 9u, &one, 1u) == CONS32_DEVICE_LOST && RASTER_PALETTE[9] == entry);
    return 0;
}

int32_t main(void)
{
    int32_t result = 0;

    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK) {
        result = __LINE__;
    }
    int32_t (*const tests[])(void) = {palette, present_region, glyphs, probe_copper, reads, lent};
    for (uint32_t i = 0; result == 0 && i < 6u; i++) {
        result = tests[i]();
    }
    if (result == 0 && g2_close() != CONS32_DEVICE_OK) {
        result = __LINE__;
    }
    if (result) {
        Print("LIBG2 display check %d\n", result);
        return 1;
    }
    Print("LIBG2 display checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
