/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <stdlib.h>
#include <string.h>

/* The queue under the V2 driver (spec/abi/libgfx-v3.md#the-queue). gfx_queue_add keeps each
 * entry in RAM as one transfer (v2_queue_entry.c), apart from the batch and never split into
 * bands. The submit appends the entries to the batch, after what was drawn before it. With 0 it
 * then flushes; with CONS32_GFX_AT_VBLANK the entries stay in the batch for its next flush,
 * which is where a V1 present, waiting for the Blitter, leaves them.
 *
 * A queue with more entries than the batch has room for is spread over frames (ruling L6). The
 * submit returns with the first batch committed. The entries that are left go first into each
 * batch that is taken after it, so later drawing still follows them. A flush waits for them to
 * be in a batch, so its fence is the queue's last frame. The driver has no interrupt, so where
 * the program does not flush, it commits the last batch itself from gfx_frame_wait and
 * gfx_wait_frame. */

typedef struct {
    Gfx2QueueEntry *entries; /* CONS32_GFX_QUEUE_LIMIT of them, from the session's first begin */
    uint32_t added; /* the entries of the open queue */
    uint32_t count, next; /* the submitted queue, and its first entry that no batch has yet */
    uint32_t batch; /* the batch that took its last entry */
    bool owed; /* the driver is to commit that batch itself */
    bool feeding;
} Queue;

static Queue queue;

void gfx2_queue_reset(void)
{
    if (queue.entries != NULL) {
        free(queue.entries);
    }
    memset(&queue, 0, sizeof(queue));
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
        queue.entries = malloc(CONS32_GFX_QUEUE_LIMIT * sizeof(Gfx2QueueEntry));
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
    Gfx2QueueEntry entry;
    bool drawn;

    if (!gfx_state.queue_open || !gfx2_queue_entry(blit, op, &entry, &drawn)) {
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
        status = gfx2_queue_record(&queue.entries[queue.next]);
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
    uint32_t stamp;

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
    }
}

/* The first batch of a queue that it could not hold. When its commit found a copy window open
 * or an upload draining, the batch is still open and full: the commit is tried again until it is
 * written. Then its PENDING span is run, as gfx2_commit runs it, so the frame starts at the
 * next vertical blank whatever the program calls next. A caller that can sleep yields between
 * tries; both waits end within a copy window's 5,120 edges. With interrupts off the retry ends
 * there only because one entry always fits an empty batch: the feed is then busy for the
 * window alone, never for an entry that no commit could make room for. */
static void commit_first(void)
{
    bool sleeps = __builtin_rdctx(7) != 0;

    while (queue.next < queue.count && gfx2_batch_id() != 0 &&
           gfx2_queue_feed() == CONS32_DEVICE_BUSY && gfx2_batch_id() != 0) {
        if (sleeps) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
    while (gfx2_commit_settle() == CONS32_DEVICE_PENDING) {
        if (sleeps) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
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
        commit_first();
        queue.owed = queue.next < queue.count || gfx2_batch_id() == queue.batch;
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

/* gfx_frame_wait under the V2 driver: gfx2_wait, after the commit that the driver owes a queue.
 * A fence that the session did not issue is refused before anything is committed. */
Cons32DeviceStatus gfx2_queue_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms)
{
    if (GFX2_REACHED(gfx2_state.issued, fence) && GFX2_REACHED(fence, gfx2_state.base)) {
        gfx2_queue_pump();
    }
    return gfx2_wait(fence, event, timeout_ms);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
