/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "identity.h"

/* identity_blits (Graphics V2 Stage 7, Task 5), ten checkpoints in a buffered 1024 session:
 * bitmap to raster with a source that the bitmap's edge clips and an upload between two blits,
 * raster to bitmap, raster to raster with a forward and a backward overlap, a keyed blit, a blit
 * and a fill in each of the four logic modes, and expands that the clip cuts on the left. The V1
 * Blitter draws all of it; the V2 driver records transfers. */

#define TILE 24u /* the test bitmap's side */

static uint8_t pixels[TILE * TILE];
static uint32_t tile; /* TILE x TILE, a diagonal pattern */

static void pattern(uint32_t seed)
{
    for (uint32_t i = 0; i < TILE * TILE; i++) {
        pixels[i] = (uint8_t)(seed + (i % TILE) * 5u + (i / TILE) * 9u);
    }
}

static int32_t backdrop(uint32_t color)
{
    OK(gfx_fill(0, 0, 1024, 768, color));
    for (int32_t i = 0; i < 12; i++) {
        OK(gfx_fill(40 + 70 * i, 300, 50, 200, 0x10u + 9u * (uint32_t)i));
    }
    return 0;
}

/* Checkpoint 1. The upload between the second and the third blit must not overtake the second:
 * under the V2 driver the batch that names the bitmap is flushed first, so COMMIT_SEQ advances,
 * and the device refuses the upload until that frame is published. */
static int32_t bitmap_to_raster(void)
{
    Cons32GfxBlit whole = {tile, CONS32_GFX_RASTER, 0, 0, 100, 60, TILE, TILE, 0};
    Cons32GfxBlit edges = {tile, CONS32_GFX_RASTER, -4, -6, 200, 60, 40, 40, 0};
    int32_t v2 = v2_driver();

    OK(backdrop(1));
    OK(gfx_blit(&whole));
    OK(gfx_blit(&edges));
    uint32_t seq = v2 ? *V2_COMMIT_SEQ : 0;
    uint32_t refusals = v2 ? *V2_UPLOAD_REFUSALS : 0;
    pattern(0x80);
    OK(gfx_bitmap_upload(tile, pixels, TILE * TILE, TILE));
    CHECK(!v2 || (*V2_COMMIT_SEQ == seq + 1u && *V2_UPLOAD_REFUSALS > refusals));
    whole.destination_x = 300;
    OK(gfx_blit(&whole));
    whole.destination_x = 1012;
    whole.destination_y = 760;
    OK(gfx_blit(&whole));
    return identity_show(1);
}

/* Checkpoint 2: a piece of the raster into the bitmap, and the bitmap back beside it. */
static int32_t raster_to_bitmap(void)
{
    Cons32GfxBlit take = {CONS32_GFX_RASTER, tile, 80, 290, 0, 0, TILE, TILE, 0};
    Cons32GfxBlit give = {tile, CONS32_GFX_RASTER, 0, 0, 500, 100, TILE, TILE, 0};

    OK(backdrop(2));
    OK(gfx_blit(&take));
    OK(gfx_blit(&give));
    take.source_x = 1010;
    take.destination_x = 5;
    OK(gfx_blit(&take));
    give.destination_x = 540;
    OK(gfx_blit(&give));
    return identity_show(2);
}

/* Checkpoints 3 and 4: a copy within the raster whose source and destination overlap, toward
 * higher addresses and toward lower ones. Either keeps the values from before the copy. */
static int32_t overlaps(void)
{
    Cons32GfxBlit forward = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 30, 290, 65, 320, 500, 150, 0};
    Cons32GfxBlit backward = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 65, 320, 30, 290, 500, 150, 0};
    Cons32GfxBlit row = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 40, 520, 43, 520, 700, 1, 0};

    OK(backdrop(3));
    OK(gfx_blit(&forward));
    OK(gfx_blit(&row));
    OK(identity_show(3));
    OK(backdrop(4));
    OK(gfx_blit(&backward));
    row.source_x = 43;
    row.destination_x = 40;
    OK(gfx_blit(&row));
    return identity_show(4);
}

/* Checkpoint 5: a keyed blit from the bitmap and one within the raster. */
static int32_t keyed(void)
{
    Cons32GfxBlit stamp = {tile, CONS32_GFX_RASTER, 0, 0, 60, 310, TILE, TILE, 0};
    Cons32GfxBlit slide = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 40, 300, 75, 330, 300, 100, 0x10};

    OK(backdrop(5));
    stamp.key = pixels[0];
    OK(gfx_blit_key(&stamp));
    stamp.destination_x = 1015;
    stamp.key = pixels[TILE + 1u];
    OK(gfx_blit_key(&stamp));
    OK(gfx_blit_key(&slide));
    return identity_show(5);
}

/* Checkpoints 6 to 9: a blit, a keyed blit, an overlapping copy and a fill in each logic mode. */
static int32_t logic_modes(void)
{
    static const uint32_t modes[4] = {CONS32_GFX_REPLACE, CONS32_GFX_XOR, CONS32_GFX_AND,
                                      CONS32_GFX_OR};
    Cons32GfxBlit stamp = {tile, CONS32_GFX_RASTER, 0, 0, 50, 310, TILE, TILE, 0};
    Cons32GfxBlit slide = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 40, 300, 60, 310, 200, 60, 0};

    for (uint32_t i = 0; i < 4u; i++) {
        OK(backdrop(0x55));
        OK(gfx_blit_mode(modes[i]));
        OK(gfx_blit(&stamp));
        stamp.key = pixels[2];
        stamp.destination_x = 120;
        OK(gfx_blit_key(&stamp));
        stamp.destination_x = 50;
        OK(gfx_blit(&slide));
        OK(gfx_fill(300, 280, 333, 77, 0x3C));
        OK(gfx_fill(700, 290, 1, 1, 0xF0));
        OK(gfx_blit_mode(CONS32_GFX_REPLACE));
        OK(identity_show(6u + i));
    }
    return 0;
}

/* Checkpoint 10: the bitmap's rows read as bits. The clip cuts 3 columns from the left of the
 * first pair, 11 from the second and rows from the third, with an opaque and a transparent
 * background each, and the last pair is drawn in XOR. */
static int32_t expands(void)
{
    OK(backdrop(6));
    OK(gfx_clip(103, 302, 400, 80));
    OK(gfx_expand(100, 300, tile, 64, TILE, 0xC1, 0x0E));
    OK(gfx_expand(100, 340, tile, 64, TILE, 0xC2, CONS32_GFX_TRANSPARENT));
    OK(gfx_expand(92, 310, tile, 37, 12, 0xC3, 0x0D));
    OK(gfx_expand(480, 290, tile, 64, TILE, 0xC4, CONS32_GFX_TRANSPARENT));
    OK(gfx_clip(0, 0, 1024, 768));
    OK(gfx_expand(600, 300, tile, 190, TILE, 0xC5, 0x0C));
    OK(gfx_expand(-5, 400, tile, 64, TILE, 0xC6, CONS32_GFX_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_expand(610, 305, tile, 100, 10, 0x0F, 0xF0));
    OK(gfx_expand(650, 310, tile, 100, 10, 0x33, CONS32_GFX_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    IS(gfx_expand(0, 0, tile, 193, 1, 1, 2), CONS32_DEVICE_INVALID);
    return identity_show(10);
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {bitmap_to_raster, raster_to_bitmap, overlaps, keyed,
                                             logic_modes, expands};
    int32_t status = gfx_open(CONS32_GFX_BUFFERED_1024, 0);

    if (status != CONS32_DEVICE_OK || identity_palette() != 0) {
        Print("GFXID transfers: gfx_open refused with status %d\n", status);
        return 1;
    }
    pattern(0);
    if (gfx_bitmap_alloc(TILE, TILE, &tile) != CONS32_DEVICE_OK ||
        gfx_bitmap_upload(tile, pixels, TILE * TILE, TILE) != CONS32_DEVICE_OK) {
        Print("GFXID transfers: the bitmap could not be made\n");
        return 1;
    }
    if (identity_run("transfers", tests, sizeof(tests) / sizeof(tests[0])) != 0) {
        return 1;
    }
    return gfx_close() == CONS32_DEVICE_OK ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
