/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define HANDLE_SLOT_BITS 5u
#define HANDLE_GENERATION_MAX 0xffffffu

static GfxBitmap *bitmap(uint32_t handle)
{
    GfxBitmap *entry = &gfx_state.bitmaps[handle & (GFX_BITMAP_LIMIT - 1u)];
    return handle && entry->handle == handle ? entry : NULL;
}

bool gfx_surface(uint32_t handle, GfxSurface *surface)
{
    if (handle == CONS32_GFX_RASTER) {
        *surface = gfx_raster_surface();
        return true;
    }
    const GfxBitmap *entry = bitmap(handle);
    if (!entry) {
        return false;
    }
    /* A pane session's bitmap is a heap block, whose address the entry keeps as its offset. */
    surface->base = (gfx_state.pane ? 0u : (uint32_t)CONS32_BLIT_SCRATCH) + entry->offset;
    surface->stride = entry->stride;
    surface->width = entry->width;
    surface->height = entry->height;
    surface->raster = false;
    return true;
}

static uint32_t first_fit(uint32_t size)
{
    uint32_t start = GFX_TEXT_AREA;
    while (size <= GFX_SCRATCH_BYTES - start) {
        uint32_t next = start;
        for (uint32_t i = 0; i < GFX_BITMAP_LIMIT; ++i) {
            const GfxBitmap *entry = &gfx_state.bitmaps[i];
            if (entry->handle && start < entry->offset + entry->size &&
                entry->offset < start + size && entry->offset + entry->size > next) {
                next = entry->offset + entry->size;
            }
        }
        if (next == start) {
            return start;
        }
        start = next;
    }
    return 0;
}

Cons32DeviceStatus gfx_bitmap_alloc(uint32_t width, uint32_t height, uint32_t *handle)
{
    if (!gfx_word_pointer(handle) || width == 0 || width > 1024u ||
        height == 0 || height > 768u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return GFX2_UNPORTED;
    }

    uint32_t slot = 0;
    while (slot < GFX_BITMAP_LIMIT && gfx_state.bitmaps[slot].handle != 0) {
        ++slot;
    }
    if (slot == GFX_BITMAP_LIMIT || gfx_state.bitmap_generation == HANDLE_GENERATION_MAX) {
        return CONS32_DEVICE_NO_SPACE;
    }
    uint32_t stride = (width + 3u) & ~3u;
    uint32_t size = stride * height;
    uint32_t start = gfx_state.pane ? gfx_pane_memory(size) : first_fit(size);
    if (start == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }

    uint32_t name = (++gfx_state.bitmap_generation << HANDLE_SLOT_BITS) | slot;
    GfxBitmap *entry = &gfx_state.bitmaps[slot];
    entry->offset = start;
    entry->size = size;
    entry->width = width;
    entry->height = height;
    entry->stride = stride;
    entry->handle = name;
    *handle = name;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_bitmap_free(uint32_t handle)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return GFX2_UNPORTED;
    }
    GfxBitmap *entry = bitmap(handle);
    if (!entry) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        gfx_pane_release(entry);
        return CONS32_DEVICE_OK;
    }
    uint32_t enabled = gfx_irq_save();
    bool busy = gfx_blitter_busy();
    if (!busy) {
        entry->handle = 0;
    }
    gfx_irq_restore(enabled);
    return busy ? CONS32_DEVICE_BUSY : CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_bitmap_upload_begin(uint32_t handle, uint32_t length, uint32_t stride)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return GFX2_UNPORTED;
    }
    const GfxBitmap *entry = bitmap(handle);
    if (!entry || stride < entry->width || length < entry->width ||
        entry->height - 1u > (length - entry->width) / stride) {
        return CONS32_DEVICE_INVALID;
    }
    gfx_job_begin(GFX_UPLOAD);
    gfx_surface(handle, &gfx_state.job.destination);
    gfx_state.job.stride = stride;
    return CONS32_DEVICE_PENDING;
}

uint32_t gfx_upload_length(void)
{
    const GfxJob *job = &gfx_state.job;
    uint32_t pixels = job->destination.width - job->column;
    return pixels > GFX_BATCH ? GFX_BATCH : pixels;
}

uint32_t gfx_upload_offset(void)
{
    return gfx_state.job.row * gfx_state.job.stride + gfx_state.job.column;
}

#if !__CONS32_PROFILE__
static void upload_row(uint32_t address, const uint8_t *slice, uint32_t length)
{
    while (length && (address & 3u)) {
        *(volatile uint8_t *)address++ = *slice++;
        --length;
    }
    while (length >= 4u) {
        uint32_t word = (uint32_t)slice[0] | ((uint32_t)slice[1] << 8) |
                        ((uint32_t)slice[2] << 16) | ((uint32_t)slice[3] << 24);
        *(volatile uint32_t *)address = word;
        address += 4u;
        slice += 4;
        length -= 4u;
    }
    while (length) {
        *(volatile uint8_t *)address++ = *slice++;
        --length;
    }
}

#endif

Cons32DeviceStatus gfx_upload_step(const uint8_t *slice)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = gfx_guard(false);
    if (status == CONS32_DEVICE_OK) {
        GfxJob *job = &gfx_state.job;
        uint32_t length = gfx_upload_length();
        uint32_t address = job->destination.base + job->row * job->destination.stride + job->column;
#if __CONS32_PROFILE__
        status = gfx_copy_bytes((volatile uint8_t *)address, slice, length);
        if (status != CONS32_DEVICE_OK) {
            gfx_irq_restore(enabled);
            return status;
        }
#else
        upload_row(address, slice, length);
#endif
        job->column += length;
        if (job->column == job->destination.width) {
            job->column = 0;
            ++job->row;
        }
        status = job->row == job->destination.height ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_bitmap_upload(uint32_t handle, const uint8_t *bytes,
                                     uint32_t length, uint32_t stride)
{
    if (!gfx_input_pointer(bytes, length)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_bitmap_upload_begin(handle, length, stride);
    return status == CONS32_DEVICE_PENDING ? gfx_run(bytes, NULL) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
