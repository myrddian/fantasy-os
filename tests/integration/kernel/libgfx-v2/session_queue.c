/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "session.h"

/* The queue under the V2 driver (Graphics V2 Stage 7, Task 7): what its entries record and when,
 * a submit that cannot wait, and a queue that one frame cannot hold. The identity program
 * queue.c compares the pixels. A COPY is command 33, a KEY 34, a FILL 35, an EXPAND 36 and a
 * LINE 37; the owner's transfers take slots from 192 (C0) and its surfaces slots from 3. A batch
 * holds 223 transfers. */

#define HEAP 0x00500000u
#define HELD 0xE7u /* colours that no other probe draws with */
#define LATER 0xE8u
#define NO_LIMIT 0xffffffffu

static uint32_t tile, mask;

static Cons32GfxBlit fill_at(int32_t x, int32_t y, uint32_t color)
{
    Cons32GfxBlit fill = {0, CONS32_GFX_RASTER, 0, 0, x, y, 2, 2, color};
    return fill;
}

/* Entries are held apart from the batch until the submit, which appends them after what was
 * drawn before it: with CONS32_GFX_AT_VBLANK for the batch's next flush, with 0 flushed at once.
 * An entry keeps the clip and the surfaces of its add. */
static int32_t records(void)
{
    Cons32GfxBlit fill = fill_at(10, 20, HELD);
    Cons32GfxBlit copy = {tile, CONS32_GFX_RASTER, 0, 0, 30, 40, 8, 8, 0};
    Cons32GfxBlit letter = {mask, CONS32_GFX_RASTER, 0, 0, 20, 10, 8, 8, 0x10007u};
    Cons32GfxBlit line = {0, CONS32_GFX_RASTER, 9, 8, 2, 3, 0, 0, 0x22};

    OK(gfx_fill(0, 0, 1024, 768, 1));
    uint32_t seq = *COMMIT_SEQ;
    OK(gfx_queue_begin());
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    OK(gfx_queue_add(&copy, CONS32_GFX_QUEUE_COPY));
    copy.key = 5;
    OK(gfx_queue_add(&copy, CONS32_GFX_QUEUE_KEY));
    OK(gfx_clip(16, 8, 100, 100));
    OK(gfx_queue_add(&letter, CONS32_GFX_QUEUE_EXPAND));
    OK(gfx_clip(0, 0, 1024, 768));
    OK(gfx_queue_add(&line, CONS32_GFX_QUEUE_LINE));
    CHECK(SLOT(193)[7] != HELD && *COMMIT_SEQ == seq);

    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    CHECK(*COMMIT_SEQ == seq && LIST[1] == 0x350000C0u);
    CHECK(LIST[2] == 0x350000C1u && SLOT(193)[1] == 1u && SLOT(193)[3] == ((20u << 16) | 10u));
    CHECK(SLOT(193)[6] == 0x00020002u && SLOT(193)[7] == HELD);
    CHECK(LIST[3] == 0x330000C2u && SLOT(194)[0] == 3u && SLOT(194)[1] == 1u);
    CHECK(SLOT(194)[3] == ((40u << 16) | 30u) && SLOT(3)[0] == HEAP);
    CHECK(LIST[4] == 0x340000C3u && SLOT(195)[0] == 3u && SLOT(195)[7] == 5u);
    CHECK(LIST[5] == 0x360000C4u && SLOT(196)[0] == 4u && SLOT(196)[1] == 5u);
    CHECK(SLOT(196)[3] == ((2u << 16) | 4u) && SLOT(196)[8] == CONS32_BLIT_TRANSPARENT);
    CHECK(SLOT(5)[0] == 8u * 1024u + 16u && SLOT(5)[1] == ((100u << 16) | 100u));
    CHECK(LIST[6] == 0x370000C5u && SLOT(197)[1] == 1u && SLOT(197)[3] == ((3u << 16) | 2u));
    CHECK(SLOT(197)[7] == 0x22u && SLOT(197)[9] == ((8u << 16) | 9u));

    OK(gfx_queue_begin());
    fill.destination_x = 12;
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    OK(gfx_queue_submit(0));
    CHECK(*COMMIT_SEQ == seq + 1u && LIST[7] == 0x350000C6u && LIST[8] == JUMP_512);
    return 0;
}

/* With interrupts off, while the earlier flush has not started, the submit cannot wait for the
 * batch: it is busy, the queue stays open, and a caller that can wait submits it. */
static int32_t busy_submit(void)
{
    Cons32GfxBlit fill = fill_at(14, 20, LATER);
    uint32_t seq = *COMMIT_SEQ;

    OK(gfx_queue_begin());
    OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    __builtin_di();
    int32_t busy = gfx_queue_submit(0);
    __builtin_ei();
    CHECK(busy == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq && SLOT(192)[7] != LATER);
    OK(gfx_queue_submit(CONS32_GFX_AT_VBLANK));
    CHECK(*COMMIT_SEQ == seq && LIST[1] == 0x350000C0u && SLOT(192)[7] == LATER);
    CHECK(gfx_queue_submit(0) == CONS32_DEVICE_INVALID);
    OK(gfx_present(NULL));
    return 0;
}

/* 256 entries, the last a copy from the bitmap. */
static int32_t long_queue(uint32_t flags)
{
    Cons32GfxBlit copy = {tile, CONS32_GFX_RASTER, 0, 0, 900, 700, 8, 8, 0};

    OK(gfx_queue_begin());
    for (int32_t i = 0; i < 255; i++) {
        Cons32GfxBlit fill = fill_at(3 * i, 100, 2u + (uint32_t)(i & 7));
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    OK(gfx_queue_add(&copy, CONS32_GFX_QUEUE_COPY));
    return gfx_queue_submit(flags) == CONS32_DEVICE_OK ? 0 : __LINE__;
}

/* A queue of 256 entries is two frames (ruling L6). The submit returns with the first
 * committed. A flush waits until the entries that are left are in a batch and commits it, so its
 * fence is the queue's last frame: a program that polls gfx_frame_status for that fence has the
 * whole queue. With interrupts off the flush cannot wait and is busy. */
static int32_t spread_flush(void)
{
    Cons32GfxFrame frame;
    uint32_t fence = 0;
    uint32_t seq = *COMMIT_SEQ;
    uint32_t published = *FRAME_PUBLISHED;

    CHECK(long_queue(0) == 0);
    CHECK(*COMMIT_SEQ == seq + 1u);
    __builtin_di();
    int32_t busy = gfx_flush(0, &fence);
    __builtin_ei();
    CHECK(busy == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 1u);
    OK(gfx_flush(0, &fence));
    CHECK(fence == seq + 2u && *COMMIT_SEQ == seq + 2u);
    CHECK(LIST[33] == 0x330000E0u && LIST[34] == JUMP_512);
    CHECK(SLOT(224)[0] == 3u && SLOT(3)[0] == HEAP);
    for (uint32_t i = 0; i < 600u; i++) {
        OK(gfx_frame_status(&frame));
        if (frame.published == fence) {
            break;
        }
        WaitFrame();
    }
    CHECK(frame.published == fence && *FRAME_PUBLISHED - published >= 2u);
    CHECK(*COMMIT_SEQ == seq + 2u);
    return 0;
}

/* Where the program does not flush, the driver commits the second frame itself, from
 * gfx_wait_frame here. A fence that the session never issued commits nothing. */
static int32_t spread_wait(void)
{
    uint32_t seq = *COMMIT_SEQ;

    CHECK(long_queue(0) == 0);
    CHECK(*COMMIT_SEQ == seq + 1u);
    WaitFrame();
    WaitFrame();
    CHECK(gfx_frame_wait(seq + 9u, CONS32_GFX_FRAME_STARTED, 0) == CONS32_DEVICE_INVALID);
    CHECK(*COMMIT_SEQ == seq + 1u);
    for (uint32_t i = 0; i < 4u && *COMMIT_SEQ == seq + 1u; i++) {
        OK(gfx_wait_frame(NULL));
    }
    CHECK(*COMMIT_SEQ == seq + 2u && LIST[33] == 0x330000E0u && LIST[34] == JUMP_512);
    OK(gfx_frame_wait(seq + 2u, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT));
    return 0;
}

/* The first batch's commit inside a copy window. The batch is full, 223 transfers, so the
 * queue's first entry flushes it, and the window is one that the probe opens with the commit
 * span alone, on the part it closes by hand, as upload.c does. The submit tries the commit again
 * until it is written: COMMIT_SEQ counts the probe's commit and the batch's. The check of
 * COMMIT_SEQ fails without the retry only while the submit reaches that commit within
 * BANK_COPY_EDGES, 5,120 edges, of the probe's: if the path grows past that, the window has
 * ended, the first try succeeds and the check passes without testing anything. The 223 pixels
 * are in both commits, so they are drawn twice, which in replace mode changes nothing. */
static int32_t first_commit(void)
{
    Cons32GfxBlit fill = fill_at(40, 300, LATER);
    uint32_t fence = 0;

    for (int32_t i = 0; i < 223; i++) {
        OK(gfx_pixel(i, 200, 3));
    }
    OK(gfx_queue_begin());
    for (int32_t i = 0; i < 3; i++) {
        fill.destination_x = 40 + 4 * i;
        OK(gfx_queue_add(&fill, CONS32_GFX_QUEUE_FILL));
    }
    uint32_t seq = *COMMIT_SEQ;
    LIST[224] = JUMP_512;
    __builtin_di();
    int32_t committed = gfx2_commit_start(GFX2_PART_OWNER, 0, &fence);
    int32_t submitted = gfx_queue_submit(CONS32_GFX_AT_VBLANK);
    __builtin_ei();
    CHECK(committed == CONS32_DEVICE_OK && submitted == CONS32_DEVICE_OK);
    CHECK(*COMMIT_SEQ == seq + 2u && (*GFX_CONTROL & 1u) == 0);
    OK(gfx_present(NULL));
    CHECK(*COMMIT_SEQ == seq + 3u && LIST[1] == 0x350000C0u && SLOT(192)[7] == LATER);
    CHECK(SLOT(192)[3] == ((300u << 16) | 40u) && LIST[3] == 0x350000C2u && LIST[4] == JUMP_512);
    return 0;
}

/* The entries are one store, and the last of these names the bitmap: a new queue and the
 * bitmap's free wait until every entry is in a batch, and are busy where they cannot wait. */
static int32_t drained(void)
{
    uint32_t seq = *COMMIT_SEQ;

    CHECK(long_queue(CONS32_GFX_AT_VBLANK) == 0);
    CHECK(*COMMIT_SEQ == seq + 1u);
    __builtin_di();
    int32_t begin = gfx_queue_begin();
    int32_t release = gfx_bitmap_free(tile);
    __builtin_ei();
    CHECK(begin == CONS32_DEVICE_BUSY && release == CONS32_DEVICE_BUSY);
    OK(gfx_queue_begin());
    CHECK(*COMMIT_SEQ == seq + 1u && LIST[33] == 0x330000E0u && SLOT(224)[0] == 3u);
    OK(gfx_queue_submit(0));
    CHECK(*COMMIT_SEQ == seq + 1u);
    OK(gfx_bitmap_free(tile));
    CHECK(*COMMIT_SEQ == seq + 2u && gfx2_published(seq + 2u));
    return 0;
}

int32_t session_queue(void)
{
    static int32_t (*const tests[])(void) = {records, busy_submit, spread_flush, spread_wait,
                                             first_commit, drained};

    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    OK(gfx_bitmap_alloc(8, 8, &tile));
    OK(gfx_bitmap_alloc(1, 8, &mask));
    for (uint32_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int32_t result = tests[i]();
        if (result != 0) {
            return result;
        }
    }
    OK(gfx_close());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
