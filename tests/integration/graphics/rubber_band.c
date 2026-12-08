/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "glyphs.h"

/* XOR rubber-banding (spec/abi/libgfx-v1.md#blitter-v2, ruling B-R18): the logic mode applies on
 * every path, so a line and an outline rectangle drawn twice in XOR leave the raster as it was.
 * With the clip narrowed to a pane the CPU draws the line; with the whole page the Blitter does.
 * The outline rectangle is the CPU's on both. */
#define AREA_X 584
#define AREA_Y 192
#define AREA_W 104
#define AREA_H 64
#define PANE_X 600
#define PANE_Y 200
#define PANE_W 64
#define PANE_H 48
#define LINE_COLOR 0x0Fu
#define RECT_COLOR 0xF0u
/* 51 pixels, all on the page, in a logic mode: 32 + U + 4P with U = 0 (peripherals v11). */
#define LINE_EDGES (32u + 4u * 51u)

static uint32_t background(int32_t y)
{
    return 0x40u + (uint32_t)(y - AREA_Y);
}

static uint32_t area_sum(void)
{
    uint32_t sum = 0;
    for (int32_t y = AREA_Y; y < AREA_Y + AREA_H; ++y) {
        for (int32_t x = AREA_X; x < AREA_X + AREA_W; ++x) {
            sum = sum * 31u + PIXEL_1024(x, y);
        }
    }
    return sum;
}

static int32_t paint_area(void)
{
    for (int32_t y = AREA_Y; y < AREA_Y + AREA_H; ++y) {
        OK(gfx_fill(AREA_X, y, AREA_W, 1, background(y)));
    }
    return 0;
}

/* After one pass: what both paths draw inside the pane, and outside it only without the clip. */
static int32_t first_pass(bool clipped)
{
    uint32_t outside_line = clipped ? 0u : LINE_COLOR;
    uint32_t outside_rect = clipped ? 0u : RECT_COLOR;
    CHECK(PIXEL_1024(640, 230) == (background(230) ^ LINE_COLOR));
    CHECK(PIXEL_1024(590, 205) == (background(205) ^ outside_line));
    CHECK(PIXEL_1024(620, 210) == (background(210) ^ RECT_COLOR));
    CHECK(PIXEL_1024(650, 217) == (background(217) ^ RECT_COLOR));
    CHECK(PIXEL_1024(679, 210) == (background(210) ^ outside_rect));
    CHECK(PIXEL_1024(630, 198) == (background(198) ^ outside_rect));
    CHECK(PIXEL_1024(650, 210) == background(210));
    return 0;
}

static int32_t band_twice(bool clipped)
{
    int32_t result = paint_area();
    if (result != 0) {
        return result;
    }
    uint32_t before = area_sum();
    if (clipped) {
        OK(gfx_clip(PANE_X, PANE_Y, PANE_W, PANE_H));
    }
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    for (uint32_t pass = 0; pass < 2u && result == 0; ++pass) {
        uint32_t edges = *CONS32_BLIT_EDGES;
        OK(gfx_line(590, 205, 640, 230, LINE_COLOR));
        CHECK(*CONS32_BLIT_EDGES == (clipped ? edges : LINE_EDGES));
        OK(gfx_rect(620, 198, 60, 20, RECT_COLOR));
        if (pass == 0) {
            result = first_pass(clipped);
        }
    }
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_clip(0, 0, 1024, 768));
    if (result != 0) {
        return result;
    }
    CHECK(area_sum() == before);
    return 0;
}

int32_t rubber_band_checks(void)
{
    int32_t result = band_twice(true);
    return result == 0 ? band_twice(false) : result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
