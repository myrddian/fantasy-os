/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* Bitmaps share scratch after raster text's first 12 KiB: 244 rows of 1024 bytes. */
static int32_t reserve(void)
{
    uint32_t large, small = 100;
    OK(gfx_bitmap_alloc(1024, 244, &large));
    CHECK(gfx_bitmap_alloc(1, 1, &small) == CONS32_DEVICE_NO_SPACE);
    CHECK(small == 100);
    OK(gfx_bitmap_free(large));
    CHECK(gfx_bitmap_free(large) == CONS32_DEVICE_INVALID);
    OK(gfx_bitmap_alloc(1, 1, &small));
    CHECK(small != large && small <= 0x1fffffffu);
    OK(gfx_bitmap_free(small));
    return 0;
}

static int32_t paired_blit(void)
{
    uint32_t bitmap;
    static const uint8_t bytes[12] = {1, 2, 3, 4, 5, 0, 0, 6, 7, 8, 9, 10};
    OK(gfx_bitmap_alloc(5, 2, &bitmap));
    CHECK(gfx_bitmap_upload(bitmap, (const uint8_t *)CONS32_BLIT_SCRATCH, 12, 7) ==
          CONS32_DEVICE_INVALID);
    CHECK(gfx_bitmap_upload_begin(bitmap, 11, 7) == CONS32_DEVICE_INVALID);
    CHECK(gfx_bitmap_upload_begin(bitmap, 12, 7) == CONS32_DEVICE_PENDING);
    Cons32GfxProgress next;
    CHECK(gfx_progress((Cons32GfxProgress *)(*CONS32_RAM_SIZE - 4u)) == CONS32_DEVICE_INVALID);
    CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING && next.offset == 0 && next.length == 5);
    CHECK(gfx_step(bytes, 4, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_step(bytes, 5, 0) == CONS32_DEVICE_PENDING);
    CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING && next.offset == 7 && next.length == 5);
    OK(gfx_step(bytes + 7, 5, 0));

    OK(gfx_fill(0, 0, 12, 8, 15));
    Cons32GfxBlit copy = {bitmap, 0, 0, 0, -2, 2, 5, 2, 4};
    OK(gfx_blit_key(&copy));
    CHECK(PIXEL_1024(0, 2) == 3 && PIXEL_1024(1, 2) == 15 && PIXEL_1024(2, 2) == 5);
    CHECK(PIXEL_1024(0, 3) == 8 && PIXEL_1024(1, 3) == 9 && PIXEL_1024(2, 3) == 10);

    copy.source = CONS32_GFX_RASTER;
    copy.destination = bitmap;
    copy.destination_x = 0;
    copy.destination_y = 0;
    copy.source_y = 2;
    copy.width = 3;
    OK(gfx_blit(&copy));
    copy.source = bitmap;
    copy.destination = CONS32_GFX_RASTER;
    copy.source_y = 0;
    copy.destination_x = 4;
    copy.destination_y = 2;
    OK(gfx_blit(&copy));
    CHECK(PIXEL_1024(4, 2) == 3 && PIXEL_1024(5, 2) == 15 && PIXEL_1024(6, 2) == 5);
    OK(gfx_bitmap_free(bitmap));
    CHECK(gfx_blit(&copy) == CONS32_DEVICE_INVALID);
    return 0;
}

/* The font rows are copied on a glyph's first use, so a change shows only after a reload. */
static int32_t font_cache(void)
{
    static const uint8_t glyph[1] = {200};
    for (uint32_t row = 0; row < 16; ++row) {
        CONS32_FONT_RAM[200 * 16u + row] = 0;
    }
    CONS32_FONT_RAM[200 * 16u] = 0x81u;
    OK(gfx_fill(30, 30, 40, 18, 19));
    OK(gfx_text(30, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    CHECK(PIXEL_1024(30, 30) == 0 && PIXEL_1024(31, 30) == 19 &&
          PIXEL_1024(37, 30) == 0 && PIXEL_1024(30, 31) == 19);
    OK(gfx_text(40, 30, glyph, 1, 33, 18));
    CHECK(PIXEL_1024(40, 30) == 33 && PIXEL_1024(41, 30) == 18 &&
          PIXEL_1024(47, 30) == 33 && PIXEL_1024(40, 31) == 18);
    CONS32_FONT_RAM[200 * 16u] = 0x40;
    OK(gfx_text(50, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    CHECK(PIXEL_1024(50, 30) == 0 && PIXEL_1024(51, 30) == 19);
    OK(gfx_text(50, 30, glyph, 1, 94, 19)); /* a new colour still draws the copied rows */
    CHECK(PIXEL_1024(50, 30) == 94 && PIXEL_1024(51, 30) == 19 && PIXEL_1024(57, 30) == 94);
    OK(gfx_font_reload());
    OK(gfx_text(60, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    CHECK(PIXEL_1024(60, 30) == 19 && PIXEL_1024(61, 30) == 0);
    return 0;
}

int32_t probe_transfers(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    int32_t result = reserve();
    if (result) {
        return result;
    }
    result = paired_blit();
    if (result) {
        return result;
    }
    result = font_cache();
    if (result) {
        return result;
    }
    OK(gfx_close());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
