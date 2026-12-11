/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Bitmaps under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver). bitmap.c
 * allocates them, by V1's arithmetic, from the bitmap heap in VRAM (ruling L8), and an entry's
 * offset is its VRAM address. A batch names a bitmap through a surface, so an upload to it, or
 * its free, must not overtake the transfers recorded before: the batch is flushed first, and the
 * device then locks the bitmap's pages until that frame is published. */

#define HEAP_BASE 0x500000u
#define HEAP_BYTES 0x100000u
#define NO_LIMIT 0xffffffffu

uint32_t gfx2_heap_base(void)
{
    return HEAP_BASE;
}

uint32_t gfx2_heap_bytes(void)
{
    return HEAP_BYTES;
}

/* Flushes the batch if it names the bitmap at `base`. */
static Cons32DeviceStatus flush_named(uint32_t base, bool sleeps)
{
    return gfx2_batch_names(base) ? gfx2_flush_full(sleeps) : CONS32_DEVICE_OK;
}

/* gfx_bitmap_free: OK once neither the batch nor a frame in flight names the bitmap, after a
 * flush and a wait for publication. CONS32_DEVICE_BUSY where the caller cannot wait. A commit
 * that was discarded names nothing any more. */
Cons32DeviceStatus gfx2_bitmap_idle(uint32_t base)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    uint32_t stamp;
    Cons32DeviceStatus status = flush_named(base, true);

    if (status == CONS32_DEVICE_OK && gfx2_flight_names(base, &stamp) &&
        gfx2_wait(stamp, CONS32_GFX_FRAME_PUBLISHED, sleeps ? NO_LIMIT : 0) ==
            CONS32_DEVICE_PENDING) {
        status = CONS32_DEVICE_BUSY;
    }
    return status;
}

/* gfx_bitmap_upload_begin after its checks: an operation that takes the rows in slices, as the
 * V1 driver's does (bitmap.c gives the slices). */
Cons32DeviceStatus gfx2_bitmap_upload_begin(uint32_t handle, uint32_t stride)
{
    gfx_job_begin(GFX_UPLOAD);
    gfx_surface(handle, &gfx_state.job.destination);
    gfx_state.job.stride = stride;
    return CONS32_DEVICE_PENDING;
}

/* gfx_bitmap_upload: the operation just begun, done at once. The rows go as they lie in RAM
 * when the caller's stride is the bitmap's, and are packed otherwise, each padded with zero
 * bytes to the bitmap's stride. */
Cons32DeviceStatus gfx2_bitmap_upload(const uint8_t *bytes)
{
    GfxJob *job = &gfx_state.job;
    GfxSurface target = job->destination;
    uint32_t stride = job->stride;

    job->kind = GFX_NONE;
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    Cons32DeviceStatus status = flush_named(target.base, true);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    return gfx2_upload_rows(target.base, bytes, stride, target.width, target.height,
                            target.stride);
}

/* One slice of at most GFX_BATCH bytes: packed, and sent as a chunk when the buffer cannot take
 * another slice or the bitmap ends. A step never sleeps, so a window that is busy, or a bitmap
 * that a frame in flight locks, ends the operation with CONS32_DEVICE_BUSY and the chunk
 * unwritten (libgfx-v3 "What callers observe", item 7). */
Cons32DeviceStatus gfx2_bitmap_upload_step(const uint8_t *slice)
{
    GfxJob *job = &gfx_state.job;
    const GfxSurface *target = &job->destination;
    uint32_t length = gfx_upload_length();

    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (job->phase == 0) {
        Cons32DeviceStatus status = flush_named(target->base, false);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        gfx2_pack_begin(target->base);
        job->phase = 1;
    }
    job->column += length;
    bool row_ends = job->column == target->width;
    gfx2_pack_add(slice, length, row_ends ? target->stride - target->width : 0u);
    if (row_ends) {
        job->column = 0;
        ++job->row;
    }
    bool last = job->row == target->height;
    if (last || gfx2_pack_room() < GFX_BATCH + 3u) {
        Cons32DeviceStatus status = gfx2_pack_send(false);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    return last ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
