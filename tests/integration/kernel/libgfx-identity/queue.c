/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "identity.h"

/* identity_queue and queue_limits (Graphics V2 Stage 7, Tasks 7 and 8), five checkpoints in a
 * buffered 1024 session: a queue of nine mixed entries submitted at once; the GUI's pattern, a
 * queue submitted for the vertical blank and then a present; a queue of 256 fills, which the V2
 * driver spreads over two frames (ruling L6); a long queue for the vertical blank with drawing
 * and a second queue behind it; and a scene submitted while a queue waits. The V1 Blitter runs
 * the descriptors; the V2 driver records transfers. No call here waits with BlitWait, which a
 * V2 machine cannot serve. */

#define TILE 16u
#define V2_FRAME_PUBLISHED ((const __device uint32_t *)0xF005C324u)
#define NO_LIMIT 0xffffffffu
/* A part of the session, which reports the line where it stopped. */
#define PART(call) do { int32_t line_ = (call); if (line_ != 0) return line_; } while (0)

static uint8_t pixels[TILE * TILE];
static const uint8_t bits[2u * TILE] = {
    0xFF, 0xFF, 0x80, 0x01, 0xBF, 0xFD, 0xA0, 0x05, 0xAF, 0xF5, 0xA8, 0x15, 0xAB, 0xD5, 0xAA, 0x55,
    0xAA, 0x55, 0xAB, 0xD5, 0xA8, 0x15, 0xAF, 0xF5, 0xA0, 0x05, 0xBF, 0xFD, 0x80, 0x01, 0xFF, 0xFF,
};
static uint32_t tile; /* TILE x TILE, 8 bits a pixel */
static uint32_t mask; /* TILE x TILE, 1 bit a pixel */
static uint32_t spare; /* a bitmap that queued entries draw on */

static int32_t backdrop(uint32_t color)
{
    OK(gfx_fill(0, 0, 1024, 768, color));
    for (int32_t i = 0; i < 12; i++) {
        OK(gfx_fill(40 + 70 * i, 300, 50, 200, 0x10u + 9u * (uint32_t)i));
    }
    return 0;
}

static Cons32GfxBlit fill_at(int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    Cons32GfxBlit fill = {0, CONS32_GFX_RASTER, 0, 0, x, y, w, h, color};
    return fill;
}

/* Checkpoint 1: nine entries of every kind, some under a clip and in a logic mode that are
 * changed back before the submit, since an entry keeps those of its add: the clip cuts the fill
 * on all four sides and the first expand on the left and at the bottom. The fill after the
 * submit lies over two of the entries. */
static int32_t mixed(void)
{
    Cons32GfxBlit fill = fill_at(50, 40, 120, 80, 0x41);
    Cons32GfxBlit stamp = {tile, CONS32_GFX_RASTER, 0, 0, 200, 50, TILE, TILE, 0};
    Cons32GfxBlit keyed = {tile, CONS32_GFX_RASTER, 0, 0, 230, 50, TILE, TILE, 0};
    Cons32GfxBlit slide = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 40, 300, 75, 330, 300, 100, 0};
    Cons32GfxBlit take = {CONS32_GFX_RASTER, spare, 60, 310, 0, 0, TILE, TILE, 0};
    Cons32GfxBlit give = {spare, CONS32_GFX_RASTER, 0, 0, 260, 50, TILE, TILE, 0};
    Cons32GfxBlit letter = {mask, CONS32_GFX_RASTER, 0, 0, 300, 50, TILE, TILE, 0x0907};
    Cons32GfxBlit line = {0, CONS32_GFX_RASTER, 900, 700, 20, 30, 0, 0, 0x55};

    OK(backdrop(1));
    OK(gfx_queue_begin());
    OK(gfx_clip(60, 50, 80, 40));
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    letter.destination_x = 52;
    letter.destination_y = 82;
    OK(gfx_queue_add(&letter, CONS32_GFX_QUEUE_EXPAND));
    letter.destination_x = 300;
    letter.destination_y = 50;
    OK(gfx_clip(0, 0, 1024, 768));
    OK(gfx_queue_add(&stamp, CONS32_GFX_QUEUE_COPY));
    keyed.key = pixels[0];
    OK(gfx_queue_add(&keyed, CONS32_GFX_QUEUE_KEY));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_queue_add(&slide, CONS32_GFX_QUEUE_COPY));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_queue_add(&take, CONS32_GFX_QUEUE_COPY));
    OK(gfx_queue_add(&give, CONS32_GFX_QUEUE_COPY));
    OK(gfx_queue_add(&letter, CONS32_GFX_QUEUE_EXPAND));
    OK(gfx_queue_add(&line, CONS32_GFX_QUEUE_LINE));
    OK(gfx_queue_submit(0));
    OK(gfx_fill(205, 55, 40, 6, 0x66));
    return identity_show(1);
}

/* Checkpoint 2, the GUI's pattern: drawing, a queue for the vertical blank and a present. Under
 * LIBGFX the V1 present waits for the Blitter, and so for the queue, before it flips: the entries
 * show with this present on both devices. Under the V2 driver they join the batch, so the whole
 * is one frame. */
static int32_t at_vblank(void)
{
    Cons32GfxBlit letter = {mask, CONS32_GFX_RASTER, 0, 0, 0, 100, TILE, TILE, 0x10000u | 0x33u};
    int32_t v2 = v2_driver();

    OK(backdrop(2));
    uint32_t seq = v2 ? *V2_COMMIT_SEQ : 0;
    OK(gfx_queue_begin());
    for (int32_t i = 0; i < 20; i++) {
        Cons32GfxBlit stamp = {tile, CONS32_GFX_RASTER, 0, 0, 30 + 20 * i, 60, TILE, TILE, 0};
        Cons32GfxBlit border = fill_at(28 + 20 * i, 80, 18, 2, 0x70u + (uint32_t)i);
        OK(gfx_queue_add(&stamp, CONS32_GFX_QUEUE_COPY));
        OK(gfx_queue_add(&border, CONS32_GFX_QUEUE_FILL));
        letter.destination_x = 32 + 24 * i;
        OK(gfx_queue_add(&letter, CONS32_GFX_QUEUE_EXPAND));
    }
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    CHECK(!v2 || *V2_COMMIT_SEQ == seq);
    OK(gfx_present(NULL));
    CHECK(!v2 || *V2_COMMIT_SEQ == seq + 1u);
    (void)gfx_checkpoint(2);
    return 0;
}

/* Checkpoint 3 and queue_limits: 256 fills, and the 257th has no room on either driver. Under
 * the V2 driver the submit returns with the first frame committed, 223 fills. The flush after it
 * commits the second, the other 33, and a wait on its fence ends when that one is published. */
static int32_t long_queue(void)
{
    Cons32GfxBlit fill;
    uint32_t fence = 0;
    int32_t v2 = v2_driver();

    OK(backdrop(3));
    OK(gfx_flush(0, &fence));
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT));
    uint32_t seq = v2 ? *V2_COMMIT_SEQ : 0;
    uint32_t published = v2 ? *V2_FRAME_PUBLISHED : 0;
    OK(gfx_queue_begin());
    for (uint32_t i = 0; i < CONS32_GFX_QUEUE_LIMIT; i++) {
        fill = fill_at(20 + 3 * (int32_t)i, 30 + 2 * (int32_t)i, 9, 5, 0x80u + (i & 63u));
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    IS(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL), CONS32_DEVICE_NO_SPACE);
    OK(gfx_queue_submit(0));
    CHECK(!v2 || *V2_COMMIT_SEQ == seq + 1u);
    OK(gfx_flush(0, &fence));
    CHECK(!v2 || (*V2_COMMIT_SEQ == seq + 2u && fence == seq + 2u));
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT));
    CHECK(!v2 || (*V2_COMMIT_SEQ == seq + 2u && *V2_FRAME_PUBLISHED - published >= 2u));
    return identity_show(3);
}

/* Checkpoint 4: a queue of 250 entries for the vertical blank, which a V2 frame cannot hold, with
 * a fill, a blit from the bitmap that the queue drew on and a second queue behind it. Each must
 * follow every entry of the first queue. The bitmap is freed after the present: a V1 free is
 * busy while a queue runs, where the V2 driver's waits. */
static int32_t order(void)
{
    Cons32GfxBlit paint = {0, spare, 0, 0, 0, 0, TILE, TILE, 0x99};
    Cons32GfxBlit give = {spare, CONS32_GFX_RASTER, 0, 0, 700, 600, TILE, TILE, 0};
    Cons32GfxBlit fill;

    OK(backdrop(4));
    OK(gfx_queue_begin());
    for (uint32_t i = 0; i < 249u; i++) {
        fill = fill_at(10 + 4 * (int32_t)i, 20 + 2 * (int32_t)i, 12, 30, 0xA0u + (i & 31u));
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    OK(gfx_queue_add(&paint, CONS32_GFX_QUEUE_FILL));
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    OK(gfx_fill(0, 500, 1024, 12, 0xC1));
    OK(gfx_blit(&give));

    OK(gfx_queue_begin());
    fill = fill_at(990, 490, 20, 40, 0xC2);
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    give.destination_x = 720;
    OK(gfx_queue_add(&give, CONS32_GFX_QUEUE_COPY));
    OK(gfx_queue_submit(0));
    IS(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL), CONS32_DEVICE_INVALID);
    PART(identity_show(4));
    OK(gfx_bitmap_free(spare));
    return 0;
}

/* Checkpoint 5: a scene submitted while a queue waits for the vertical blank. The V1 submit is
 * busy until the Blitter has run the queue. Under the V2 driver the queue's entries are in the
 * batch, and the scene joins it: the drawing, the queue and the scene are one commit and one
 * frame. The scene shows in a window, through the backdrop's colour. */
static int32_t with_scene(void)
{
    static const uint32_t art[2][8] = {{0x12300321u, 0x45600654u, 0x789AA987u, 0xBCDEEDCBu,
                                        0xBCDEEDCBu, 0x789AA987u, 0x45600654u, 0x12300321u},
                                       {0x0F0F0F0Fu, 0xF0F0F0F0u, 0x0F0F0F0Fu, 0xF0F0F0F0u,
                                        0x0F0F0F0Fu, 0xF0F0F0F0u, 0x0F0F0F0Fu, 0xF0F0F0F0u}};
    static uint16_t cells[32u * 32u];
    Cons32GfxBackground ground = {CONS32_BG_CTRL(1, 1, 0, 0, 0, 0, 0), 5, 9,
                                  {65536, 0, 0, 65536}, 0, 0};
    Cons32GfxComposition window = {1, 300, 200, {320, 220, 400, 300}, 0x21};
    Cons32DeviceStatus status = CONS32_DEVICE_BUSY;
    uint32_t fence = 0;
    int32_t v2 = v2_driver();

    for (uint32_t i = 0; i < 32u * 32u; i++) {
        cells[i] = (uint16_t)((i / 3u) & 1u) | (uint16_t)((i & 7u) << 12);
    }
    OK(gfx_tile_upload(0, (const uint8_t *)art, sizeof(art)));
    OK(gfx_map_upload(0, 0, cells, sizeof(cells)));
    OK(gfx_scene_size(640, 480, 0x35));
    OK(gfx_scene_background(0, &ground));
    OK(gfx_scene_compose(&window));

    OK(backdrop(0x21));
    uint32_t seq = v2 ? *V2_COMMIT_SEQ : 0;
    OK(gfx_queue_begin());
    for (int32_t i = 0; i < 40; i++) {
        Cons32GfxBlit fill = fill_at(310 + 9 * i, 210 + 7 * i, 30, 6, 0xD0u + (uint32_t)(i & 15));
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    for (uint32_t i = 0; i < 600u && status == CONS32_DEVICE_BUSY; i++) {
        status = gfx_scene_submit(&fence);
        if (status == CONS32_DEVICE_BUSY) {
            OK(gfx_wait_frame(NULL));
        }
    }
    CHECK(status == CONS32_DEVICE_OK && (!v2 || *V2_COMMIT_SEQ == seq + 1u));
    OK(gfx_scene_wait(fence));
    return identity_show(5);
}

/* The statuses that both drivers give outside an open queue and for a bad entry. */
static int32_t refusals(void)
{
    Cons32GfxBlit fill = fill_at(0, 0, 1, 1, 5);
    Cons32GfxBlit letter = {mask, CONS32_GFX_RASTER, 0, 1, 300, 50, TILE, TILE, 7};
    Cons32GfxBlit line = {0, tile, 9, 9, 2, 3, 0, 0, 5};

    IS(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL), CONS32_DEVICE_INVALID);
    IS(gfx_queue_submit(0), CONS32_DEVICE_INVALID);
    OK(gfx_queue_begin());
    IS(gfx_queue_add(&fill, 0), CONS32_DEVICE_INVALID);
    IS(gfx_queue_add(&fill, 6), CONS32_DEVICE_INVALID);
    IS(gfx_queue_add(&letter, CONS32_GFX_QUEUE_EXPAND), CONS32_DEVICE_INVALID);
    IS(gfx_queue_add(&line, CONS32_GFX_QUEUE_LINE), CONS32_DEVICE_INVALID);
    fill.key = 256;
    IS(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL), CONS32_DEVICE_INVALID);
    fill.key = 5;
    fill.destination_x = 2000;
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    IS(gfx_queue_submit(2), CONS32_DEVICE_INVALID);
    OK(gfx_queue_submit(0));
    IS(gfx_queue_submit(0), CONS32_DEVICE_INVALID);
    OK(gfx_queue_begin());
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    return 0;
}

static int32_t session(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    OK(identity_palette());
    for (uint32_t i = 0; i < TILE * TILE; i++) {
        pixels[i] = (uint8_t)(0x20u + (i % TILE) * 7u + (i / TILE) * 11u);
    }
    OK(gfx_bitmap_alloc(TILE, TILE, &tile));
    OK(gfx_bitmap_upload(tile, pixels, TILE * TILE, TILE));
    OK(gfx_bitmap_alloc(2, TILE, &mask));
    OK(gfx_bitmap_upload(mask, bits, 2u * TILE, 2));
    OK(gfx_bitmap_alloc(TILE, TILE, &spare));
    PART(refusals());
    PART(mixed());
    PART(at_vblank());
    PART(long_queue());
    PART(order());
    PART(with_scene());
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[1])(void) = {session};

    return identity_run("queue", tests, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
