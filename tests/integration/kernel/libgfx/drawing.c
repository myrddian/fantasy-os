/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

static int32_t outlines(void)
{
    OK(gfx_fill(0, 0, 16, 16, 0));
    OK(gfx_clip(1, 1, 10, 10));
    OK(gfx_rect(0, 0, 4, 4, 43));
    V1(PIXEL_640(1, 1) == 0 && PIXEL_640(0, 1) == 0 &&
       PIXEL_640(3, 1) == 43 && PIXEL_640(1, 3) == 43);
    OK(gfx_rect(6, 4, 1, 4, 12));
    V1(PIXEL_640(6, 4) == 12 && PIXEL_640(6, 7) == 12);
    OK(gfx_rect(5, 9, 3, 1, 10));
    V1(PIXEL_640(5, 9) == 10 && PIXEL_640(7, 9) == 10);
    OK(gfx_hline(-1, 2, 3, 11));
    OK(gfx_vline(2, -1, 3, 25));
    V1(PIXEL_640(1, 2) == 11 && PIXEL_640(2, 1) == 25 && PIXEL_640(2, 0) == 0);
    return 0;
}

static int32_t line_octants(void)
{
    static const int32_t ends[8][2] = {
        {5, 2}, {2, 5}, {-2, 5}, {-5, 2}, {-5, -2}, {-2, -5}, {2, -5}, {5, -2}
    };
    static const int32_t middle[8][2] = {
        {3, 1}, {1, 3}, {-1, 3}, {-3, 1}, {-3, -1}, {-1, -3}, {1, -3}, {3, -1}
    };
    OK(gfx_clip(0, 0, 640, 480));
    for (uint32_t i = 0; i < 8; ++i) {
        int32_t x = 20 + 14 * (int32_t)i;
        OK(gfx_line(x + ends[i][0], 30 + ends[i][1], x, 30, 41 + i));
        V1(PIXEL_640(x + middle[i][0], 30 + middle[i][1]) == 41u + i &&
           PIXEL_640(x + ends[i][0], 30 + ends[i][1]) == 41u + i);
    }
    OK(gfx_line(-3, 3, 35, 3, 49));
    V1(PIXEL_640(0, 3) == 49 && PIXEL_640(35, 3) == 49 && PIXEL_640(36, 3) != 49);
    for (uint32_t x = 0; x < 36 && probe_v1(); ++x) {
        CHECK(PIXEL_640(x, 3) == 49);
    }
    CHECK(gfx_line(-32769, 0, 0, 0, 1) == CONS32_DEVICE_INVALID);
    CHECK(gfx_fill(32767, 32767, 1024, 768, 1) == CONS32_DEVICE_OK);
    return 0;
}

static int32_t overlap(void)
{
    uint32_t y = 60;
    int32_t v1 = probe_v1();
    for (uint32_t x = 0; x < 80 && v1; ++x) {
        PIXEL_640(x, y) = (uint8_t)x;
    }
    Cons32GfxBlit copy = {0, 0, 0, 60, 5, 60, 72, 1, 0};
    OK(gfx_blit(&copy));
    for (uint32_t x = 0; x < 72 && v1; ++x) {
        CHECK(PIXEL_640(x + 5, y) == x);
    }

    copy.source_x = 5;
    copy.destination_x = 0;
    copy.key = 35;
    OK(gfx_blit_key(&copy));
    for (uint32_t x = 0; x < 72 && v1; ++x) {
        CHECK(PIXEL_640(x, y) == (x == 35 ? 30 : x));
    }
    return 0;
}

/* A direct session's CPU paths apply the logic mode (ruling B-R18): XOR fills, copies, keyed
 * copies, lines and outlines change the pixels once and restore them when drawn again. The
 * pixels are read and written under the V1 driver alone (Stage 7 ruling L5): under the V2 driver
 * the calls run, and the identity programs compare what they draw. */
static int32_t direct_logic(void)
{
    Cons32GfxBlit copy = {0, 0, 0, 100, 20, 110, 8, 1, 0};
    int32_t v1 = probe_v1();
    OK(gfx_fill(0, 100, 40, 20, 0x30));
    if (v1) {
        PIXEL_640(3, 100) = 0x0C;
    }
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    for (uint32_t pass = 0; pass < 2u; ++pass) {
        OK(gfx_fill(4, 104, 9, 3, 0x0F));
        OK(gfx_blit(&copy));
        copy.key = 0x30;
        OK(gfx_blit_key(&copy));
        copy.key = 0;
        OK(gfx_line(0, 115, 20, 119, 0x03));
        OK(gfx_rect(25, 101, 10, 8, 0xC0));
        if (pass == 0 && v1) {
            CHECK(PIXEL_640(4, 104) == 0x3F && PIXEL_640(12, 106) == 0x3F);
            CHECK(PIXEL_640(13, 106) == 0x30);
            /* The copy XORs 0x30 to 0; the keyed copy then XORs back only the unkeyed 0x0C. */
            CHECK(PIXEL_640(20, 110) == 0 && PIXEL_640(23, 110) == 0x30);
            CHECK(PIXEL_640(0, 115) == 0x33 && PIXEL_640(20, 119) == 0x33);
            CHECK(PIXEL_640(25, 101) == 0xF0 && PIXEL_640(34, 108) == 0xF0);
            CHECK(PIXEL_640(30, 104) == 0x30);
        }
    }
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    for (uint32_t y = 100; y < 120 && v1; ++y) {
        for (uint32_t x = 0; x < 40; ++x) {
            CHECK(PIXEL_640(x, y) == (x == 3 && y == 100 ? 0x0C : 0x30));
        }
    }
    return 0;
}

static int32_t palette_and_outlines(void)
{
    uint32_t rgb;
    OK(gfx_palette_get(92, &rgb));
    uint32_t prior = rgb;
    OK(gfx_palette_set(92, 0x012345u));
    OK(gfx_palette_get(92, &rgb));
    CHECK(rgb == 0x012345u);
    CHECK(gfx_palette_set(92, 0x1000000u) == CONS32_DEVICE_INVALID);
    OK(gfx_palette_get(92, &rgb));
    CHECK(rgb == 0x012345u);
    OK(gfx_palette_set(92, prior));
    return outlines();
}

/* The palette and the outlines are "fills", the lines "lines", and the copies, which also write
 * the raster from the CPU, "blits". */
int32_t probe_drawing(void)
{
    int32_t fills = probe_selected("fills"), lines = probe_selected("lines");
    int32_t blits = probe_selected("blits");

    if (!fills && !lines && !blits) {
        return 0;
    }
    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    int32_t result = fills ? palette_and_outlines() : 0;
    if (result == 0 && lines) {
        result = line_octants();
    }
    if (result == 0 && blits) {
        result = overlap();
    }
    if (result == 0 && blits) {
        result = direct_logic();
    }
    if (result) {
        return result;
    }
    OK(gfx_close());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
