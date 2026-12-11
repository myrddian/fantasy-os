/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

static GfxBox surface_box(const GfxSurface *surface)
{
    return gfx_box(0, 0, surface->width, surface->height);
}

static GfxBox clipped_destination(const GfxSurface *source, const GfxSurface *destination,
                                  const Cons32GfxBlit *request)
{
    GfxBox box = gfx_box(request->destination_x, request->destination_y,
                         request->width, request->height);
    GfxBox limit = surface_box(destination);
    box = gfx_intersect(&box, &limit);
    if (destination->raster) {
        box = gfx_intersect(&box, &gfx_state.clip);
    }

    GfxBox peer = gfx_box(request->destination_x - request->source_x,
                          request->destination_y - request->source_y,
                          source->width, source->height);
    return gfx_intersect(&box, &peer);
}

/* Resolves both handles and clips the request, giving the source point of the box's corner. */
bool gfx_blit_clip(const Cons32GfxBlit *request, GfxSurface *source, GfxSurface *destination,
                   GfxBox *box, int32_t *source_x, int32_t *source_y)
{
    if (!gfx_surface(request->source, source) || !gfx_surface(request->destination, destination)) {
        return false;
    }
    *box = clipped_destination(source, destination, request);
    *source_x = request->source_x + box->left - request->destination_x;
    *source_y = request->source_y + box->top - request->destination_y;
    return true;
}

Cons32DeviceStatus gfx_blit_begin(const Cons32GfxBlit *request, uint32_t keyed)
{
    if (!gfx_word_buffer(request, sizeof(*request)) || keyed > 1u ||
        !gfx_coordinates(request->source_x, request->source_y) ||
        !gfx_area_valid(request->destination_x, request->destination_y, request->width,
                        request->height) || (keyed && request->key > 255u)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return GFX2_UNPORTED;
    }

    GfxSurface source, destination;
    GfxBox box;
    int32_t source_x, source_y;
    if (!gfx_blit_clip(request, &source, &destination, &box, &source_x, &source_y)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_empty(&box)) {
        return CONS32_DEVICE_OK;
    }
    if (gfx_state.pane) {
        return gfx_pane_blit(&source, &destination, &box, source_x, source_y, keyed != 0,
                             request->key);
    }

    gfx_job_begin(GFX_BLIT);
    GfxJob *job = &gfx_state.job;
    job->bounds = box;
    job->source = source;
    job->destination = destination;
    job->source_x = source_x;
    job->source_y = source_y;
    job->color = keyed ? request->key : 0u;
    job->keyed = keyed != 0;
    job->reverse = source.base == destination.base &&
                   (box.top > job->source_y || (box.top == job->source_y && box.left > job->source_x));
    return CONS32_DEVICE_PENDING;
}

static uint32_t address(const GfxSurface *surface, int32_t x, int32_t y)
{
    return surface->base + (uint32_t)y * surface->stride + (uint32_t)x;
}

static void copy_pixels(uint32_t source, uint32_t destination, uint32_t count, const GfxJob *job)
{
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t offset = job->reverse ? count - 1u - i : i;
        uint8_t value = *(const volatile uint8_t *)(source + offset);
        if (!job->keyed || value != job->color) {
            gfx_plot(destination + offset, value);
        }
    }
}

static Cons32DeviceStatus cpu_copy(GfxJob *job, uint32_t width, uint32_t height)
{
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    uint32_t length = width - job->column;
    if (length > GFX_BATCH) {
        length = GFX_BATCH;
    }
    uint32_t x = job->reverse ? width - job->column - length : job->column;
    uint32_t y = job->reverse ? height - 1u - job->row : job->row;
    uint32_t source = address(&job->source, job->source_x + (int32_t)x, job->source_y + (int32_t)y);
    uint32_t destination = address(&job->destination, job->bounds.left + (int32_t)x,
                                   job->bounds.top + (int32_t)y);
    copy_pixels(source, destination, length, job);
    job->column += length;
    if (job->column == width) {
        job->column = 0;
        ++job->row;
    }
    return job->row == height ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

/* The rows of the next band, whose BLIT_EDGES = 32 + 8 × H + 2 × T stays within GFX_BAND_EDGES
 * (spec/devices/mmio-v5.md#admission-and-timing). A row of width W needs at most
 * ceil((1 + W) / 2) transfers per operand at any byte offset, so a full 1024-pixel copy band is
 * 15 rows, 30,932 edges at most, and a fill band 31 rows. In a logic mode the destination counts
 * twice: a copy band is 10 rows and a fill band 15. */
uint32_t gfx_band_rows(uint32_t width, uint32_t remaining, uint32_t operands)
{
    /* A logic mode reads each destination transfer before it writes it (peripherals v11). */
    uint32_t transfers = operands + (gfx_state.logic != 0 ? 1u : 0u);
    return gfx_band_rows_of(8u + 2u * transfers * gfx_row_transfers(width), remaining);
}

/* A band retired: the job ends after the last band, or after this one once cancelled. */
Cons32DeviceStatus gfx_band_done(uint32_t width, uint32_t height, uint32_t operands)
{
    GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    job->row += gfx_band_rows(width, height - job->row, operands);
    job->admitted = false;
    return job->cancel || job->row == height ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

/* Bands run bottom-up for a reverse copy, so no band overwrites rows a later band reads. */
static Cons32DeviceStatus blit_locked(GfxJob *job)
{
    uint32_t width = (uint32_t)(job->bounds.right - job->bounds.left);
    uint32_t height = (uint32_t)(job->bounds.bottom - job->bounds.top);
    if (job->admitted) {
        return gfx_band_done(width, height, 2u);
    }
    if (gfx_state.route == 0 && (job->source.raster || job->destination.raster)) {
        return cpu_copy(job, width, height);
    }

    uint32_t rows = gfx_band_rows(width, height - job->row, 2u);
    int32_t top = (int32_t)(job->reverse ? height - job->row - rows : job->row);
    GfxOperand source = gfx_operand(&job->source, job->source_x, job->source_y + top);
    GfxOperand destination = gfx_operand(&job->destination, job->bounds.left, job->bounds.top + top);
    uint32_t operation = job->keyed ? CONS32_BLIT_COLOR_KEY : CONS32_BLIT_COPY;
    return gfx_issue_blit(operation, &source, &destination, CONS32_PACK_XY(width, rows), job->color);
}

Cons32DeviceStatus gfx_blit_step(void)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = blit_locked(&gfx_state.job);
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_blit(const Cons32GfxBlit *request)
{
    Cons32DeviceStatus status = gfx_blit_begin(request, 0);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

Cons32DeviceStatus gfx_blit_key(const Cons32GfxBlit *request)
{
    Cons32DeviceStatus status = gfx_blit_begin(request, 1);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
