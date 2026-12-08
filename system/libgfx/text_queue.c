/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* gfx_text of a string that the clip keeps whole, as one Blitter v2 descriptor queue
 * (spec/abi/libgfx-v2.md#raster-text): the background's fill bands in a logic mode, then one
 * expand a glyph. The CPU writes 12 words a glyph instead of waiting to start each expand, and
 * sleeps in BlitWait while the Blitter runs the chain. The descriptors sit after the font rows in
 * the text's part of scratch, which the Blitter must not be reading while the CPU writes it. */

#define TEXT_QUEUE ((uint32_t)CONS32_BLIT_SCRATCH + GFX_FONT_BYTES)

bool gfx_text_queue_fits(const GfxJob *job)
{
    return gfx_state.route != 0 && job->index == 0 && job->whole_rows &&
           job->original.left >= gfx_state.clip.left && job->original.right <= gfx_state.clip.right;
}

static volatile uint32_t *entry(uint32_t index)
{
    return (volatile uint32_t *)(TEXT_QUEUE + GFX_DESCRIPTOR_BYTES * index);
}

/* The fill bands of phase 0, as v1's gfx_fill_batch would issue them. Returns their count. */
static uint32_t store_fill(const GfxJob *job)
{
    uint32_t width = (uint32_t)(job->bounds.right - job->bounds.left);
    uint32_t height = (uint32_t)(job->bounds.bottom - job->bounds.top);
    GfxSurface raster = gfx_raster_surface();
    uint32_t count = 0;
    for (uint32_t row = 0; row < height; ++count) {
        uint32_t rows = gfx_band_rows(width, height - row, 1u);
        GfxCommand fill = {
            {0, 0, 0},
            gfx_operand(&raster, job->bounds.left, job->bounds.top + (int32_t)row),
            CONS32_PACK_XY(width, rows),
            job->color,
            gfx_state.logic,
            0,
            CONS32_BLIT_FILL,
        };
        gfx_descriptor_store(entry(count), &fill);
        row += rows;
    }
    return count;
}

/* Copies every glyph's rows into scratch, a glyph at a time with interrupts off. */
static Cons32DeviceStatus load_glyphs(const GfxJob *job, const uint8_t *glyphs)
{
    for (uint32_t i = 0; i < job->length;) {
        if (GFX_FONT_LOADED(glyphs[i])) {
            ++i;
            continue;
        }
        uint32_t enabled = gfx_irq_save();
        Cons32DeviceStatus status = gfx_font_load(glyphs[i]);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        } else if (status != CONS32_DEVICE_PENDING && status != CONS32_DEVICE_OK) {
            return status;
        } else if (status == CONS32_DEVICE_OK) {
            ++i;
        }
    }
    return CONS32_DEVICE_OK;
}

/* Writes the chain, fills then glyphs, and returns the number of fill bands. */
static uint32_t store_chain(const GfxJob *job, const uint8_t *glyphs)
{
    uint32_t fills = job->phase == 0 ? store_fill(job) : 0u;
    GfxCommand command = job->command;
    int32_t left = job->original.left;
    volatile uint32_t *d = entry(fills);
    for (uint32_t i = 0; i < job->length; ++i) {
        command.source.base = (uint32_t)CONS32_BLIT_SCRATCH + glyphs[i] * GFX_GLYPH_HEIGHT;
        command.destination.xy = CONS32_PACK_XY(left, job->original.top);
        gfx_descriptor_store(d, &command);
        d += GFX_DESCRIPTOR_BYTES / 4u;
        left += (int32_t)GFX_GLYPH_WIDTH;
    }
    d[-1] = 0;
    return fills;
}

/* Starts the queue once the Blitter and renderer are idle and the page is still the session's. */
static Cons32DeviceStatus start(void)
{
    Cons32DeviceStatus status;
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_guard(true);
        if (status == CONS32_DEVICE_OK) {
            *CONS32_BLIT_QUEUE_CONTROL = 0;
            *CONS32_BLIT_QUEUE = TEXT_QUEUE;
            if (CONS32_QUEUE_RESULT(*CONS32_BLIT_QUEUE_STATUS) != 0) {
                status = CONS32_DEVICE_CONFLICT;
            }
        }
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

/* A queue that an entry's refusal stopped, which only a renderer started outside LIBGFX can
 * cause, is finished by the steps from its first entry that did not complete. */
static Cons32DeviceStatus resume(GfxJob *job, uint32_t fills, uint32_t completed)
{
    if (completed < fills) {
        uint32_t width = (uint32_t)(job->bounds.right - job->bounds.left);
        uint32_t height = (uint32_t)(job->bounds.bottom - job->bounds.top);
        job->row = 0;
        for (uint32_t i = 0; i < completed; ++i) {
            job->row += gfx_band_rows(width, height - job->row, 1u);
        }
        return CONS32_DEVICE_PENDING;
    }
    if (job->phase == 0) {
        job->color = job->background;
        job->background = CONS32_GFX_TRANSPARENT;
        job->phase = 1;
    }
    job->index = completed - fills;
    return CONS32_DEVICE_PENDING;
}

/* OK when the text is drawn, PENDING when the steps must finish it, else the failure. */
Cons32DeviceStatus gfx_text_queue(GfxJob *job, const uint8_t *glyphs)
{
    Cons32DeviceStatus status = gfx_drain();
    if (status == CONS32_DEVICE_OK) {
        status = load_glyphs(job, glyphs);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t fills = store_chain(job, glyphs);
    status = start();
    if (status == CONS32_DEVICE_OK) {
        status = gfx_drain();
    }
    uint32_t queue = *CONS32_BLIT_QUEUE_STATUS;
    if (status != CONS32_DEVICE_OK || CONS32_QUEUE_RESULT(queue) == 0) {
        return status;
    }
    return resume(job, fills, CONS32_QUEUE_COUNT(queue));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
