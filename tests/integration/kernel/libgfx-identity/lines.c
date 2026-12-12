/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "identity.h"

/* identity_lines and logic_identity_cpu_paths (Graphics V2 Stage 7, Task 5), eight checkpoints.
 * 1 to 4, in a buffered 1024 session, where the V1 Blitter draws a line under a whole-page clip
 * and the CPU steps it under any other: the eight octants, lines that the session clip cuts, a
 * line of one pixel, and a line whose start lies more than 32,767 columns left of the clip,
 * which the V2 driver cannot give the device as a LINE and steps itself. 5 to 8, in a direct 640
 * session, where V1 draws everything on the CPU: pixels, short rows, fills, outlines, lines and
 * copies in each logic mode, which the V2 driver sends through the Blitter's logic stage. */

static const int32_t octants[8][2] = {
    {90, 35}, {35, 90}, {-35, 90}, {-90, 35}, {-90, -35}, {-35, -90}, {35, -90}, {90, -35},
};

/* Each octant from the centre and back toward it, with both end points drawn once. */
static int32_t fan(int32_t x, int32_t y, uint32_t color)
{
    for (uint32_t i = 0; i < 8u; i++) {
        OK(gfx_line(x, y, x + octants[i][0], y + octants[i][1], color + i));
        OK(gfx_line(x + 2 * octants[i][0], y + 2 * octants[i][1], x + octants[i][0] + 3,
                    y + octants[i][1] + 3, color + 8u + i));
    }
    OK(gfx_line(x - 200, y, x + 200, y, color + 16u));
    OK(gfx_line(x, y + 200, x, y - 200, color + 17u));
    OK(gfx_line(x - 150, y - 150, x + 150, y + 150, color + 18u));
    return 0;
}

static int32_t lines(void)
{
    OK(gfx_fill(0, 0, 1024, 768, 1));
    OK(fan(300, 300, 0x20));
    OK(gfx_line(-100, 700, 1100, 650, 0x40));
    OK(gfx_line(500, -60, 520, 900, 0x41));
    OK(identity_show(1));

    OK(gfx_fill(0, 0, 1024, 768, 2));
    OK(gfx_clip(250, 220, 130, 110));
    OK(fan(300, 300, 0x50));
    OK(gfx_clip(600, 100, 300, 200));
    OK(gfx_line(-32768, -32768, 32767, 32767, 0x60));
    OK(gfx_line(590, 310, 910, 90, 0x61));
    OK(gfx_line(700, 50, 700, 400, 0x62));
    OK(gfx_clip(0, 0, 1024, 768));
    OK(identity_show(2));

    OK(gfx_fill(0, 0, 1024, 768, 3));
    OK(gfx_line(77, 99, 77, 99, 0x70));
    OK(gfx_line(1023, 767, 1023, 767, 0x71));
    OK(gfx_line(-1, 5, -1, 5, 0x72));
    OK(gfx_clip(10, 10, 1, 1));
    OK(gfx_line(0, 0, 20, 20, 0x73));
    OK(gfx_clip(0, 0, 1024, 768));
    return identity_show(3);
}

/* Checkpoint 4. With the clip's left edge at 300, column -32,768 is 33,068 to its left, outside
 * the signed 16-bit range of a window-relative point. Both end point orders, a steep line and
 * XOR, in which a pixel drawn twice would show. The coordinate limit itself is unchanged. */
static int32_t stepped(void)
{
    OK(gfx_fill(0, 0, 1024, 768, 4));
    OK(gfx_clip(300, 200, 500, 400));
    OK(gfx_line(-32768, 10, 32767, 700, 0x80));
    OK(gfx_line(32767, 250, -32768, 690, 0x81));
    OK(gfx_line(-32768, -32768, 700, 500, 0x82));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_line(-32768, 480, 32767, 300, 0x0F));
    OK(gfx_line(-32768, -3000, 1500, 2000, 0x33));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_clip(0, 0, 1024, 768));
    IS(gfx_line(-40000, 10, 40000, 700, 1), CONS32_DEVICE_INVALID);
    return identity_show(4);
}

static int32_t buffered(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    OK(identity_palette());
    OK(lines());
    OK(stepped());
    OK(gfx_close());
    return 0;
}

/* logic_identity_cpu_paths: one checkpoint a logic mode, over a page of bars. */
static int32_t cpu_paths(void)
{
    static const uint32_t modes[4] = {CONS32_GFX_REPLACE, CONS32_GFX_XOR, CONS32_GFX_AND,
                                      CONS32_GFX_OR};
    Cons32GfxBlit copy = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 30, 40, 50, 55, 120, 60, 0};

    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    for (uint32_t i = 0; i < 4u; i++) {
        for (int32_t bar = 0; bar < 16; bar++) {
            OK(gfx_fill(40 * bar, 0, 40, 480, 0x11u * (uint32_t)bar));
        }
        OK(gfx_blit_mode(modes[i]));
        OK(gfx_pixel(5, 5, 0x5A));
        OK(gfx_pixel(639, 479, 0xA5));
        OK(gfx_hline(3, 20, 7, 0x0F));
        OK(gfx_hline(1, 22, 3, 0xF0));
        OK(gfx_vline(9, 24, 5, 0x3C));
        OK(gfx_fill(200, 100, 37, 3, 0xC3));
        OK(gfx_fill(250, 100, 200, 90, 0x66));
        OK(gfx_rect(300, 250, 90, 40, 0x99));
        OK(gfx_line(10, 300, 600, 470, 0x77));
        OK(gfx_line(600, 300, 10, 310, 0x18));
        OK(gfx_blit(&copy));
        copy.key = 0x11;
        OK(gfx_blit_key(&copy));
        copy.key = 0;
        OK(gfx_blit_mode(CONS32_GFX_REPLACE));
        OK(identity_show(5u + i));
    }
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {buffered, cpu_paths};

    return identity_run("lines", tests, sizeof(tests) / sizeof(tests[0]));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
