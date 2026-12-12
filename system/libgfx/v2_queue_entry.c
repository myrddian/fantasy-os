/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The entries of the V2 driver's queue (v2_queue.c, spec/abi/libgfx-v3-frames.md#building-the-
 * owner-part): gfx_queue_add's checks and clipping, which are the V1 driver's, so that both
 * accept the same entries, and the transfer that an entry becomes when a batch takes it. */

#define BITS_MAX 4096u /* the widest surface, in pixels */

static Gfx2QueueSurface packed(const GfxSurface *surface)
{
    Gfx2QueueSurface kept = {surface->base, (uint16_t)surface->width, (uint16_t)surface->height,
                         (uint16_t)surface->stride, surface->raster};
    return kept;
}

/* The handle CONS32_GFX_RASTER names the whole page, whatever address the V1 driver has for it. */
static Gfx2QueueSurface operand(const GfxSurface *surface)
{
    Gfx2QueueSurface kept = packed(surface);

    if (kept.raster) {
        kept.base = 0;
    }
    return kept;
}

static uint8_t rectangle_op(uint32_t op)
{
    if (op == CONS32_GFX_QUEUE_FILL) {
        return GFX2_OP_FILL;
    }
    return op == CONS32_GFX_QUEUE_KEY ? GFX2_OP_KEY : GFX2_OP_COPY;
}

static GfxSurface unpacked(const Gfx2QueueSurface *kept)
{
    GfxSurface surface = {kept->base, kept->stride, kept->width, kept->height, kept->raster};
    return surface;
}

/* A fill of the destination rectangle, kept where the surface and, on the raster, the session
 * clip keep it; or a blit as gfx_blit clips it. False for a box that is empty. */
static bool rectangle_entry(const Cons32GfxBlit *blit, uint32_t op, Gfx2QueueEntry *entry)
{
    GfxSurface source, destination;
    GfxBox box;
    int32_t sx = 0, sy = 0;

    if (op == CONS32_GFX_QUEUE_FILL) {
        gfx_surface(blit->destination, &destination);
        GfxBox area = gfx_box(blit->destination_x, blit->destination_y, blit->width, blit->height);
        GfxBox limit = gfx_box(0, 0, destination.width, destination.height);
        box = gfx_intersect(&area, &limit);
        if (destination.raster) {
            box = gfx_intersect(&box, &gfx_state.clip);
        }
        source = destination;
    } else {
        gfx_blit_clip(blit, &source, &destination, &box, &sx, &sy);
    }
    entry->source = operand(&source);
    entry->destination = operand(&destination);
    entry->src_xy = CONS32_PACK_XY(sx, sy);
    entry->dst_xy = CONS32_PACK_XY(box.left, box.top);
    entry->size = CONS32_PACK_XY(box.right - box.left, box.bottom - box.top);
    entry->color = op == CONS32_GFX_QUEUE_COPY ? 0u : blit->key;
    entry->mode = gfx_state.logic;
    entry->op = rectangle_op(op);
    entry->sourced = op != CONS32_GFX_QUEUE_FILL;
    return !gfx_empty(&box);
}

/* An expand on the window surface of the clip, as gfx_expand records it: the device clips it.
 * The checks are the V1 queue's, so both drivers accept the same entries. */
static bool expand_entry(const Cons32GfxBlit *blit, Gfx2QueueEntry *entry, bool *drawn)
{
    const GfxBox *clip = &gfx_state.clip;
    GfxExpand e;
    bool transparent = (blit->key & CONS32_BLIT_TRANSPARENT) != 0;
    uint32_t bg = transparent ? CONS32_GFX_TRANSPARENT : (blit->key >> 8) & 255u;

    if (blit->destination != CONS32_GFX_RASTER || blit->source_x != 0 || blit->source_y != 0 ||
        blit->key > 0x1ffffu ||
        !gfx_expand_resolve(blit->destination_x, blit->destination_y, blit->source, blit->width,
                            blit->height, blit->key & 255u, bg, &e)) {
        return false;
    }
    *drawn = !gfx_empty(&e.box);
    if (!*drawn) {
        return true;
    }
    GfxSurface bits = e.source;
    GfxSurface window = gfx2_window_surface(clip);
    bits.width = 8u * bits.width > BITS_MAX ? BITS_MAX : 8u * bits.width;
    entry->source = packed(&bits);
    entry->destination = packed(&window);
    entry->dst_xy =
        CONS32_PACK_XY(blit->destination_x - clip->left, blit->destination_y - clip->top);
    entry->size = CONS32_PACK_XY(blit->width, blit->height);
    entry->color = e.fg;
    entry->mode = gfx_state.logic | CONS32_BLIT_BACKGROUND(bg & 255u) |
                  (transparent ? CONS32_BLIT_TRANSPARENT : 0u);
    entry->op = GFX2_OP_EXPAND;
    entry->sourced = true;
    return gfx_expand_hardware(&e);
}

/* A line from the destination point to the source point. V1 queues one only with the clip at
 * the whole page, so it is a LINE on the raster itself. */
static bool line_entry(const Cons32GfxBlit *blit, Gfx2QueueEntry *entry)
{
    GfxSurface raster = gfx2_window_surface(&gfx_state.clip);
    int32_t x0 = blit->destination_x;
    int32_t y0 = blit->destination_y;

    if (blit->destination != CONS32_GFX_RASTER || blit->key > 255u ||
        !gfx_coordinates(x0, y0) || !gfx_coordinates(blit->source_x, blit->source_y) ||
        !gfx_line_hardware(x0, y0, blit->source_x, blit->source_y)) {
        return false;
    }
    entry->destination = packed(&raster);
    entry->dst_xy = CONS32_PACK_XY(x0, y0);
    entry->end_xy = CONS32_PACK_XY(blit->source_x, blit->source_y);
    entry->color = blit->key;
    entry->mode = gfx_state.logic;
    entry->op = GFX2_OP_LINE;
    return true;
}

/* The entry for a request, after gfx_queue_add's checks of the pointer, the operation and the
 * session. False for a request that the V1 queue refuses. `drawn` is false for an entry with no
 * pixels, which takes no room. */
bool gfx2_queue_entry(const Cons32GfxBlit *blit, uint32_t op, Gfx2QueueEntry *entry, bool *drawn)
{
    memset(entry, 0, sizeof(*entry));
    *drawn = true;
    if (op == CONS32_GFX_QUEUE_EXPAND) {
        return expand_entry(blit, entry, drawn);
    }
    if (op == CONS32_GFX_QUEUE_LINE) {
        return line_entry(blit, entry);
    }
    if (!gfx_queue_rectangles_valid(blit, op)) {
        return false;
    }
    *drawn = rectangle_entry(blit, op, entry);
    return true;
}

/* Records the entry in the batch, as the drawing call of its kind records its transfer. It
 * never sleeps. */
Cons32DeviceStatus gfx2_queue_record(const Gfx2QueueEntry *entry)
{
    GfxSurface source = unpacked(&entry->source);
    GfxSurface destination = unpacked(&entry->destination);
    Gfx2Transfer transfer = {entry->op, 0, 0, entry->src_xy, entry->dst_xy, entry->size,
                             entry->color, entry->mode, entry->end_xy};

    return gfx2_record_on(&transfer, entry->sourced ? &source : NULL, &destination, false);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
