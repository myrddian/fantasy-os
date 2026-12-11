/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "residency.h"

/* Residency under pressure (Graphics V2 Stage 7, Task 9), as the boot session of a V2 machine
 * with the minimum sizes: 65,536 bytes of input TRAM, which two tile blocks fill, and 16,384 of
 * map RAM. What a submit loaded is read from the frame's cost: a tile block's 32,768 bytes add
 * 4,096 edges to the memory term alone. cons32-gfxdiff compares what such scenes draw
 * (libgfx-identity/scene_small.c). */

#define BLOCK_EDGES 4096u

uint32_t residency_tiles[8u * 4u];

int32_t residency_shown(Cons32GfxFrame *frame)
{
    uint32_t fence = 0;

    OK(gfx_scene_submit(&fence));
    OK(gfx_scene_wait(fence));
    OK(gfx_frame_status(frame));
    CHECK(frame->cost == *FRAME_COST);
    return 0;
}

/* A layer on a tile block, with a map of 32 x 32 entries, or disabled. */
int32_t residency_ground(uint32_t layer, uint32_t block, uint32_t enabled)
{
    Cons32GfxBackground ground = {CONS32_BG_CTRL(enabled, 1u + layer, 0, 0, block, 0, 0), 0, 0,
                                  {65536, 0, 0, 65536}, 0, 0};

    OK(gfx_scene_background(layer, &ground));
    return 0;
}

/* Sprite `index`, of `width` by `height` tiles from `tile`. */
int32_t residency_sprite(uint32_t index, uint32_t tile, uint32_t width, uint32_t height)
{
    Cons32GfxSprite sprite = {4 * (int32_t)index, 20, 0, 0, tile, width, height,
                              CONS32_GFX_SPRITE_ENABLE, 0, 1, {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_scene_sprite(index, &sprite));
    return 0;
}

static int32_t block_shown(uint32_t block, Cons32GfxFrame *frame)
{
    PART(residency_ground(0, block, 1));
    PART(residency_shown(frame));
    CHECK(frame->streamed == 0);
    return 0;
}

/* evict_lru. Three scenes of one layer each, on blocks 0, 1 and 2, where two blocks fit. The
 * scene on block 2 takes the place of block 1, which was used longest ago, so block 0 is still
 * resident for the scene after it, and block 1 is not. What is evicted is never what the scene
 * itself needs. */
static int32_t lru_order(void)
{
    Cons32GfxFrame first, other, kept, third, again, evicted;

    PART(block_shown(0, &first));
    PART(block_shown(1, &other));
    PART(block_shown(0, &kept));
    CHECK(first.cost > kept.cost + BLOCK_EDGES && other.cost > kept.cost + BLOCK_EDGES);
    PART(block_shown(2, &third));
    CHECK(third.cost > kept.cost + BLOCK_EDGES);
    PART(block_shown(0, &again));
    CHECK(again.cost == kept.cost);
    PART(block_shown(1, &evicted));
    CHECK(evicted.cost > kept.cost + BLOCK_EDGES);

    /* Block 0 is now the one used longest ago. A scene that needs it, and lists block 2 before
     * it, keeps it and evicts block 1: it loads one block and a map, not two blocks. */
    uint32_t block = third.cost - kept.cost;
    PART(residency_ground(1, 0, 1));
    PART(block_shown(2, &first));
    PART(block_shown(2, &other));
    CHECK(first.cost - other.cost > block && first.cost - other.cost < block + block / 2u);
    return residency_ground(1, 0, 0);
}

/* identity_streamed, the driver's side: two layers on two blocks are resident, and sixteen
 * sprites on a third block make the scene one of two groups, which every band loads again. A
 * streamed frame costs the same each time, and far more than the resident one. The scene
 * without the sprites is resident again, after one frame that loads it. */
static int32_t streamed_cost(void)
{
    Cons32GfxFrame resident, streamed, repeat, back;

    PART(residency_ground(0, 0, 1));
    PART(residency_ground(1, 1, 1));
    PART(residency_shown(&resident));
    PART(residency_shown(&resident));
    CHECK(resident.streamed == 0);
    for (uint32_t i = 0; i < 16u; i++) {
        PART(residency_sprite(i, 2100u + 4u * (i & 3u), 2, 2));
    }
    PART(residency_shown(&streamed));
    CHECK(streamed.streamed == 1 && streamed.cost > resident.cost + 100000u);
    CHECK(streamed.sprites_drawn == 16);
    PART(residency_shown(&repeat));
    CHECK(repeat.streamed == 1 && repeat.cost == streamed.cost);

    OK(gfx_sprites_disable(0, 128));
    PART(residency_shown(&back));
    CHECK(back.streamed == 0 && back.cost > resident.cost + 2u * BLOCK_EDGES);
    CHECK(back.cost < streamed.cost);
    PART(residency_shown(&back));
    CHECK(back.streamed == 0 && back.cost == resident.cost);
    return 0;
}

/* Both blocks fill input TRAM. Two sprites alone then lie beside the block that stays. The
 * second sprite, a block and a run of 127 rows are 65,536 bytes together, but neither of the
 * new two has room on either side of the row that is kept: the scene is resident only once
 * TRAM is laid out anew. */
static int32_t laid_out_anew(void)
{
    Cons32GfxFrame frame;

    PART(residency_shown(&frame));
    PART(residency_ground(0, 0, 0));
    PART(residency_ground(1, 0, 0));
    PART(residency_sprite(0, 5000, 2, 2));
    PART(residency_sprite(1, 5016, 2, 2));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0);

    OK(gfx_sprites_disable(0, 1));
    PART(residency_ground(0, 2, 1));
    PART(residency_sprite(2, 6000, 22, 46));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 2);
    PART(residency_ground(0, 0, 0));
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* The runs of load_only_frames: thirty rows of the tile store, each two rows from the next. */
static int32_t thirty_runs(void)
{
    for (uint32_t i = 0; i < 30u; i++) {
        uint32_t tile = 4200u + 24u * i;
        OK(gfx_tile_upload(tile, (const uint8_t *)residency_tiles, 4u * 32u));
        PART(residency_sprite(i, tile, 2, 2));
    }
    return 0;
}

/* load_only_frames. Thirty loads are more than the 26 transfers of a scene part: the submit
 * commits a frame that only loads, waits for it and commits the scene's. The same scene again
 * is one frame. With interrupts off the submit cannot wait: it commits the frame that loads and
 * is busy, and the submit after that frame's publication commits the scene. */
static int32_t load_only_frames(void)
{
    Cons32GfxFrame frame;
    uint32_t fence = 0, started = *FRAME_STARTED, seq = *COMMIT_SEQ;
    Cons32DeviceStatus status;

    PART(thirty_runs());
    PART(residency_shown(&frame));
    CHECK(*FRAME_STARTED == started + 2u && *COMMIT_SEQ == seq + 2u && frame.streamed == 0);
    PART(residency_shown(&frame));
    CHECK(*FRAME_STARTED == started + 3u && *COMMIT_SEQ == seq + 3u);

    PART(thirty_runs());
    __builtin_di();
    status = gfx_scene_submit(&fence);
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 4u);
    for (uint32_t i = 0; i < 600u && status == CONS32_DEVICE_BUSY; i++) {
        WaitFrame();
        __builtin_di();
        status = gfx_scene_submit(&fence);
        __builtin_ei();
    }
    CHECK(status == CONS32_DEVICE_OK && *COMMIT_SEQ == seq + 5u);
    OK(gfx_scene_wait(fence));
    CHECK(*FRAME_STARTED == started + 5u);
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* The boot session is started again when it ends, so the probe parks once it has printed. */
int32_t main(void)
{
    static int32_t (*const tests[5])(void) = {lru_order, streamed_cost, laid_out_anew,
                                              load_only_frames, residency_refusals};
    Cons32GfxCaps caps;
    int32_t result = 1;
    uint32_t test = 0;

    if (gfx_open(CONS32_GFX_BUFFERED_640, 0) == CONS32_DEVICE_OK &&
        gfx_caps(&caps) == CONS32_DEVICE_OK && caps.tram_input == 65536u &&
        caps.tram_map == 16384u && gfx_scene_size(320, 240, 7) == CONS32_DEVICE_OK) {
        result = 0;
        for (; result == 0 && test < 5u; test++) {
            result = tests[test]();
        }
        if (result == 0 && gfx_close() != CONS32_DEVICE_OK) {
            result = __LINE__;
        }
    }
    if (result != 0) {
        Print("LIBGFX residency test %u check %d\n", test, result);
    } else {
        Print("LIBGFX residency checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
