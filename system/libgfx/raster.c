/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

Cons32DeviceStatus gfx_clip(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    if (!gfx_area_valid(x, y, width, height)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    GfxBox area = gfx_box(x, y, width, height);
    GfxBox whole = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    gfx_state.clip = gfx_intersect(&area, &whole);
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus rectangle(uint32_t kind, int32_t x, int32_t y,
                                     uint32_t width, uint32_t height, uint32_t color)
{
    if (!gfx_area_valid(x, y, width, height) || color > 255u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    GfxBox original = gfx_box(x, y, width, height);
    GfxBox clipped = gfx_intersect(&original, &gfx_state.clip);
    if (gfx_empty(&clipped)) {
        return CONS32_DEVICE_OK;
    }
    if (gfx_state.pane) {
        return kind == GFX_FILL ? gfx_pane_fill(&clipped, color)
                                : gfx_pane_rect(&original, &clipped, color);
    }
    if (GFX_V2()) {
        return gfx2_rectangle_begin(kind, &original, &clipped, color);
    }
    gfx_job_begin(kind);
    gfx_state.job.bounds = clipped;
    gfx_state.job.original = original;
    gfx_state.job.color = color;
    return CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx_fill_begin(int32_t x, int32_t y, uint32_t width, uint32_t height,
                                  uint32_t color)
{
    return rectangle(GFX_FILL, x, y, width, height, color);
}

Cons32DeviceStatus gfx_rect_begin(int32_t x, int32_t y, uint32_t width, uint32_t height,
                                  uint32_t color)
{
    return rectangle(GFX_RECT, x, y, width, height, color);
}

uint32_t gfx_pixel_address(int32_t x, int32_t y)
{
    return gfx_state.raster_base + (uint32_t)y * gfx_state.width + (uint32_t)x;
}

void gfx_span(uint32_t address, uint32_t width, uint32_t color)
{
    if (gfx_state.logic != CONS32_GFX_REPLACE) {
        gfx_span_logic(address, width, color);
        return;
    }
    while (width && (address & 3u)) {
        *(volatile uint8_t *)address++ = (uint8_t)color;
        --width;
    }
    uint32_t word = color * 0x01010101u;
    while (width >= 4u) {
        *(volatile uint32_t *)address = word;
        address += 4u;
        width -= 4u;
    }
    while (width) {
        *(volatile uint8_t *)address++ = (uint8_t)color;
        --width;
    }
}

static uint32_t raster_span(GfxJob *job)
{
    uint32_t width = (uint32_t)(job->bounds.right - job->bounds.left);
    uint32_t pixels = width - job->column;
    if (pixels > GFX_BATCH) {
        pixels = GFX_BATCH;
    }
    int32_t x = job->bounds.left + (int32_t)job->column;
    int32_t y = job->bounds.top + (int32_t)job->row;
    gfx_span(gfx_pixel_address(x, y), pixels, job->color);
    job->column += pixels;
    return width;
}

Cons32DeviceStatus gfx_fill_batch(void)
{
    GfxJob *job = &gfx_state.job;
    uint32_t width = (uint32_t)(job->bounds.right - job->bounds.left);
    uint32_t height = (uint32_t)(job->bounds.bottom - job->bounds.top);
    if (job->admitted) {
        return gfx_band_done(width, height, 1u);
    }

    if (gfx_state.route && (gfx_state.logic != 0 || width * height >= GFX_BLIT_FILL_THRESHOLD)) {
        uint32_t rows = gfx_band_rows(width, height - job->row, 1u);
        GfxSurface surface = gfx_raster_surface();
        GfxOperand destination = gfx_operand(&surface, job->bounds.left,
                                             job->bounds.top + (int32_t)job->row);
        return gfx_issue_blit(CONS32_BLIT_FILL, NULL, &destination, CONS32_PACK_XY(width, rows),
                              job->color);
    }

    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    raster_span(job);
    if (job->column == width) {
        job->column = 0;
        ++job->row;
    }
    return job->row == height ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus rectangle_step(GfxJob *job)
{
    int32_t y = job->bounds.top + (int32_t)job->row;
    if (y == job->original.top || y == job->original.bottom - 1) {
        uint32_t width = raster_span(job);
        if (job->column < width) {
            return CONS32_DEVICE_PENDING;
        }
        job->column = 0;
    } else {
        int32_t left = job->original.left;
        int32_t right = job->original.right - 1;
        if (left >= job->bounds.left && left < job->bounds.right) {
            gfx_plot(gfx_pixel_address(left, y), job->color);
        }
        if (right != left && right >= job->bounds.left && right < job->bounds.right) {
            gfx_plot(gfx_pixel_address(right, y), job->color);
        }
    }
    ++job->row;
    return y + 1 == job->bounds.bottom ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx_raster_step(void)
{
    if (GFX_V2()) {
        return gfx2_raster_step();
    }
    uint32_t enabled = gfx_irq_save();
    GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status;
    if (job->kind == GFX_FILL) {
        status = gfx_fill_batch();
    } else if (job->kind == GFX_LINE) {
        status = gfx_line_step();
    } else {
        status = gfx_guard(false);
        if (status == CONS32_DEVICE_OK) {
            status = rectangle_step(job);
        }
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_rect(int32_t x, int32_t y, uint32_t width, uint32_t height, uint32_t color)
{
    Cons32DeviceStatus status = gfx_rect_begin(x, y, width, height, color);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

Cons32DeviceStatus gfx_pixel(int32_t x, int32_t y, uint32_t color)
{
    return gfx_fill(x, y, 1u, 1u, color);
}

Cons32DeviceStatus gfx_hline(int32_t x, int32_t y, uint32_t width, uint32_t color)
{
    return gfx_fill(x, y, width, 1u, color);
}

Cons32DeviceStatus gfx_vline(int32_t x, int32_t y, uint32_t height, uint32_t color)
{
    return gfx_fill(x, y, 1u, height, color);
}

Cons32DeviceStatus gfx_palette_set(uint32_t index, uint32_t rgb)
{
    if (index > 255u || rgb > 0xffffffu) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status == CONS32_DEVICE_OK && gfx_state.pane) {
        return gfx_pane_palette_set(index, rgb);
    }
    if (status == CONS32_DEVICE_OK) {
        uint32_t enabled = gfx_irq_save();
#if __CONS32_PROFILE__
        status = gfx_write_word(&CONS32_PALETTE[index], rgb);
#else
        CONS32_PALETTE[index] = rgb;
#endif
        gfx_irq_restore(enabled);
    }
    return status;
}

Cons32DeviceStatus gfx_palette_get(uint32_t index, uint32_t *rgb)
{
    if (index > 255u || !gfx_word_pointer(rgb)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status == CONS32_DEVICE_OK) {
        uint32_t enabled = gfx_irq_save();
#if __CONS32_PROFILE__
        status = gfx_read_word(&CONS32_PALETTE[index], rgb);
#else
        *rgb = CONS32_PALETTE[index];
#endif
        gfx_irq_restore(enabled);
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
