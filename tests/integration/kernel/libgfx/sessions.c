/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

static void sibling(void)
{
    if (gfx_open(CONS32_GFX_DIRECT_640, 0) != CONS32_DEVICE_BUSY ||
        gfx_pixel(0, 0, 1) != CONS32_DEVICE_INVALID ||
        gfx_close_begin() != CONS32_DEVICE_INVALID) {
        TaskExit(2);
    }
    TaskExit(17);
}

static int32_t damage_pages(void)
{
    Cons32GfxRect areas[CONS32_GFX_DAMAGE_LIMIT];
    uint32_t count = 99, generation = 99;
    CHECK(gfx_damage_read(areas, 0, &count, &generation) == CONS32_DEVICE_NO_SPACE);
    CHECK(count == 99 && generation == 99);
    CHECK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &count) == CONS32_DEVICE_INVALID);
    CHECK(count == 99);
    OK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &generation));
    CHECK(count == 1 && areas[0].width == 1024u && areas[0].height == 768u);
    OK(gfx_damage_ack(generation));
    CHECK(gfx_damage_ack(generation) == CONS32_DEVICE_CONFLICT);

    OK(gfx_fill(0, 0, 32, 32, 31));
    V1(PIXEL_1024(31, 31) == 31);
    uint32_t fence;
    uint32_t before = probe_v1() ? *CONS32_RASTER_FLIPS_1024 : 0;
    OK(gfx_present(&fence));
    /* Under the V2 driver the fence is the session's count of presents, from 1. */
    V1(fence == before + 1u && PIXEL_1024(31, 31) != 31);
    CHECK(probe_v1() || fence == 1u);

    OK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &generation));
    CHECK(count == 1 && areas[0].width == 1024u);
    OK(gfx_damage_ack(generation));
    Cons32GfxRect mark = {10, 20, 4, 5};
    OK(gfx_damage_add(&mark));
    CHECK(gfx_damage_ack(generation) == CONS32_DEVICE_CONFLICT);
    OK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &generation));
    CHECK(count == 1 && areas[0].x == 10 && areas[0].y == 20);
    OK(gfx_damage_ack(generation));
    OK(gfx_present(&fence));
    V1(PIXEL_1024(31, 31) == 31);
    CHECK(probe_v1() || fence == 2u);
    OK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &generation));
    CHECK(count == 1 && areas[0].width == 4 && areas[0].height == 5);
    return 0;
}

/* Under the V2 driver a fill is recorded at once, and the admitted operation that the close
 * finds is a present whose frame has been committed. */
static int32_t close_while_busy_v2(void)
{
    Cons32DeviceStatus progress;

    OK(gfx_fill_begin(0, 0, 1024, 768, 29));
    CHECK(gfx_present_begin() == CONS32_DEVICE_PENDING);
    CHECK(gfx_fill(0, 0, 1, 1, 1) == CONS32_DEVICE_BUSY);
    CHECK(gfx_close_begin() == CONS32_DEVICE_PENDING);
    CHECK(gfx_close_begin() == CONS32_DEVICE_BUSY);
    do {
        progress = gfx_step(0, 0, 0);
        if (progress == CONS32_DEVICE_PENDING) {
            TaskYield();
        }
    } while (progress == CONS32_DEVICE_PENDING);
    CHECK(progress == CONS32_DEVICE_OK);
    return 0;
}

static int32_t close_while_busy(void)
{
    if (!probe_v1()) {
        return close_while_busy_v2();
    }
    uint32_t before = *CONS32_RASTER_FLIPS_1024;
    CHECK(gfx_fill_begin(0, 0, 1024, 768, 29) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(0, 0, 0) == CONS32_DEVICE_PENDING);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0);
    *CONS32_RASTER_FLIP = CONS32_BUFFER_1024;
    CHECK((*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_PENDING(CONS32_BUFFER_1024)) != 0);
    CHECK(gfx_close_begin() == CONS32_DEVICE_PENDING);
    CHECK((*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_PENDING(CONS32_BUFFER_1024)) == 0);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0);

    Cons32DeviceStatus progress;
    do {
        progress = gfx_step(0, 0, 0);
        if (progress == CONS32_DEVICE_PENDING) {
            TaskYield();
        }
    } while (progress == CONS32_DEVICE_PENDING);
    CHECK(progress == CONS32_DEVICE_OK);
    CHECK(*CONS32_RASTER_FLIPS_1024 == before);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0);
    return 0;
}

static int32_t cancel_external_flip(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_TEXT_OVERLAY));
    CHECK(*CONS32_MODE == 2);
    CHECK(gfx_present_begin() == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(0, 0, 0) == CONS32_DEVICE_PENDING);
    *CONS32_GRAPHICS_RELEASE = 1;
    CHECK(gfx_step(0, 0, 0) == CONS32_DEVICE_CONFLICT);
    OK(gfx_close());
    return 0;
}

/* LIBGFX v3's caps on the V1 driver: tile RAM and maps, no output buffers, VRAM or heap. The V2
 * driver's sizes are the machine's, which the V2 session probe checks. */
static int32_t caps_v1(void)
{
    uint32_t words[9] = {9, 9, 9, 9, 9, 9, 9, 9, 9};
    Cons32GfxCaps *caps = (Cons32GfxCaps *)words;
    CHECK(gfx_caps(NULL) == CONS32_DEVICE_INVALID);
    CHECK(gfx_caps((Cons32GfxCaps *)((uint8_t *)words + 2)) == CONS32_DEVICE_INVALID);
    CHECK(words[0] == 9 && words[1] == 9);
    OK(gfx_caps(caps));
    if (caps->driver == CONS32_GFX_DRIVER_V2) {
        CHECK(caps->vram >= 16777216u && caps->tram_output >= 32768u && words[8] == 9);
        return 0;
    }
    CHECK(caps->driver == CONS32_GFX_DRIVER_V1 && caps->tram_input == 262144u &&
          caps->tram_map == 65536u && caps->tram_output == 0 && caps->vram == 0);
    CHECK(caps->asset_free == 0 && caps->reserved[0] == 0 && caps->reserved[1] == 0);
    CHECK(words[8] == 9);
    return 0;
}

/* LIBGFX v3's frame calls on the V1 driver (ruling L15): the drawing is already done, a fence is
 * the FRAME count at the flush, and a flush with the flip flag is a present begun. */
static int32_t frame_calls_v1(void)
{
    uint32_t words[13] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9};
    Cons32GfxFrame *frame = (Cons32GfxFrame *)words;
    uint32_t fence = 0;

    CHECK(gfx_frame_status(frame) == CONS32_DEVICE_INVALID && words[0] == 9);
    OK(gfx_open(CONS32_GFX_DEFAULT, 0));
    CHECK(gfx_frame_status(NULL) == CONS32_DEVICE_INVALID);
    OK(gfx_frame_status(frame));
    CHECK(frame->state == 0 && frame->cost == 0 && frame->remaining == 0 && frame->deferred == 0);
    CHECK(frame->streamed == 0 && frame->reserved == 0 && words[12] == 9);

    OK(gfx_wait_frame(NULL));
    OK(gfx_flush(0, &fence));
    CHECK(fence == *CONS32_VIDEO_FRAME && gfx_flush(2, &fence) == CONS32_DEVICE_INVALID);
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0));
    CHECK(gfx_frame_wait(fence + 1u, CONS32_GFX_FRAME_STARTED, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_wait(fence, 3, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0) == CONS32_DEVICE_PENDING);
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    CHECK(*CONS32_VIDEO_FRAME == fence + 1u);

    /* The flush and the wait for publication are together gfx_present. */
    uint32_t flips = *CONS32_RASTER_FLIPS_1024;
    OK(gfx_fill(0, 0, 8, 8, 33));
    OK(gfx_flush(CONS32_GFX_FLIP, &fence));
    CHECK(gfx_fill(0, 0, 8, 8, 34) == CONS32_DEVICE_BUSY);
    CHECK(gfx_flush(CONS32_GFX_FLIP, &fence) == CONS32_DEVICE_BUSY);
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0));
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    CHECK(*CONS32_RASTER_FLIPS_1024 == flips + 1u && PIXEL_1024(7, 7) != 33);
    OK(gfx_fill(0, 0, 8, 8, 34));
    OK(gfx_frame_status(frame));
    CHECK(frame->issued == fence && frame->started == fence && frame->published == fence);
    OK(gfx_close());
    return 0;
}

int32_t probe_sessions(void)
{
    Cons32GfxCaps closed;
    if (!probe_selected("sessions")) {
        return 0;
    }
    CHECK(gfx_caps(&closed) == CONS32_DEVICE_INVALID);
    uint32_t original_mode = *CONS32_MODE, original_raster = *CONS32_VIDEO_RASTER;
    CHECK(gfx_open(CONS32_GFX_DEFAULT, CONS32_GFX_TEXT_OVERLAY) == CONS32_DEVICE_INVALID);
    CHECK(*CONS32_MODE == original_mode);
    __builtin_di();
    int32_t irq_status = gfx_open_begin(CONS32_GFX_DEFAULT, 0);
    uint32_t enabled = __builtin_rdctx(7);
    __builtin_ei();
    CHECK(irq_status == CONS32_DEVICE_BUSY && enabled == 0);
    OK(gfx_open(CONS32_GFX_DEFAULT, 0));
    int32_t v1 = probe_v1();
    CHECK(*CONS32_VIDEO_RASTER == 1);
    V1(*CONS32_RASTER_BUFFER_CONTROL == CONS32_BUFFER_1024);
    int32_t result = caps_v1();
    if (result) {
        return result;
    }
    int32_t task = TaskSpawnFn(sibling, "gfx-sibling", 1, 0);
    CHECK(task > 0 && TaskWait(task) == 17);
    result = damage_pages();
    if (result) {
        return result;
    }
    result = close_while_busy();
    if (result) {
        return result;
    }
    CHECK(*CONS32_MODE == original_mode && *CONS32_VIDEO_RASTER == original_raster);
    CHECK(gfx_caps(&closed) == CONS32_DEVICE_INVALID);
    /* The V2 driver's frame calls are the V2 core probe's (libgfx-v2/core_frames.c). */
    result = v1 ? frame_calls_v1() : 0;
    if (result) {
        return result;
    }
    return cancel_external_flip();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
