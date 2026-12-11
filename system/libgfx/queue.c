/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The descriptor queue (spec/abi/libgfx-v1.md#blitter-v2, peripherals v11), which is the V1
 * driver's: under the V2 driver each call branches to v2_queue.c. Entries are clipped
 * and split into bands like the synchronous calls, so no queued command holds the Blitter's
 * locks for more than GFX_BAND_EDGES, and are written as 12-word descriptors into a 12 KiB
 * scratch extent the session reserves on its first queue. The Blitter reads each one only when
 * its fetch comes. */

static volatile uint32_t *descriptor(uint32_t index)
{
    return (volatile uint32_t *)(gfx_state.queue_base + GFX_DESCRIPTOR_BYTES * index);
}

/* Writes `command` as the descriptor at `d`, linked to the one after it. */
void gfx_descriptor_store(volatile uint32_t *d, const GfxCommand *command)
{
    d[0] = command->source.base;
    d[1] = command->destination.base;
    d[2] = command->source.xy;
    d[3] = command->destination.xy;
    d[4] = command->source.stride;
    d[5] = command->destination.stride;
    d[6] = command->size;
    d[7] = command->color;
    d[8] = command->mode;
    d[9] = command->end;
    d[10] = command->operation;
    d[11] = (uint32_t)(d + GFX_DESCRIPTOR_BYTES / 4u);
}

/* Writes descriptor `index`, linked to the next one. Submit ends the chain. */
static void store(uint32_t index, const GfxCommand *command)
{
    gfx_descriptor_store(descriptor(index), command);
}

/* A queued entry adds its bands after the committed count, and commits them only if all fit. */
typedef struct {
    uint32_t count;
    bool full;
    bool raster_only;
} GfxQueueDraft;

static void append(GfxQueueDraft *draft, const GfxCommand *command)
{
    if (draft->count == CONS32_GFX_QUEUE_LIMIT) {
        draft->full = true;
        return;
    }
    bool needs_source = command->operation != CONS32_BLIT_FILL &&
                        command->operation != CONS32_BLIT_LINE;
    if (command->destination.base != gfx_state.raster_base ||
        (needs_source && command->source.base != gfx_state.raster_base)) {
        draft->raster_only = false;
    }
    store(draft->count++, command);
}

static void add_rectangles(GfxQueueDraft *draft, const Cons32GfxBlit *blit, uint32_t op)
{
    GfxSurface source, destination;
    GfxBox box;
    int32_t sx, sy;
    if (op == CONS32_GFX_QUEUE_FILL) {
        gfx_surface(blit->destination, &destination);
        source = destination;
        GfxBox area = gfx_box(blit->destination_x, blit->destination_y, blit->width, blit->height);
        GfxBox limit = gfx_box(0, 0, destination.width, destination.height);
        box = gfx_intersect(&area, &limit);
        if (destination.raster) {
            box = gfx_intersect(&box, &gfx_state.clip);
        }
        sx = 0;
        sy = 0;
    } else {
        gfx_blit_clip(blit, &source, &destination, &box, &sx, &sy);
    }
    if (gfx_empty(&box)) {
        return;
    }

    uint32_t width = (uint32_t)(box.right - box.left);
    uint32_t height = (uint32_t)(box.bottom - box.top);
    uint32_t operands = op == CONS32_GFX_QUEUE_FILL ? 1u : 2u;
    bool reverse = op != CONS32_GFX_QUEUE_FILL && source.base == destination.base &&
                   (box.top > sy || (box.top == sy && box.left > sx));
    for (uint32_t done = 0; done < height;) {
        uint32_t rows = gfx_band_rows(width, height - done, operands);
        int32_t top = (int32_t)(reverse ? height - done - rows : done);
        GfxCommand command = {
            {0, 0, 0},
            gfx_operand(&destination, box.left, box.top + top),
            CONS32_PACK_XY(width, rows),
            op == CONS32_GFX_QUEUE_COPY ? 0u : blit->key,
            gfx_state.logic,
            0,
            op,
        };
        if (op != CONS32_GFX_QUEUE_FILL) {
            command.source = gfx_operand(&source, sx, sy + top);
        }
        append(draft, &command);
        done += rows;
    }
}

/* An expand's key holds the foreground in bits 7:0 and the background in bits 15:8, and bit 16
 * skips the background. The source is a 1-bit bitmap from its origin. */
static bool add_expand(GfxQueueDraft *draft, const Cons32GfxBlit *blit)
{
    GfxExpand e;
    uint32_t bg = (blit->key & CONS32_BLIT_TRANSPARENT) ? CONS32_GFX_TRANSPARENT
                                                         : (blit->key >> 8) & 255u;
    if (blit->destination != CONS32_GFX_RASTER || blit->source_x != 0 || blit->source_y != 0 ||
        blit->key > 0x1ffffu ||
        !gfx_expand_resolve(blit->destination_x, blit->destination_y, blit->source, blit->width,
                            blit->height, blit->key & 255u, bg, &e)) {
        return false;
    }
    if (gfx_empty(&e.box)) {
        return true;
    }
    if (!gfx_expand_hardware(&e)) {
        return false;
    }
    uint32_t height = (uint32_t)(e.box.bottom - e.box.top);
    for (uint32_t row = 0; row < height;) {
        GfxCommand command;
        row += gfx_expand_band(&e, row, &command);
        append(draft, &command);
    }
    return true;
}

/* A line runs from the destination point to the source point in colour `key`, on the raster
 * with the session clip at the whole page. */
static bool add_line(GfxQueueDraft *draft, const Cons32GfxBlit *blit)
{
    int32_t x0 = blit->destination_x;
    int32_t y0 = blit->destination_y;
    if (blit->destination != CONS32_GFX_RASTER || blit->key > 255u ||
        !gfx_coordinates(x0, y0) || !gfx_coordinates(blit->source_x, blit->source_y) ||
        !gfx_line_hardware(x0, y0, blit->source_x, blit->source_y)) {
        return false;
    }
    GfxCommand command = gfx_line_command(x0, y0, blit->source_x, blit->source_y, blit->key);
    append(draft, &command);
    return true;
}

bool gfx_queue_rectangles_valid(const Cons32GfxBlit *blit, uint32_t op)
{
    GfxSurface source, destination;
    if (!gfx_area_valid(blit->destination_x, blit->destination_y, blit->width, blit->height) ||
        !gfx_surface(blit->destination, &destination) ||
        (op != CONS32_GFX_QUEUE_COPY && blit->key > 255u)) {
        return false;
    }
    if (op == CONS32_GFX_QUEUE_FILL) {
        return !destination.raster || gfx_state.route != 0;
    }
    return gfx_coordinates(blit->source_x, blit->source_y) && gfx_surface(blit->source, &source) &&
           ((!source.raster && !destination.raster) || gfx_state.route != 0);
}

Cons32DeviceStatus gfx_queue_begin(void)
{
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_queue_begin();
    }
    if (gfx_state.queue_handle == 0) {
        GfxSurface area;
        status = gfx_bitmap_alloc(1024u, GFX_QUEUE_ROWS, &gfx_state.queue_handle);
        if (status != CONS32_DEVICE_OK) {
            gfx_state.queue_handle = 0;
            return status;
        }
        gfx_surface(gfx_state.queue_handle, &area);
        gfx_state.queue_base = area.base;
    }
    /* A queue still running reads the descriptor area, so the new one waits for its end. */
    status = gfx_drain();
    if (status == CONS32_DEVICE_OK) {
        gfx_queue_close_seq();
        gfx_state.queue_count = 0;
        gfx_state.queue_open = true;
        gfx_state.queue_raster_only = true;
    }
    return status;
}

Cons32DeviceStatus gfx_queue_add(const Cons32GfxBlit *blit, uint32_t op)
{
    if (!gfx_word_buffer(blit, sizeof(*blit)) || op < CONS32_GFX_QUEUE_COPY ||
        op > CONS32_GFX_QUEUE_LINE) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_queue_add(blit, op);
    }
    GfxQueueDraft draft = {gfx_state.queue_count, false, gfx_state.queue_raster_only};
    bool valid = gfx_state.queue_open;
    if (valid && op == CONS32_GFX_QUEUE_EXPAND) {
        valid = add_expand(&draft, blit);
    } else if (valid && op == CONS32_GFX_QUEUE_LINE) {
        valid = add_line(&draft, blit);
    } else if (valid) {
        valid = gfx_queue_rectangles_valid(blit, op);
        if (valid) {
            add_rectangles(&draft, blit, op);
        }
    }
    if (!valid) {
        return CONS32_DEVICE_INVALID;
    }
    if (draft.full) {
        return CONS32_DEVICE_NO_SPACE;
    }
    gfx_state.queue_count = draft.count;
    gfx_state.queue_raster_only = draft.raster_only;
    return CONS32_DEVICE_OK;
}

/* Starts the queue once the Blitter and renderer are idle, at once or at the next vertical
 * blank. It returns when the queue is accepted; BlitWait or any later Blitter call waits for it. */
Cons32DeviceStatus gfx_queue_submit(uint32_t flags)
{
    if (flags > CONS32_GFX_AT_VBLANK) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK || !gfx_state.queue_open) {
        return status != CONS32_DEVICE_OK ? status : CONS32_DEVICE_INVALID;
    }
    gfx_state.queue_open = false;
    /* The V2 driver keeps its entries, and their count, itself (v2_queue.c): its sessions leave
     * queue_count at 0, so the V1 driver's submit meets no test of the driver on its way. */
    if (gfx_state.queue_count == 0) {
        return GFX_V2() ? gfx2_queue_submit(flags) : CONS32_DEVICE_OK;
    }
    descriptor(gfx_state.queue_count - 1u)[11] = 0;
    if (gfx_queue_try_seq(flags, &status)) {
        return status;
    }
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_guard(true);
        if (status == CONS32_DEVICE_OK) {
            *CONS32_BLIT_QUEUE_CONTROL = flags;
            *CONS32_BLIT_QUEUE = (uint32_t)descriptor(0);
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
