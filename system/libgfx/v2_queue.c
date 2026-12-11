/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <stdlib.h>
#include <string.h>

/* The queue under the V2 driver (spec/abi/libgfx-v3.md#the-queue). gfx_queue_add validates and
 * clips an entry as the V1 driver does and keeps it in RAM as one transfer, apart from the
 * batch and never split into bands. The submit appends the entries to the batch, after what was
 * drawn before it. With 0 it then flushes; with CONS32_GFX_AT_VBLANK the entries stay in the
 * batch for its next flush, which is where a V1 present, waiting for the Blitter, leaves them.
 *
 * A queue with more entries than the batch has room for is spread over frames (ruling L6). The
 * submit returns with the first batch committed. The entries that are left go first into each
 * batch that is taken after it, so later drawing still follows them, and the driver commits the
 * last of those batches itself: it has no interrupt, so it does this from gfx_frame_wait,
 * gfx_wait_frame and the calls that draw or flush. */

#define BITS_MAX 4096u /* the widest surface, in pixels */

/* A surface as the entry found it, in 12 bytes: no bitmap or page is wider or taller than
 * 65,535. */
typedef struct {
    uint32_t base;
    uint16_t width, height, stride;
    bool raster;
} QueueSurface;

typedef struct {
    QueueSurface source, destination;
    uint32_t src_xy, dst_xy, size, color, mode, end_xy;
    uint8_t op;
    bool sourced; /* a COPY, KEY or EXPAND, which has a source surface */
} QueueEntry;

typedef struct {
    QueueEntry *entries; /* CONS32_GFX_QUEUE_LIMIT of them, from the session's first begin */
    uint32_t added; /* the entries of the open queue */
    uint32_t count, next; /* the submitted queue, and its first entry that no batch has yet */
    uint32_t batch; /* the batch that took its last entry */
    bool owed; /* the driver is to commit that batch itself */
    bool feeding;
    /* The stamps of a spread queue's first and last frames: a fence between them waits for
     * the last. */
    bool spread;
    uint32_t first, last;
} Queue;

static Queue queue;

void gfx2_queue_reset(void)
{
    if (queue.entries != NULL) {
        free(queue.entries);
    }
    memset(&queue, 0, sizeof(queue));
}

static QueueSurface packed(const GfxSurface *surface)
{
    QueueSurface kept = {surface->base, (uint16_t)surface->width, (uint16_t)surface->height,
                         (uint16_t)surface->stride, surface->raster};
    return kept;
}

/* The handle CONS32_GFX_RASTER names the whole page, whatever address the V1 driver has for it. */
static QueueSurface operand(const GfxSurface *surface)
{
    QueueSurface kept = packed(surface);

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

static GfxSurface unpacked(const QueueSurface *kept)
{
    GfxSurface surface = {kept->base, kept->stride, kept->width, kept->height, kept->raster};
    return surface;
}

/* A fill of the destination rectangle, kept where the surface and, on the raster, the session
 * clip keep it; or a blit as gfx_blit clips it. False for a box that is empty. */
static bool rectangle_entry(const Cons32GfxBlit *blit, uint32_t op, QueueEntry *entry)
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
static bool expand_entry(const Cons32GfxBlit *blit, QueueEntry *entry, bool *drawn)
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
static bool line_entry(const Cons32GfxBlit *blit, QueueEntry *entry)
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

/* Waits until every entry of the submitted queue is in a batch, since the entries are one
 * store, and a bitmap must not be freed or loaded under an entry that names it. */
Cons32DeviceStatus gfx2_queue_drain(bool sleeps)
{
    sleeps = sleeps && __builtin_rdctx(7) != 0;
    while (queue.next < queue.count) {
        Cons32DeviceStatus status = gfx2_reserve(0, 0, sleeps);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        /* A batch that was already open is full, and its commit waits for a copy window. */
        if (gfx2_queue_feed() == CONS32_DEVICE_BUSY && queue.next < queue.count) {
            if (!sleeps) {
                return CONS32_DEVICE_BUSY;
            }
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx2_queue_begin(void)
{
    if (queue.entries == NULL) {
        queue.entries = malloc(CONS32_GFX_QUEUE_LIMIT * sizeof(QueueEntry));
        if (queue.entries == NULL) {
            return CONS32_DEVICE_NO_SPACE;
        }
    }
    Cons32DeviceStatus status = gfx2_queue_drain(true);
    if (status == CONS32_DEVICE_OK) {
        queue.added = 0;
        gfx_state.queue_open = true;
    }
    return status;
}

/* gfx_queue_add after its checks of the pointer, the operation and the session. */
Cons32DeviceStatus gfx2_queue_add(const Cons32GfxBlit *blit, uint32_t op)
{
    QueueEntry entry;
    bool drawn = true;
    bool valid = gfx_state.queue_open;

    memset(&entry, 0, sizeof(entry));
    if (valid && op == CONS32_GFX_QUEUE_EXPAND) {
        valid = expand_entry(blit, &entry, &drawn);
    } else if (valid && op == CONS32_GFX_QUEUE_LINE) {
        valid = line_entry(blit, &entry);
    } else if (valid) {
        valid = gfx_queue_rectangles_valid(blit, op);
        drawn = valid && rectangle_entry(blit, op, &entry);
    }
    if (!valid) {
        return CONS32_DEVICE_INVALID;
    }
    if (!drawn) {
        return CONS32_DEVICE_OK;
    }
    if (queue.added == CONS32_GFX_QUEUE_LIMIT) {
        return CONS32_DEVICE_NO_SPACE;
    }
    queue.entries[queue.added++] = entry;
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus entry_record(const QueueEntry *entry)
{
    GfxSurface source = unpacked(&entry->source);
    GfxSurface destination = unpacked(&entry->destination);
    Gfx2Transfer transfer = {entry->op, 0, 0, entry->src_xy, entry->dst_xy, entry->size,
                             entry->color, entry->mode, entry->end_xy};

    return gfx2_record_on(&transfer, entry->sourced ? &source : NULL, &destination, false);
}

/* Appends the submitted entries that no batch has yet, in order, until all are in or the batch
 * is busy: full and flushed, so that the next one must wait for its frame to start. A queue
 * whose session has lost the display is dropped. The batch calls this when it takes the owner
 * part (v2_batch.c), and an entry's own record may be that taking. */
Cons32DeviceStatus gfx2_queue_feed(void)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (queue.feeding) {
        return status;
    }
    queue.feeding = true;
    while (status == CONS32_DEVICE_OK && queue.next < queue.count) {
        status = entry_record(&queue.entries[queue.next]);
        if (status == CONS32_DEVICE_OK && ++queue.next == queue.count) {
            queue.batch = gfx2_batch_id();
        }
    }
    queue.feeding = false;
    if (status != CONS32_DEVICE_OK && status != CONS32_DEVICE_BUSY) {
        queue.next = queue.count;
        queue.batch = 0;
    }
    return status;
}

/* The commit that the driver owes a queue: of the batch that took its last entry, unless a
 * flush of the session's has committed it already. Never sleeps. */
void gfx2_queue_pump(void)
{
    uint32_t stamp = gfx2_state.issued;

    if (!queue.owed) {
        return;
    }
    if (queue.next < queue.count) {
        Cons32DeviceStatus status = gfx2_reserve(0, 0, false);
        if (status == CONS32_DEVICE_OK) {
            status = gfx2_queue_feed();
        }
        if (status != CONS32_DEVICE_OK && status != CONS32_DEVICE_BUSY) {
            queue.next = queue.count; /* the display is lost, and the queue with it */
            queue.batch = 0;
        }
    }
    if (queue.next < queue.count) {
        return;
    }
    if (queue.batch == 0 || gfx2_batch_id() != queue.batch ||
        gfx2_flush_step(0, &stamp) != CONS32_DEVICE_BUSY) {
        queue.owed = false;
        queue.last = gfx2_state.issued;
    }
}

/* The submit of a queue that has entries. The call sleeps for the batch that takes the first
 * one, as the V1 submit waits for the Blitter, and with interrupts off it is busy instead and
 * the queue stays open. It does not wait for a second batch: the entries are fed only once the
 * first is open, and the feed never sleeps. */
Cons32DeviceStatus gfx2_queue_submit(uint32_t flags)
{
    uint32_t stamp;

    if (queue.added == 0) {
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = gfx2_reserve(0, 0, true);
    if (status != CONS32_DEVICE_OK) {
        gfx_state.queue_open = status == CONS32_DEVICE_BUSY;
        return status;
    }
    queue.count = queue.added;
    queue.next = 0;
    queue.added = 0;
    status = gfx2_queue_feed();
    if (queue.next < queue.count) {
        queue.owed = true;
        queue.spread = true;
        queue.first = gfx2_state.issued;
        return CONS32_DEVICE_OK;
    }
    if (status == CONS32_DEVICE_OK && flags == 0) {
        status = gfx2_flush(0, &stamp);
        if (status == CONS32_DEVICE_BUSY) {
            queue.owed = true; /* a copy window that the caller could not wait out */
            status = CONS32_DEVICE_OK;
        }
    }
    return status;
}

/* gfx_frame_wait under the V2 driver. A fence from the first frame of a spread queue on waits
 * for its last frame too, which the driver commits on the way. */
Cons32DeviceStatus gfx2_queue_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms)
{
    uint32_t deadline = *CONS32_VIDEO_FRAME + gfx_timeout_frames(timeout_ms);

    gfx2_queue_pump();
    if (!queue.spread || !GFX2_REACHED(fence, queue.first) ||
        !GFX2_REACHED(gfx2_state.issued, fence) ||
        (!queue.owed && GFX2_REACHED(fence, queue.last))) {
        return gfx2_wait(fence, event, timeout_ms);
    }
    for (;;) {
        Cons32DeviceStatus status = CONS32_DEVICE_PENDING;

        if (!queue.owed) {
            status = gfx2_wait(GFX2_REACHED(fence, queue.last) ? fence : queue.last, event, 0);
        }
        if (status != CONS32_DEVICE_PENDING || timeout_ms == 0 || __builtin_rdctx(7) == 0 ||
            (timeout_ms != 0xffffffffu && GFX2_REACHED(*CONS32_VIDEO_FRAME, deadline))) {
            return status;
        }
        gfx_wait(GFX2_WAIT_HINT());
        gfx2_queue_pump();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
