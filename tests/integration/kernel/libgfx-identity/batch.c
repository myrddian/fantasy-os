/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"

/* The V2 driver's batch against the V1 device (Graphics V2 Stage 7, Task 4), four checkpoints:
 * direct_one_raster, batch_full, present_fence and direct_full. The calls are the same on both
 * machines. What
 * only the V2 device has, its commit count and its front index, is read under the V2 driver
 * alone, at addresses written out here. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define GFX_STATUS ((const __device uint32_t *)0xF005C308u)
#define COMMIT_SEQ ((const __device uint32_t *)0xF005C310u)
#define RASTER_FRONT(status) (((status) >> 12) & 1u)

static int32_t v2_driver(void)
{
    Cons32GfxCaps caps;

    return gfx_caps(&caps) == CONS32_DEVICE_OK && caps.driver == CONS32_GFX_DRIVER_V2;
}

/* A direct session is one raster on two pages. The first frame draws the page and a box, the
 * second, after a flush, another box, and the third, after a wait for a frame, a third. Each
 * frame flips, so the last page shows all of it only if every frame began by copying what the
 * frame before it drew. */
static int32_t direct_one_raster(void)
{
    uint32_t frame = 0, fence = 0;

    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 1));
    OK(gfx_fill(20, 20, 100, 60, 2));
    OK(gfx_flush(0, &fence));
    OK(gfx_fill(200, 150, 90, 70, 3));
    OK(gfx_wait_frame(&frame));
    OK(gfx_fill(400, 300, 80, 50, 4));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_fill(60, 40, 400, 300, 0x70));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_present(&fence));
    (void)gfx_checkpoint(1);
    OK(gfx_close());
    return 0;
}

/* 300 one-pixel fills with no flush between them. Under the V2 driver a frame holds 223
 * transfers, so the batch fills once and is committed without a flip (ruling F8): COMMIT_SEQ
 * advances by one and the front page stays. The flush after the page fill draws it on the back
 * page on both devices and leaves the batch empty. */
static int32_t batch_full(void)
{
    int32_t v2;
    uint32_t seq = 0, front = 0, fence = 0;

    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    v2 = v2_driver();
    OK(gfx_fill(0, 0, 640, 480, 5));
    OK(gfx_flush(0, &fence));
    if (v2) {
        OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0xffffffffu));
        seq = *COMMIT_SEQ;
        front = RASTER_FRONT(*GFX_STATUS);
    }
    for (int32_t i = 0; i < 300; i++) {
        OK(gfx_pixel(10 + 2 * i, 10 + i, 6 + (uint32_t)(i & 7)));
    }
    if (v2) {
        CHECK(*COMMIT_SEQ == seq + 1u);
        OK(gfx_wait_frame(NULL));
        OK(gfx_wait_frame(NULL));
        CHECK(RASTER_FRONT(*GFX_STATUS) == front);
    }
    OK(gfx_present(&fence));
    CHECK(!v2 || (fence == 1u && RASTER_FRONT(*GFX_STATUS) != front && *COMMIT_SEQ == seq + 2u));
    (void)gfx_checkpoint(2);
    OK(gfx_close());
    return 0;
}

/* Three presents: 1, 2 and 3 under the V2 driver, and values that only increase under V1. */
static int32_t present_fence(void)
{
    uint32_t fences[3] = {0, 0, 0};

    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    for (uint32_t i = 0; i < 3u; i++) {
        OK(gfx_fill(0, 0, 1024, 768, 14 + i));
        OK(gfx_fill((int32_t)(100u * i), 50, 80, 600, 20 + i));
        OK(gfx_present(&fences[i]));
    }
    if (v2_driver()) {
        CHECK(fences[0] == 1u && fences[1] == 2u && fences[2] == 3u);
    }
    CHECK(fences[1] - fences[0] - 1u < 0x7fffffffu && fences[2] - fences[1] - 1u < 0x7fffffffu);
    (void)gfx_checkpoint(3);
    OK(gfx_close());
    return 0;
}

/* A direct session's batch that fills up. Its first 223 transfers are a frame without a flip, so
 * the frame that does flip shows them too, and the next frame must copy all of them to the other
 * page, not only what the last part drew. */
static int32_t direct_full(void)
{
    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 30));
    OK(gfx_flush(0, NULL));
    for (int32_t i = 0; i < 230; i++) {
        OK(gfx_fill(4 + 2 * i, 8 + 2 * i, 6, 2, 40 + (uint32_t)(i & 15)));
    }
    OK(gfx_present(NULL));
    OK(gfx_fill(600, 20, 20, 20, 60));
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(4);
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[4])(void) = {direct_one_raster, batch_full, present_fence,
                                              direct_full};

    for (uint32_t i = 0; i < 4u; i++) {
        int32_t result = tests[i]();
        if (result != 0) {
            Print("GFXID batch test %u stopped at line %d\n", i, result);
            return 1;
        }
    }
    gfx_checkpoints_end();
    Print("GFXID batch done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
