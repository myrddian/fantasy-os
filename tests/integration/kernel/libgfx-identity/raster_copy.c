/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "identity.h"

/* identity_raster_copy (Graphics V2 Stage 7, Task 5), three checkpoints: a 37 x 5 rectangle at
 * an odd x with rows that start on odd bytes, in a buffered 1024 session; the whole page of a
 * buffered 640 session, from rows that lie as the page does; and, in a direct 640 session, copies
 * across the edges of a session clip, which gfx_raster_copy does not apply on either device, as
 * it applies no logic mode. The sources cover each way the V2 driver stages rows: packed, a row
 * at a time, and as one range. */

#define PAGE_640 (640u * 480u)

static uint8_t image[PAGE_640 + 8u];

static void paint(uint32_t seed)
{
    for (uint32_t i = 0; i < sizeof(image); i++) {
        image[i] = (uint8_t)(seed + i + (i >> 8) * 3u);
    }
}

static int32_t small(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    OK(identity_palette());
    paint(7);
    OK(gfx_fill(0, 0, 1024, 768, 1));
    OK(gfx_raster_copy(101, 50, image + 3, 41, 37, 5));
    OK(gfx_raster_copy(987, 763, image + 1, 64, 37, 5));
    OK(gfx_raster_copy(0, 0, image, 1, 1, 1));
    OK(gfx_raster_copy(200, 100, image + 5, 640, 300, 200));
    OK(gfx_raster_copy(520, 100, image + 2, 308, 300, 200));
    OK(gfx_raster_copy(0, 400, image, 1024, 1024, 300));
    OK(gfx_raster_copy(30, 30, image, 64, 0, 9));
    IS(gfx_raster_copy(1000, 0, image, 64, 37, 5), CONS32_DEVICE_INVALID);
    OK(identity_show(1));
    OK(gfx_close());
    return 0;
}

static int32_t page(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    paint(91);
    OK(gfx_raster_copy(0, 0, image, 640, 640, 480));
    OK(gfx_fill(10, 10, 20, 20, 0xEE));
    OK(identity_show(2));
    OK(gfx_close());
    return 0;
}

static int32_t clipped(void)
{
    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    paint(33);
    OK(gfx_fill(0, 0, 640, 480, 2));
    OK(gfx_clip(100, 100, 200, 150));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_raster_copy(50, 60, image + 4, 400, 300, 120));
    OK(gfx_raster_copy(250, 200, image + 7, 123, 100, 100));
    OK(gfx_fill(0, 0, 640, 480, 0x0F));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_clip(0, 0, 640, 480));
    OK(identity_show(3));
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {small, page, clipped};

    return identity_run("raster copy", tests, sizeof(tests) / sizeof(tests[0]));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
