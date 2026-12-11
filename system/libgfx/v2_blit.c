/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Blits and expands under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver).
 * A bitmap is a VRAM surface in the bitmap heap, 8 bpp, or 1 bpp as the source of an EXPAND, and
 * the raster is surface slot 1. gfx_blit_clip has clipped a blit to both surfaces and to the
 * session clip, so its COPY or KEY carries the clipped box. An expand is clipped by the device,
 * on the window surface of the clip, which gives V1's bit offset for columns cut on the left. A
 * copy within one surface is ordered by the device as the V1 Blitter orders it. */

#define BITS_MAX 4096u /* the widest surface, in pixels */

/* The handle CONS32_GFX_RASTER names the whole page, whatever address the V1 driver has for it. */
static GfxSurface operand(const GfxSurface *surface)
{
    GfxSurface named = *surface;

    if (named.raster) {
        named.base = 0;
    }
    return named;
}

Cons32DeviceStatus gfx2_blit_step(void)
{
    const GfxJob *job = &gfx_state.job;
    const GfxBox *box = &job->bounds;
    Gfx2Transfer copy = {job->keyed ? GFX2_OP_KEY : GFX2_OP_COPY, 0, 0,
                         CONS32_PACK_XY(job->source_x, job->source_y),
                         CONS32_PACK_XY(box->left, box->top),
                         CONS32_PACK_XY(box->right - box->left, box->bottom - box->top),
                         job->color, gfx_state.logic, 0};

    return gfx2_record_on(&copy, &job->source, &job->destination, false);
}

/* gfx_blit_begin after gfx_blit_clip, for a box that is not empty: the clipped request, kept in
 * the job. */
Cons32DeviceStatus gfx2_blit_begin(const GfxSurface *source, const GfxSurface *destination,
                                   const GfxBox *box, int32_t source_x, int32_t source_y,
                                   bool keyed, uint32_t key)
{
    GfxSurface from = operand(source);
    GfxSurface to = operand(destination);

    gfx_job_begin(GFX_DRAW2);
    GfxJob *job = &gfx_state.job;
    job->phase = GFX_BLIT;
    job->bounds = *box;
    job->source = from;
    job->destination = to;
    job->source_x = source_x;
    job->source_y = source_y;
    job->color = keyed ? key : 0u;
    job->keyed = keyed;
    return gfx2_draw_start();
}

/* gfx_expand after gfx_expand_resolve: the unclipped rectangle at (x, y), relative to the window.
 * The source is the bitmap read as bits, as many of each row as a surface may hold. */
Cons32DeviceStatus gfx2_expand(const GfxExpand *e, int32_t x, int32_t y, uint32_t w, uint32_t h)
{
    const GfxBox *clip = &gfx_state.clip;
    GfxSurface bits = e->source;
    GfxSurface window = gfx2_window_surface(clip);
    uint32_t mode = gfx_state.logic | CONS32_BLIT_BACKGROUND(e->bg & 255u) |
                    (e->bg == CONS32_GFX_TRANSPARENT ? CONS32_BLIT_TRANSPARENT : 0u);
    Gfx2Transfer expand = {GFX2_OP_EXPAND, 0, 0, 0, CONS32_PACK_XY(x - clip->left, y - clip->top),
                           CONS32_PACK_XY(w, h), e->fg, mode, 0};

    bits.width = 8u * bits.width > BITS_MAX ? BITS_MAX : 8u * bits.width;
    return gfx2_record_on(&expand, &bits, &window, true);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
