/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Blitter v2 for the synchronous calls (spec/abi/libgfx-v1.md#blitter-v2): the session's logic
 * mode, band arithmetic that counts its doubled destination, and expand. */

Cons32DeviceStatus gfx_blit_mode(uint32_t logic)
{
    if (logic > CONS32_GFX_OR) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status == CONS32_DEVICE_OK) {
        gfx_state.logic = logic;
    }
    return status;
}

/* The transfers of a row of `bytes` bytes at any byte offset: ceil((1 + W) / 2). */
uint32_t gfx_row_transfers(uint32_t bytes)
{
    return (bytes + 2u) / 2u;
}

/* The rows of a band whose BLIT_EDGES = 32 + H × row_edges stays within GFX_BAND_EDGES. */
uint32_t gfx_band_rows_of(uint32_t row_edges, uint32_t remaining)
{
    uint32_t rows = (GFX_BAND_EDGES - 32u) / row_edges;
    return rows < remaining ? rows : remaining;
}

Cons32DeviceStatus gfx_issue_command(const GfxCommand *command)
{
    Cons32DeviceStatus status;
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_start_command(command);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

Cons32DeviceStatus gfx_drain(void)
{
    Cons32DeviceStatus status;
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_guard(false);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

void gfx_expand_pixels(const GfxExpand *e, int32_t y, uint32_t u, uint32_t count)
{
    uint32_t row = e->source.base + (uint32_t)(e->row + y - e->box.top) * e->source.stride;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t bit = (uint32_t)e->column + u + i;
        uint32_t set = (*(const volatile uint8_t *)(row + (bit >> 3)) >> (7u - (bit & 7u))) & 1u;
        if (set == 0 && e->bg == CONS32_GFX_TRANSPARENT) {
            continue;
        }
        gfx_plot(gfx_pixel_address(e->box.left + (int32_t)(u + i), y), set ? e->fg : e->bg);
    }
}

static Cons32DeviceStatus expand_scalar(const GfxExpand *e)
{
    uint32_t width = (uint32_t)(e->box.right - e->box.left);
    for (int32_t y = e->box.top; y < e->box.bottom; ++y) {
        for (uint32_t u = 0; u < width;) {
            uint32_t count = width - u > GFX_BATCH ? GFX_BATCH : width - u;
            uint32_t enabled = gfx_irq_save();
            Cons32DeviceStatus status = gfx_guard(false);
            if (status == CONS32_DEVICE_OK) {
                gfx_expand_pixels(e, y, u, count);
                u += count;
            }
            gfx_irq_restore(enabled);
            if (status == CONS32_DEVICE_PENDING && enabled != 0) {
                gfx_wait(gfx_state.job.wait);
            }
            if (status < 0) {
                return status;
            }
        }
    }
    return CONS32_DEVICE_OK;
}

/* The Blitter expands from the source byte of the first kept column. A shift within that byte
 * comes only from the page's own left edge, so a shifted command starts s columns left of the
 * page. Each band is a command of at most GFX_BAND_EDGES. */
bool gfx_expand_hardware(const GfxExpand *e)
{
    return gfx_state.route != 0 && ((e->column & 7) == 0 || e->box.left == 0);
}

/* The command for the band from `row` of the clipped box, and its rows. */
uint32_t gfx_expand_band(const GfxExpand *e, uint32_t row, GfxCommand *command)
{
    int32_t shift = e->column & 7;
    int32_t left = e->box.left - shift;
    uint32_t kept = (uint32_t)(e->box.right - e->box.left);
    uint32_t bytes = ((uint32_t)shift + kept + 7u) / 8u;
    uint32_t destination = gfx_state.logic != 0 ? 2u : 1u;
    uint32_t row_edges =
        8u + 2u * (gfx_row_transfers(bytes) + destination * gfx_row_transfers(kept));
    uint32_t rows = gfx_band_rows_of(row_edges, (uint32_t)(e->box.bottom - e->box.top) - row);
    uint32_t base = e->source.base + ((uint32_t)e->row + row) * e->source.stride +
                    (uint32_t)(e->column >> 3);
    GfxSurface raster = gfx_raster_surface();

    command->source.base = base;
    command->source.xy = 0;
    command->source.stride = e->source.stride;
    command->destination = gfx_operand(&raster, left, e->box.top + (int32_t)row);
    command->size = CONS32_PACK_XY((uint32_t)(e->box.right - left), rows);
    command->color = e->fg;
    command->mode = gfx_state.logic | CONS32_BLIT_BACKGROUND(e->bg & 255u) |
                    (e->bg == CONS32_GFX_TRANSPARENT ? CONS32_BLIT_TRANSPARENT : 0u);
    command->end = 0;
    command->operation = CONS32_BLIT_EXPAND;
    return rows;
}

static Cons32DeviceStatus expand_buffered(const GfxExpand *e)
{
    uint32_t height = (uint32_t)(e->box.bottom - e->box.top);
    Cons32DeviceStatus status = CONS32_DEVICE_OK;
    for (uint32_t row = 0; row < height && status == CONS32_DEVICE_OK;) {
        GfxCommand command;
        uint32_t rows = gfx_expand_band(e, row, &command);
        status = gfx_issue_command(&command);
        row += rows;
    }
    return status == CONS32_DEVICE_OK ? gfx_drain() : status;
}

/* Validates an expand of the 1-bit bitmap `handle` and clips it to the session clip. */
bool gfx_expand_resolve(int32_t x, int32_t y, uint32_t handle, uint32_t w, uint32_t h,
                        uint32_t fg, uint32_t bg, GfxExpand *e)
{
    if (!gfx_area_valid(x, y, w, h) || fg > 255u || (bg > 255u && bg != CONS32_GFX_TRANSPARENT) ||
        handle == CONS32_GFX_RASTER || !gfx_surface(handle, &e->source) ||
        (w + 7u) / 8u > e->source.width || h > e->source.height) {
        return false;
    }
    GfxBox area = gfx_box(x, y, w, h);
    e->box = gfx_intersect(&area, &gfx_state.clip);
    e->column = e->box.left - x;
    e->row = e->box.top - y;
    e->fg = fg;
    e->bg = bg;
    return true;
}

Cons32DeviceStatus gfx_expand(int32_t x, int32_t y, uint32_t handle, uint32_t w, uint32_t h,
                              uint32_t fg, uint32_t bg)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    GfxExpand e;
    if (!gfx_expand_resolve(x, y, handle, w, h, fg, bg, &e)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_empty(&e.box)) {
        return CONS32_DEVICE_OK;
    }
    if (gfx_state.detached) {
        if (!gfx_state.pane) {
            return gfx2_expand(&e, x, y, w, h);
        }
        gfx_pane_mark(&e.box); /* a pane has no Blitter, so the CPU expands */
    }
    return gfx_expand_hardware(&e) ? expand_buffered(&e) : expand_scalar(&e);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
