/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

#define GLYPH_BYTES (GFX_GLYPH_WIDTH * GFX_GLYPH_HEIGHT)

void gfx_atlas_reset(void)
{
    memset(gfx_state.atlases, 0, sizeof(gfx_state.atlases));
    gfx_state.recent_atlas = 0;
    gfx_pane_atlas_drop();
}

Cons32DeviceStatus gfx_font_reload(void)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status == CONS32_DEVICE_OK) {
        gfx_atlas_reset();
    }
    return status;
}

Cons32DeviceStatus gfx_text_begin(int32_t x, int32_t y, uint32_t length, uint32_t color,
                                  uint32_t background)
{
    if (!gfx_coordinates(x, y) || length > GFX_GLYPH_LIMIT || color > 255u ||
        background > CONS32_GFX_TRANSPARENT) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    GfxBox text = gfx_box(x, y, length * GFX_GLYPH_WIDTH, GFX_GLYPH_HEIGHT);
    GfxBox clipped = gfx_intersect(&text, &gfx_state.clip);
    if (gfx_empty(&clipped)) {
        return CONS32_DEVICE_OK;
    }
    if (gfx_state.pane) {
        return gfx_pane_text_begin(&text, &clipped, length, color, background);
    }

    gfx_job_begin(GFX_TEXT);
    GfxJob *job = &gfx_state.job;
    job->phase = background == CONS32_GFX_TRANSPARENT ? 1u : 0u;
    job->color = job->phase ? color : background;
    job->background = color;
    job->bounds = clipped;
    job->original = text;
    job->length = length;
    return CONS32_DEVICE_PENDING;
}

static uint32_t atlas_for(uint32_t color)
{
    for (uint32_t i = 0; i < 2; ++i) {
        if (gfx_state.atlases[i].valid && gfx_state.atlases[i].color == color) {
            gfx_state.recent_atlas = i;
            return i;
        }
    }

    uint32_t chosen = gfx_state.recent_atlas ^ 1u;
    if (!gfx_state.atlases[0].valid) {
        chosen = 0;
    } else if (!gfx_state.atlases[1].valid) {
        chosen = 1;
    }

    GfxAtlas *atlas = &gfx_state.atlases[chosen];
    memset(atlas->glyphs, 0, sizeof(atlas->glyphs));
    atlas->color = color;
    atlas->valid = true;
    gfx_state.recent_atlas = chosen;
    return chosen;
}

static uint32_t atlas_address(const GfxJob *job)
{
    return (uint32_t)CONS32_BLIT_SCRATCH + job->atlas * GFX_ATLAS_BYTES + job->glyph * GLYPH_BYTES;
}

static uint32_t atlas_key(uint32_t color)
{
    return color ? 0u : 255u;
}

static GfxBox glyph_box(const GfxJob *job)
{
    int32_t left = job->original.left + (int32_t)(job->index * GFX_GLYPH_WIDTH);
    return gfx_box(left, job->original.top, GFX_GLYPH_WIDTH, GFX_GLYPH_HEIGHT);
}

static Cons32DeviceStatus next_glyph(GfxJob *job)
{
    ++job->index;
    job->phase = 1;
    job->row = 0;
    job->column = 0;
    job->admitted = false;
    return job->index == job->length ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus glyph_select(GfxJob *job, const uint8_t *slice)
{
    GfxBox area = glyph_box(job);
    job->bounds = gfx_intersect(&area, &gfx_state.clip);
    if (gfx_empty(&job->bounds)) {
        return next_glyph(job);
    }

    job->glyph = slice[0];
    job->atlas = atlas_for(job->color);
    uint32_t mask = gfx_state.atlases[job->atlas].glyphs[job->glyph / 32u];
    job->phase = mask & (1u << (job->glyph & 31u)) ? 3u : 2u;
    return CONS32_DEVICE_PENDING;
}

static uint32_t atlas_word(uint32_t bits, uint32_t color, uint32_t key, uint32_t start)
{
    uint32_t result = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        uint32_t shift = start - i;
        uint32_t index = bits & (1u << shift) ? color : key;
        result |= index << (8u * i);
    }
    return result;
}

static Cons32DeviceStatus glyph_expand(GfxJob *job)
{
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    uint32_t key = atlas_key(job->color);
    volatile uint32_t *pixels = (volatile uint32_t *)atlas_address(job);
    for (uint32_t i = 0; i < 4; ++i) {
        uint32_t row = job->row++;
        uint32_t bits = CONS32_FONT_RAM[job->glyph * GFX_GLYPH_HEIGHT + row];
        pixels[row * 2u] = atlas_word(bits, job->color, key, 7u);
        pixels[row * 2u + 1u] = atlas_word(bits, job->color, key, 3u);
    }
    if (job->row == GFX_GLYPH_HEIGHT) {
        gfx_state.atlases[job->atlas].glyphs[job->glyph / 32u] |= 1u << (job->glyph & 31u);
        job->row = 0;
        job->phase = 3;
    }
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus glyph_scalar(GfxJob *job, const GfxBox *area)
{
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    int32_t y = job->bounds.top + (int32_t)job->row;
    uint32_t key = atlas_key(job->color);
    uint32_t source = atlas_address(job) + (uint32_t)(y - area->top) * GFX_GLYPH_WIDTH;
    uint32_t destination = gfx_state.raster_base + (uint32_t)y * gfx_state.width;
    for (int32_t x = job->bounds.left; x < job->bounds.right; ++x) {
        uint8_t pixel = *(const volatile uint8_t *)(source + (uint32_t)(x - area->left));
        if (pixel != key) {
            gfx_plot(destination + (uint32_t)x, pixel);
        }
    }
    ++job->row;
    return y + 1 == job->bounds.bottom ? next_glyph(job) : CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus glyph_draw(GfxJob *job)
{
    if (job->admitted) {
        Cons32DeviceStatus ready = gfx_guard(false);
        if (ready != CONS32_DEVICE_OK) {
            return ready;
        }
        return job->cancel ? CONS32_DEVICE_OK : next_glyph(job);
    }

    GfxBox area = glyph_box(job);
    if (gfx_state.route == 0) {
        return glyph_scalar(job, &area);
    }
    GfxSurface stencil = {
        atlas_address(job), GFX_GLYPH_WIDTH, GFX_GLYPH_WIDTH, GFX_GLYPH_HEIGHT, false
    };
    GfxSurface raster = gfx_raster_surface();
    GfxOperand source = gfx_operand(&stencil, job->bounds.left - area.left,
                                    job->bounds.top - area.top);
    GfxOperand destination = gfx_operand(&raster, job->bounds.left, job->bounds.top);
    uint32_t size = CONS32_PACK_XY(job->bounds.right - job->bounds.left,
                                   job->bounds.bottom - job->bounds.top);
    return gfx_issue_blit(CONS32_BLIT_COLOR_KEY, &source, &destination, size, atlas_key(job->color));
}

static Cons32DeviceStatus text_locked(GfxJob *job, const uint8_t *slice)
{
    if (job->phase == 0) {
        Cons32DeviceStatus status = gfx_fill_batch();
        if (status != CONS32_DEVICE_OK || job->cancel) {
            return status;
        }
        job->color = job->background;
        job->row = 0;
        job->column = 0;
        job->phase = 1;
        return CONS32_DEVICE_PENDING;
    }
    if (job->phase == 1) {
        return glyph_select(job, slice);
    }
    if (job->phase == 2) {
        return glyph_expand(job);
    }
    return glyph_draw(job);
}

Cons32DeviceStatus gfx_text_step(const uint8_t *slice)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = text_locked(&gfx_state.job, slice);
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_text(int32_t x, int32_t y, const uint8_t *glyphs, uint32_t length,
                            uint32_t color, uint32_t background)
{
    if (!gfx_input_pointer(glyphs, length)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_text_begin(x, y, length, color, background);
    if (status != CONS32_DEVICE_PENDING) {
        return status;
    }
    /* A pane has every glyph at hand, so it draws them without the step loop's overhead. */
    return gfx_state.pane ? gfx_pane_text_finish(glyphs) : gfx_run(glyphs, NULL);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
