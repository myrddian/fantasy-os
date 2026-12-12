/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* Raster text on Blitter v2 expand (spec/abi/libgfx-v2.md#raster-text) in a BUFFERED_1024
 * session: a whole string as one queue, opaque and transparent, an XOR string over a filled
 * background that needs two fill bands, a glyph that the clip cuts inside its byte, glyphs cut by
 * the page's left edge, and the step interface run to its end and cancelled. Glyph 200 has row 0
 * 10000001 and glyph 201 every row 11110000; every other row of 200 is clear. */
#define DOT 200u
#define BAR 201u

static void font_setup(void)
{
    for (uint32_t row = 0; row < 16; ++row) {
        CONS32_FONT_RAM[DOT * 16u + row] = row == 0 ? 0x81u : 0u;
        CONS32_FONT_RAM[BAR * 16u + row] = 0xF0u;
    }
}

static int32_t queued(void)
{
    static const uint8_t glyphs[3] = {DOT, BAR, DOT};
    OK(gfx_text(100, 100, glyphs, 3, 5, 6));
    V1(PIXEL_1024(100, 100) == 5 && PIXEL_1024(101, 100) == 6 && PIXEL_1024(107, 100) == 5);
    V1(PIXEL_1024(108, 100) == 5 && PIXEL_1024(111, 115) == 5 && PIXEL_1024(112, 115) == 6);
    V1(PIXEL_1024(116, 100) == 5 && PIXEL_1024(100, 101) == 6 && PIXEL_1024(123, 115) == 6);
    V1(PIXEL_1024(124, 100) != 5 && PIXEL_1024(100, 116) != 6);

    OK(gfx_fill(100, 120, 24, 16, 7));
    OK(gfx_text(100, 120, glyphs, 3, 9, CONS32_GFX_TRANSPARENT));
    V1(PIXEL_1024(100, 120) == 9 && PIXEL_1024(101, 120) == 7 && PIXEL_1024(108, 135) == 9);
    V1(PIXEL_1024(112, 135) == 7 && PIXEL_1024(123, 121) == 7);
    return 0;
}

/* Set pixels go through XOR twice, the background and then the foreground, as v1 drew them. */
static int32_t xor_bands(void)
{
    static uint8_t glyphs[128];
    for (uint32_t i = 0; i < 128; ++i) {
        glyphs[i] = DOT;
    }
    OK(gfx_fill(0, 220, 1024, 16, 0x33));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_text(0, 220, glyphs, 128, 0x0F, 0x50));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    V1(PIXEL_1024(0, 220) == 0x6C && PIXEL_1024(1, 220) == 0x63);
    V1(PIXEL_1024(1023, 220) == 0x6C && PIXEL_1024(1022, 220) == 0x63);
    V1(PIXEL_1024(0, 235) == 0x63 && PIXEL_1024(1023, 235) == 0x63);
    return 0;
}

/* A clip edge inside a glyph's byte is the CPU's; the page's own left edge is the Blitter's. */
static int32_t clipped(void)
{
    static const uint8_t bars[2] = {BAR, BAR};
    OK(gfx_fill(200, 160, 16, 16, 7));
    OK(gfx_clip(203, 160, 100, 16));
    OK(gfx_text(200, 160, bars, 2, 5, 6));
    OK(gfx_clip(0, 0, 1024, 768));
    V1(PIXEL_1024(202, 160) == 7 && PIXEL_1024(203, 160) == 5 && PIXEL_1024(204, 175) == 6);
    V1(PIXEL_1024(208, 175) == 5 && PIXEL_1024(215, 160) == 6);

    OK(gfx_text(-3, 180, bars, 2, 5, 6));
    V1(PIXEL_1024(0, 180) == 5 && PIXEL_1024(1, 180) == 6 && PIXEL_1024(4, 195) == 6);
    V1(PIXEL_1024(5, 180) == 5 && PIXEL_1024(8, 195) == 5 && PIXEL_1024(9, 180) == 6);
    return 0;
}

static int32_t steps(void)
{
    static const uint8_t glyphs[2] = {BAR, DOT};
    Cons32GfxProgress next;
    Cons32DeviceStatus status;
    OK(gfx_fill(300, 200, 40, 16, 7));
    CHECK(gfx_text_begin(300, 200, 2, 5, 6) == CONS32_DEVICE_PENDING);
    do {
        CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING);
        if (next.wait == CONS32_GFX_WAIT_FRAME) {
            WaitFrame(); /* the V2 driver's batch waits for the earlier frame to start */
        }
        status = gfx_step(glyphs + next.offset, next.length, 0);
    } while (status == CONS32_DEVICE_PENDING);
    CHECK(status == CONS32_DEVICE_OK);
    V1(PIXEL_1024(300, 200) == 5 && PIXEL_1024(304, 215) == 6 && PIXEL_1024(308, 200) == 5);
    V1(PIXEL_1024(315, 200) == 5 && PIXEL_1024(309, 200) == 6);

    CHECK(gfx_text_begin(320, 200, 2, 5, 6) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(glyphs, 1, 0) == CONS32_DEVICE_PENDING);
    /* The V1 driver has drawn the first glyph and waits for its expand. The V2 driver records a
     * string with its last glyph, so its cancel ends the operation at once with nothing drawn. */
    status = gfx_cancel();
    CHECK(status == (probe_v1() ? CONS32_DEVICE_PENDING : CONS32_DEVICE_OK));
    while (status == CONS32_DEVICE_PENDING) {
        status = gfx_step(0, 0, 0);
    }
    CHECK(status == CONS32_DEVICE_OK);
    V1(PIXEL_1024(320, 200) == 5 && PIXEL_1024(324, 200) == 6 && PIXEL_1024(328, 200) == 7);
    return 0;
}

int32_t probe_text(void)
{
    if (!probe_selected("text")) {
        return 0;
    }
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    font_setup();
    OK(gfx_font_reload());
    int32_t result = queued();
    if (result == 0) {
        result = xor_bands();
    }
    if (result == 0) {
        result = clipped();
    }
    if (result == 0) {
        result = steps();
    }
    if (result == 0) {
        OK(gfx_close());
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
