/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* Raster text (spec/abi/libgfx-v2.md#raster-text). Each glyph is one Blitter v2 expand (START 4)
 * of its 16 font rows, copied once from Font RAM into the first 4 KiB of scratch, so a glyph costs
 * 320 Blitter edges at an even column instead of a 416-edge key copy from a colour atlas. Opaque
 * text in replace draws its background in the same expand. In a logic mode the background is
 * filled first and the glyphs are expanded over it transparently, so that set pixels go through
 * the mode twice, as v1 drew them. A glyph that the session clip cuts inside its byte, and every
 * glyph of a direct session, is expanded by the CPU a row a step. */

void gfx_atlas_reset(void)
{
    memset(gfx_state.atlases, 0, sizeof(gfx_state.atlases));
    memset(gfx_state.font_glyphs, 0, sizeof(gfx_state.font_glyphs));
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

/* The expand shared by every glyph that the clip keeps whole, when it keeps every row. */
static void text_command(GfxJob *job, uint32_t fg, uint32_t bg)
{
    job->whole_rows = gfx_state.route != 0 && job->original.top >= gfx_state.clip.top &&
                      job->original.bottom <= gfx_state.clip.bottom;
    job->command.source.stride = 1u;
    job->command.destination.base = gfx_state.raster_base;
    job->command.size = CONS32_PACK_XY(GFX_GLYPH_WIDTH, GFX_GLYPH_HEIGHT);
    job->command.color = fg;
    job->command.mode = gfx_state.logic | CONS32_BLIT_BACKGROUND(bg & 255u) |
                        (bg == CONS32_GFX_TRANSPARENT ? CONS32_BLIT_TRANSPARENT : 0u);
    job->command.operation = CONS32_BLIT_EXPAND;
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
    if (gfx_state.detached) {
        return gfx_detached_text_begin(&text, &clipped, length, color, background);
    }

    gfx_job_begin(GFX_TEXT);
    GfxJob *job = &gfx_state.job;
    /* Phase 0 fills the background, so it holds the fill's colour in `color` until it ends. */
    bool fill = background != CONS32_GFX_TRANSPARENT && gfx_state.logic != CONS32_GFX_REPLACE;
    job->phase = fill ? 0u : 1u;
    job->color = fill ? background : color;
    job->background = fill ? color : background;
    job->bounds = clipped;
    job->original = text;
    job->length = length;
    text_command(job, color, fill ? CONS32_GFX_TRANSPARENT : background);
    return CONS32_DEVICE_PENDING;
}

/* Copies `glyph`'s rows into scratch on its first use, four word stores. The Blitter refuses CPU
 * writes to scratch while it reads from it, so the copy first waits for it to be idle. */
Cons32DeviceStatus gfx_font_load(uint32_t glyph)
{
    if (GFX_FONT_LOADED(glyph)) {
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    const volatile uint8_t *rows = CONS32_FONT_RAM + glyph * GFX_GLYPH_HEIGHT;
    volatile uint32_t *words = (volatile uint32_t *)(CONS32_BLIT_SCRATCH + glyph * GFX_GLYPH_HEIGHT);
    for (uint32_t i = 0; i < GFX_GLYPH_HEIGHT / 4u; ++i) {
        words[i] = (uint32_t)rows[4u * i] | (uint32_t)rows[4u * i + 1u] << 8 |
                   (uint32_t)rows[4u * i + 2u] << 16 | (uint32_t)rows[4u * i + 3u] << 24;
    }
    gfx_state.font_glyphs[glyph / 32u] |= 1u << (glyph & 31u);
    return CONS32_DEVICE_OK;
}

/* The expand of glyph `job->index`, clipped to the session clip, in job->glyph's rows. */
static GfxExpand glyph_expand(const GfxJob *job)
{
    int32_t left = job->original.left + (int32_t)(job->index * GFX_GLYPH_WIDTH);
    GfxBox area = gfx_box(left, job->original.top, GFX_GLYPH_WIDTH, GFX_GLYPH_HEIGHT);
    GfxExpand e = {
        {(uint32_t)CONS32_BLIT_SCRATCH + job->glyph * GFX_GLYPH_HEIGHT, 1u, 1u, GFX_GLYPH_HEIGHT,
         false},
        gfx_intersect(&area, &gfx_state.clip),
        0,
        0,
        job->color,
        job->background,
    };
    e.column = e.box.left - area.left;
    e.row = e.box.top - area.top;
    return e;
}

static Cons32DeviceStatus next_glyph(GfxJob *job)
{
    ++job->index;
    job->phase = 1;
    job->row = 0;
    return job->index == job->length ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

/* One row of a glyph the Blitter cannot take, with the CPU. */
static Cons32DeviceStatus glyph_scalar(GfxJob *job)
{
    Cons32DeviceStatus status = gfx_guard(false);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    GfxExpand e = glyph_expand(job);
    int32_t y = e.box.top + (int32_t)job->row;
    gfx_expand_pixels(&e, y, 0, (uint32_t)(e.box.right - e.box.left));
    ++job->row;
    return y + 1 == e.box.bottom ? next_glyph(job) : CONS32_DEVICE_PENDING;
}

/* The command of an unclipped glyph, which the clip keeps whole, from the clip and job->command. */
static bool glyph_whole(GfxJob *job, GfxCommand *command)
{
    int32_t left = job->original.left + (int32_t)(job->index * GFX_GLYPH_WIDTH);
    if (!job->whole_rows || left < gfx_state.clip.left ||
        left + (int32_t)GFX_GLYPH_WIDTH > gfx_state.clip.right) {
        return false;
    }
    *command = job->command;
    command->source.base = (uint32_t)CONS32_BLIT_SCRATCH + job->glyph * GFX_GLYPH_HEIGHT;
    command->destination.xy = CONS32_PACK_XY(left, job->original.top);
    return true;
}

/* The command of a glyph the clip cuts, or false when the Blitter cannot take it. */
static bool glyph_clipped(GfxJob *job, GfxCommand *command)
{
    GfxExpand e = glyph_expand(job);
    if (!gfx_expand_hardware(&e)) {
        job->phase = 2;
        return false;
    }
    gfx_expand_band(&e, 0, command);
    return true;
}

/* Starts glyph `slice[0]`'s expand and moves on without waiting for it: the next start waits
 * while the Blitter is busy, and `admitted` makes a cancel or the end wait for the last one. */
static Cons32DeviceStatus glyph_start(GfxJob *job, const uint8_t *slice)
{
    job->glyph = slice[0];
    Cons32DeviceStatus status = gfx_font_load(job->glyph);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    GfxCommand command;
    if (!glyph_whole(job, &command)) {
        GfxExpand e = glyph_expand(job);
        if (gfx_empty(&e.box)) {
            return next_glyph(job);
        }
        if (!glyph_clipped(job, &command)) {
            return glyph_scalar(job);
        }
    }
    status = gfx_start_command(&command);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    job->admitted = true;
    status = next_glyph(job);
    if (status == CONS32_DEVICE_OK) {
        job->phase = 3; /* the last glyph: wait for it */
        return CONS32_DEVICE_PENDING;
    }
    return status;
}

/* The end, or a cancel, once the last admitted expand retires. */
static Cons32DeviceStatus text_drain(void)
{
    Cons32DeviceStatus status = gfx_guard(false);
    if (status == CONS32_DEVICE_PENDING) {
        gfx_state.job.wait = CONS32_GFX_WAIT_BLIT;
    }
    return status;
}

static Cons32DeviceStatus text_locked(GfxJob *job, const uint8_t *slice)
{
    if (job->phase == 0) {
        Cons32DeviceStatus status = gfx_fill_batch();
        if (status != CONS32_DEVICE_OK || job->cancel) {
            return status;
        }
        job->color = job->background;
        job->background = CONS32_GFX_TRANSPARENT;
        job->admitted = false;
        job->row = 0;
        job->column = 0;
        job->phase = 1;
        return CONS32_DEVICE_PENDING;
    }
    if (job->phase == 3 || job->cancel) {
        return text_drain();
    }
    if (job->phase == 2) {
        return glyph_scalar(job);
    }
    return glyph_start(job, slice);
}

Cons32DeviceStatus gfx_text_step(const uint8_t *slice)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = text_locked(&gfx_state.job, slice);
    gfx_irq_restore(enabled);
    return status;
}

/* gfx_text has every glyph at hand: one queue when the clip keeps the whole string, else the
 * steps without gfx_step's checks, which also finish a queue that stopped early. */
static Cons32DeviceStatus text_finish(const uint8_t *glyphs)
{
    GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status = CONS32_DEVICE_PENDING;
    if (gfx_text_queue_fits(job)) {
        status = gfx_text_queue(job, glyphs);
    }
    while (status == CONS32_DEVICE_PENDING) {
        job->wait = CONS32_GFX_WAIT_NONE;
        uint32_t index = job->index < job->length ? job->index : 0u;
        uint32_t enabled = gfx_irq_save();
        status = text_locked(job, glyphs + index);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && job->wait != CONS32_GFX_WAIT_NONE && enabled != 0) {
            gfx_wait(job->wait);
        }
    }
    job->kind = GFX_NONE;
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
    /* A pane has every glyph at hand, so it draws them without the step loop's overhead, and the
     * V2 driver records the whole string at once. */
    if (gfx_state.detached) {
        return gfx_state.pane ? gfx_pane_text_finish(glyphs) : gfx2_text_finish(glyphs);
    }
    return text_finish(glyphs);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
