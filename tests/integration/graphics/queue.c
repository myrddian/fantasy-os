/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "glyphs.h"

/* LIBGFX Blitter v2 (spec/abi/libgfx-v1.md#blitter-v2) in an open BUFFERED_1024 session: logic
 * modes, expand, hardware lines, raster regions, and a queue of 50 icon blits and 20 lines started
 * at the vertical blank and waited for with BlitWait. Samples of the queued pixels go to glyph map
 * row 10, so libgfx_glyphs.sh reads them back through MCP glyph_read. */
#define BAND_EDGES 32768u
#define ICONS 50u
#define LINES 20u

static uint8_t icon_pixels[16 * 16];
static const uint8_t mask[16][2] = {
    {0xA5, 0x3C}, {0xA4, 0x3D}, {0xA7, 0x3E}, {0xA6, 0x3F}, {0xA1, 0x40}, {0xA0, 0x41},
    {0xA3, 0x42}, {0xA2, 0x43}, {0xAD, 0x44}, {0xAC, 0x45}, {0xAF, 0x46}, {0xAE, 0x47},
    {0xA9, 0x48}, {0xA8, 0x49}, {0xAB, 0x4A}, {0xAA, 0x4B},
};

static uint32_t mask_bit(uint32_t u, uint32_t v)
{
    return ((uint32_t)mask[v][u >> 3] >> (7u - (u & 7u))) & 1u;
}

/* Pixels (x, y) to (x + 15, y + 15) hold the expand of the mask from column `first`. */
static bool expanded(int32_t x, int32_t y, uint32_t first, uint32_t fg, uint32_t bg)
{
    for (uint32_t v = 0; v < 16u; ++v) {
        for (uint32_t u = first; u < 16u; ++u) {
            uint32_t want = mask_bit(u, v) ? fg : bg;
            if (PIXEL_1024(x + (int32_t)u, y + (int32_t)v) != want) {
                return false;
            }
        }
    }
    return true;
}

static int32_t logic_modes(void)
{
    INVALID(gfx_blit_mode(4));
    OK(gfx_fill(800, 600, 64, 64, 0x33));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_fill(800, 600, 64, 64, 0x0F));
    CHECK(PIXEL_1024(800, 600) == 0x3C && PIXEL_1024(863, 663) == 0x3C);
    OK(gfx_fill(800, 600, 4, 1, 0xFF)); /* small, but still the Blitter's in a logic mode */
    CHECK(PIXEL_1024(803, 600) == 0xC3 && PIXEL_1024(804, 600) == 0x3C);
    OK(gfx_fill(800, 600, 4, 1, 0xFF));
    OK(gfx_fill(0, 0, 1024, 768, 0x55));
    CHECK(*CONS32_BLIT_EDGES <= BAND_EDGES && PIXEL_1024(801, 601) == 0x69);
    OK(gfx_fill(0, 0, 1024, 768, 0x55));
    OK(gfx_fill(800, 600, 64, 64, 0x0F));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    CHECK(PIXEL_1024(800, 600) == 0x33 && PIXEL_1024(863, 663) == 0x33);
    return 0;
}

static int32_t expand(uint32_t bits)
{
    OK(gfx_fill(560, 100, 400, 300, 77));
    INVALID(gfx_expand(600, 100, CONS32_GFX_RASTER, 16, 16, 30, 31));
    INVALID(gfx_expand(600, 100, bits, 17, 16, 30, 31));
    INVALID(gfx_expand(600, 100, bits, 16, 16, 30, 257));
    OK(gfx_expand(600, 100, bits, 16, 16, 30, 31));
    CHECK(*CONS32_BLIT_EDGES == 448u && expanded(600, 100, 0, 30, 31));
    OK(gfx_expand(600, 120, bits, 16, 16, 30, CONS32_GFX_TRANSPARENT));
    CHECK(expanded(600, 120, 0, 30, 77));

    /* A clip three columns in needs a source shift, so the CPU draws it. */
    OK(gfx_clip(603, 140, 100, 100));
    OK(gfx_expand(600, 140, bits, 16, 16, 40, 41));
    OK(gfx_clip(0, 0, 1024, 768));
    CHECK(expanded(600, 140, 3, 40, 41) && PIXEL_1024(602, 140) == 77);
    /* The page's own left edge shifts the source in the Blitter. */
    OK(gfx_expand(-3, 300, bits, 16, 16, 50, 51));
    CHECK(expanded(-3, 300, 3, 50, 51));

    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_expand(600, 160, bits, 16, 16, 0x0F, 0xF0));
    OK(gfx_expand(600, 160, bits, 16, 16, 0x0F, 0xF0));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    CHECK(PIXEL_1024(600, 160) == 77 && PIXEL_1024(615, 175) == 77);
    return 0;
}

/* (x, 1) to (x + 4, 0) ties at x + 2, which the v11 rule rounds toward +y on both paths. */
static int32_t lines(void)
{
    OK(gfx_fill(700, 500, 40, 20, 0));
    OK(gfx_line(700, 501, 704, 500, 9));
    CHECK(*CONS32_BLIT_EDGES == 42u);
    CHECK(PIXEL_1024(702, 501) == 9 && PIXEL_1024(702, 500) == 0 && PIXEL_1024(704, 500) == 9);
    OK(gfx_clip(0, 0, 1000, 768));
    OK(gfx_line(704, 510, 700, 511, 10));
    OK(gfx_clip(0, 0, 1024, 768));
    CHECK(PIXEL_1024(702, 511) == 10 && PIXEL_1024(702, 510) == 0 && PIXEL_1024(700, 511) == 10);
    return 0;
}

static int32_t regions(void)
{
    Cons32GfxRegion pane = {100, 100, 200, 300, 100, 100, 0, 10};

    INVALID(gfx_region_set(16, &pane));
    pane.scroll_y = 0x10000u;
    INVALID(gfx_region_set(1, &pane));
    pane.scroll_y = 10;
    OK(gfx_region_set(1, &pane));
    CHECK(*CONS32_REGION(1, 0) == CONS32_PACK_XY(100, 100) &&
          *CONS32_REGION(1, 1) == CONS32_PACK_XY(200, 300) &&
          *CONS32_REGION(1, 3) == CONS32_PACK_XY(0, 10));
    pane.w = 0;
    OK(gfx_region_set(1, &pane));
    CHECK(*CONS32_REGION(1, 1) == CONS32_PACK_XY(0, 300));
    CHECK(*CONS32_REGION(0, 1) == CONS32_PACK_XY(1024, 768));
    return 0;
}

static int32_t queue_limits(void)
{
    Cons32GfxBlit fill = {0, CONS32_GFX_RASTER, 0, 0, 0, 700, 1, 1, 5};

    INVALID(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    INVALID(gfx_queue_submit(0));
    OK(gfx_queue_begin());
    INVALID(gfx_queue_add(&fill, 6));
    INVALID(gfx_queue_submit(2));
    for (uint32_t i = 0; i < CONS32_GFX_QUEUE_LIMIT; ++i) {
        fill.destination_x = (int32_t)i;
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    CHECK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL) == CONS32_DEVICE_NO_SPACE);
    OK(gfx_queue_submit(0));
    CHECK(BlitWait() == 0);
    CHECK(*CONS32_BLIT_QUEUE_STATUS == CONS32_GFX_QUEUE_LIMIT << 16);
    CHECK(PIXEL_1024(0, 700) == 5 && PIXEL_1024(255, 700) == 5);
    return 0;
}

/* An XOR queue leaves BLIT_MODE at XOR, and gfx_buffered_bands must still fill in the
 * session's replace mode, as gfx_fill does. */
static int32_t bands_after_xor_queue(void)
{
    Cons32GfxBlit fill = {0, CONS32_GFX_RASTER, 0, 0, 900, 700, 32, 4, 0x0F};
    Cons32GfxBand band = {900 << 8, 932 << 8, 0, 0, 704, 4, 0x21};

    OK(gfx_fill(900, 700, 32, 8, 0x30));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_queue_begin());
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    OK(gfx_queue_submit(0));
    CHECK(BlitWait() == 0 && *CONS32_BLIT_MODE == CONS32_GFX_XOR);
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_buffered_bands(&band, 1));
    OK(gfx_fill(940, 704, 32, 4, 0x21));
    CHECK(PIXEL_1024(900, 700) == 0x3F && PIXEL_1024(931, 703) == 0x3F);
    CHECK(PIXEL_1024(900, 704) == PIXEL_1024(940, 704) && PIXEL_1024(931, 707) == 0x21);
    return 0;
}

static Cons32GfxBlit icon_at(uint32_t icon, uint32_t i)
{
    Cons32GfxBlit blit = {icon, CONS32_GFX_RASTER, 0, 0, 0, 0, 16, 16, 0};
    blit.destination_x = 40 + 20 * (int32_t)(i % 10u);
    blit.destination_y = 420 + 20 * (int32_t)(i / 10u);
    return blit;
}

/* Line j runs from (300, 420 + 3j) to (500, 440 + 3j): at x = 310 it is one row down. */
static int32_t queued_frame(uint32_t icon)
{
    OK(gfx_fill(0, 400, 1024, 200, 0));
    OK(gfx_queue_begin());
    for (uint32_t i = 0; i < ICONS; ++i) {
        Cons32GfxBlit blit = icon_at(icon, i);
        OK(gfx_queue_add(&blit, CONS32_GFX_QUEUE_COPY));
    }
    for (uint32_t j = 0; j < LINES; ++j) {
        Cons32GfxBlit line = {0, CONS32_GFX_RASTER, 500, 440 + 3 * (int32_t)j, 300,
                              420 + 3 * (int32_t)j, 0, 0, 200 + j};
        OK(gfx_queue_add(&line, CONS32_GFX_QUEUE_LINE));
    }
    uint32_t frame = *CONS32_VIDEO_FRAME;
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    CHECK((*CONS32_BLIT_QUEUE_STATUS & 2u) != 0 || *CONS32_VIDEO_FRAME != frame);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0 || *CONS32_VIDEO_FRAME != frame);
    CHECK(BlitWait() == 0);
    CHECK(*CONS32_VIDEO_FRAME != frame);
    CHECK(*CONS32_BLIT_QUEUE_STATUS == (ICONS + LINES) << 16);
    for (uint32_t i = 0; i < ICONS; ++i) {
        Cons32GfxBlit blit = icon_at(icon, i);
        CHECK(PIXEL_1024(blit.destination_x, blit.destination_y) == icon_pixels[0] &&
              PIXEL_1024(blit.destination_x + 15, blit.destination_y + 15) == icon_pixels[255]);
    }
    for (uint32_t j = 0; j < LINES; ++j) {
        int32_t y = 420 + 3 * (int32_t)j;
        CHECK(PIXEL_1024(300, y) == 200 + j && PIXEL_1024(500, y + 20) == 200 + j &&
              PIXEL_1024(310, y + 1) == 200 + j && PIXEL_1024(310, y) == 0);
    }
    return 0;
}

/* Glyph map row 10 holds, as glyph indices, icon 0's first pixel, icon 49's last, line 0's start,
 * line 19's end, line 7's pixel at x = 310 and the gap above it. */
static int32_t publish_samples(void)
{
    static const int32_t at[6][2] = {
        {40, 420}, {235, 515}, {300, 420}, {500, 497}, {310, 442}, {310, 441},
    };
    uint32_t cells[6];
    for (uint32_t i = 0; i < 6u; ++i) {
        cells[i] = gfx_glyph_cell(PIXEL_1024(at[i][0], at[i][1]), 15, 1, 0);
    }
    OK(gfx_glyph_cells(0, 10, cells, 6));
    return 0;
}

int32_t queue_checks(void)
{
    uint32_t icon, bits;

    for (uint32_t i = 0; i < 256u; ++i) {
        icon_pixels[i] = (uint8_t)(100u + (i & 15u) + (i >> 4));
    }
    OK(gfx_bitmap_alloc(16, 16, &icon));
    OK(gfx_bitmap_upload(icon, icon_pixels, 256, 16));
    OK(gfx_bitmap_alloc(2, 16, &bits));
    OK(gfx_bitmap_upload(bits, &mask[0][0], 32, 2));

    int32_t result = logic_modes();
    if (result == 0) {
        result = expand(bits);
    }
    if (result == 0) {
        result = lines();
    }
    if (result == 0) {
        result = regions();
    }
    if (result == 0) {
        result = queue_limits();
    }
    if (result == 0) {
        result = bands_after_xor_queue();
    }
    if (result == 0) {
        result = queued_frame(icon);
    }
    return result == 0 ? publish_samples() : result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
