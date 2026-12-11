/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* Raster text under the V2 driver (spec/abi/libgfx-v3.md ruling G8, libgfx-v3-frames.md#building-
 * the-owner-part). The string's glyph rows are packed from a RAM copy of the font into one 1-bit
 * image, 4 x ceil(n / 4) bytes a row and 16 rows, which is uploaded to raster staging and drawn
 * with one EXPAND on the window surface of the clip, so the device clips it as V1 clips each
 * glyph. In a logic mode opaque text is a FILL of the clipped box and then a transparent EXPAND,
 * so a set pixel goes through the mode twice, as V1 draws it. Both transfers are recorded in one
 * batch.
 *
 * The font copy keeps v2's rule (ruling L10): a glyph's rows are read from Font RAM on its first
 * use after an open or a gfx_font_reload, which clear gfx_state.font_glyphs, the bitmap of the
 * glyphs that are loaded.
 *
 * gfx_text_begin's job holds the call: original is the text box, bounds the clipped box, color
 * and background the colours, index the next glyph, stride the image's row pitch, and atlas and
 * glyph the batch that the image is staged for and its VRAM address there. */

#define IMAGE_BYTES (GFX_GLYPH_LIMIT * GFX_GLYPH_HEIGHT)
#define ATTEMPTS 4u

static uint8_t font[GFX_FONT_BYTES];
static uint32_t image[IMAGE_BYTES / 4u];

/* Glyph `glyph` as column `index` of the image, loading its rows on their first use. */
static void glyph_pack(const GfxJob *job, uint32_t index, uint32_t glyph)
{
    uint8_t *rows = font + glyph * GFX_GLYPH_HEIGHT;
    uint8_t *column = (uint8_t *)image + index;

    if (!GFX_FONT_LOADED(glyph)) {
        const volatile uint8_t *source = CONS32_FONT_RAM + glyph * GFX_GLYPH_HEIGHT;
        for (uint32_t row = 0; row < GFX_GLYPH_HEIGHT; row++) {
            rows[row] = source[row];
        }
        gfx_state.font_glyphs[glyph / 32u] |= 1u << (glyph & 31u);
    }
    for (uint32_t row = 0; row < GFX_GLYPH_HEIGHT; row++) {
        *column = rows[row];
        column += job->stride;
    }
}

/* gfx_text_begin after its checks and clipping, for a box that is not empty. Each step takes one
 * glyph, as gfx_progress asks, and nothing is recorded before the last. */
Cons32DeviceStatus gfx2_text_begin(const GfxBox *text, const GfxBox *clipped, uint32_t length,
                                   uint32_t color, uint32_t background)
{
    gfx_job_begin(GFX_TEXT);
    GfxJob *job = &gfx_state.job;
    job->phase = 1;
    job->color = color;
    job->background = background;
    job->bounds = *clipped;
    job->original = *text;
    job->length = length;
    job->stride = (length + 3u) & ~3u;
    return CONS32_DEVICE_PENDING;
}

/* The image's extent of staging in the open batch, taken once for each batch that the call
 * meets. False when the batch has none left. */
static bool image_staged(GfxJob *job)
{
    uint32_t batch = gfx2_batch_id();

    if (job->atlas != batch) {
        job->glyph = gfx2_stage(job->stride * GFX_GLYPH_HEIGHT);
        job->atlas = job->glyph != 0 ? batch : 0u;
    }
    return job->glyph != 0;
}

/* The image to staging: whole, or a chunk at a time for a step, which never sleeps. The range is
 * idempotent, so a busy step sends it again from its start. */
static Cons32DeviceStatus image_upload(uint32_t vram, uint32_t bytes, bool sleeps)
{
    const uint8_t *packed = (const uint8_t *)image;
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (sleeps) {
        return gfx2_upload(vram, packed, bytes, NULL);
    }
    for (uint32_t sent = 0; sent < bytes && status == CONS32_DEVICE_OK;
         sent += CONS32_GFX2_UPLOAD_CHUNK) {
        status = gfx2_upload_step(vram + sent, packed + sent, bytes - sent);
    }
    return status;
}

/* One try at recording the packed string: its transfers, its staging and its surfaces are taken
 * in one batch before the image is uploaded. CONS32_DEVICE_PENDING says that a batch without
 * room for them was flushed, and asks for another try. CONS32_DEVICE_BUSY is a wait that the
 * caller cannot make here, with nothing recorded. */
static Cons32DeviceStatus place(GfxJob *job, bool sleeps)
{
    const GfxBox *clip = &gfx_state.clip;
    const GfxBox *box = &job->bounds;
    bool opaque = job->background != CONS32_GFX_TRANSPARENT;
    bool under = opaque && gfx_state.logic != CONS32_GFX_REPLACE;
    uint32_t width = job->length * GFX_GLYPH_WIDTH;
    uint32_t mode = gfx_state.logic | (under || !opaque ? CONS32_BLIT_TRANSPARENT : 0u) |
                    (under ? 0u : CONS32_BLIT_BACKGROUND(job->background & 255u));
    GfxSurface bits = {0, job->stride, width, GFX_GLYPH_HEIGHT, false};
    GfxSurface window = gfx2_window_surface(clip);
    Gfx2Transfer fill = {GFX2_OP_FILL, 0, GFX2_SLOT_RASTER, 0, CONS32_PACK_XY(box->left, box->top),
                         CONS32_PACK_XY(box->right - box->left, box->bottom - box->top),
                         job->background, gfx_state.logic, 0};
    Gfx2Transfer expand = {GFX2_OP_EXPAND, 0, 0, 0,
                           CONS32_PACK_XY(job->original.left - clip->left,
                                          job->original.top - clip->top),
                           CONS32_PACK_XY(width, GFX_GLYPH_HEIGHT), job->color, mode, 0};
    uint32_t cost = gfx2_charge(&expand) + (under ? gfx2_charge(&fill) : 0u);

    Cons32DeviceStatus status = gfx2_reserve(under ? 2u : 1u, cost, sleeps);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (image_staged(job)) {
        bits.base = job->glyph;
        expand.source = gfx2_surface(&bits, GFX2_FORMAT_1BPP);
        expand.destination = gfx2_surface(&window, GFX2_FORMAT_8BPP);
    }
    if (expand.source == 0 || expand.destination == 0) {
        status = gfx2_flush_full(sleeps);
        return status == CONS32_DEVICE_OK ? CONS32_DEVICE_PENDING : status;
    }
    status = image_upload(bits.base, job->stride * GFX_GLYPH_HEIGHT, sleeps);
    if (status == CONS32_DEVICE_OK) {
        if (under) {
            gfx2_append(&fill);
        }
        gfx2_append(&expand);
    }
    return status;
}

/* A step of gfx_text_begin: one glyph into the image, and with the last one the string is
 * recorded. A step that finds the batch or the upload window busy asks for another, which takes
 * no glyph and tries again. */
Cons32DeviceStatus gfx2_text_step(const uint8_t *slice)
{
    GfxJob *job = &gfx_state.job;

    if (job->index < job->length) {
        glyph_pack(job, job->index, slice[0]);
        if (++job->index < job->length) {
            return CONS32_DEVICE_PENDING;
        }
    }
    Cons32DeviceStatus status = place(job, false);

    if (status == CONS32_DEVICE_BUSY || status == CONS32_DEVICE_PENDING) {
        return gfx_waiting(GFX2_WAIT_HINT());
    }
    return status;
}

/* gfx_text: every glyph at once, then the job ends. The call sleeps where it must wait, and with
 * interrupts off it is busy instead and records nothing. */
Cons32DeviceStatus gfx2_text_finish(const uint8_t *glyphs)
{
    GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status = CONS32_DEVICE_PENDING;

    for (; job->index < job->length; ++job->index) {
        glyph_pack(job, job->index, glyphs[job->index]);
    }
    for (uint32_t attempt = 0; attempt < ATTEMPTS && status == CONS32_DEVICE_PENDING; attempt++) {
        status = place(job, true);
    }
    job->kind = GFX_NONE;
    return status == CONS32_DEVICE_PENDING ? CONS32_DEVICE_BUSY : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
