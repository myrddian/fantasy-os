/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* Uploads (spec/abi/libgfx-v3.md#uploads-refusal-and-retry, spec/devices/mmio-v14-upload.md).
 * A chunk is one OPEN and one block store of at most 256 words to the window, in one span with
 * interrupts off, so no other task's upload falls inside it. An upload is a word-aligned range
 * of whole words. Bytes that are not word-aligned in RAM, or that lie in the data-stack homes,
 * which a block store may not read, go through the chunk buffer, and so do rows that must be
 * packed. */

#define CHUNK_BYTES CONS32_GFX2_UPLOAD_CHUNK
#define OPEN_RANGE 3u
#define OPEN_LOCKED 4u
#define PUSH_REFUSED 5u /* not an OPEN result: the window refused a push */
#define IDLE_TRIES 2u /* tries at a destination that a stopped, idle device still locks */
#define DRAIN_POLLS 4u /* the FIFO holds two words at most, four edges of draining */

typedef struct {
    uint32_t vram; /* where the packed bytes go, */
    uint32_t fill; /* and how many of them the buffer holds */
    uint32_t words[CHUNK_BYTES / 4u];
} ChunkBuffer;

static ChunkBuffer buffer;

/* One chunk. Returns the result of its OPEN, 0 for accepted. A refused push ends the upload it
 * opened, which the device then drains as far as it went. */
static uint32_t chunk(uint32_t vram, const uint32_t *words, uint32_t bytes)
{
    uint32_t enabled = gfx_irq_save();

    *CONS32_GFX2_UPLOAD_DEST = vram;
    *CONS32_GFX2_UPLOAD_LENGTH = bytes;
    *CONS32_GFX2_UPLOAD_CONTROL = CONS32_GFX2_UPLOAD_OPEN;
    uint32_t result = CONS32_GFX2_UPLOAD_RESULT(*CONS32_GFX2_UPLOAD_STATUS);
    if (result == 0 &&
        __builtin_movew((volatile uint32_t *)CONS32_GFX2_UPLOAD_WINDOW, words, bytes / 4u) != 0) {
        *CONS32_GFX2_UPLOAD_CONTROL = CONS32_GFX2_UPLOAD_ABORT;
        result = PUSH_REFUSED;
    }
    gfx_irq_restore(enabled);
    return result;
}

/* What to do about a locked destination. The lock is the pending set's, or the active set's
 * while the device is not stopped: it clears when a frame starts that does not name the pages,
 * and at the latest when the frame in flight is published and the device stops. So the caller
 * tries again after each vertical blank. A list that runs freely, with neither STOP nor ONCE,
 * keeps its lock for good, and a session that lost its display has nothing to upload for. A
 * stopped, idle device holds no lock: OK then asks for another try at once, and `idle` counts
 * those, so that a lock which the device should not have cannot spin the caller. */
static Cons32DeviceStatus lock_wait(uint32_t *idle)
{
    /* A commit made by a step still needs its PENDING span before its frame can start. */
    Cons32DeviceStatus settled = gfx2_commit_settle();
    uint32_t control = *CONS32_GFX2_CONTROL;
    uint32_t status = *CONS32_GFX2_STATUS;
    uint32_t commit = CONS32_GFX2_COMMIT_STATE(status);

    if (settled != CONS32_DEVICE_OK && settled != CONS32_DEVICE_PENDING) {
        return settled;
    }
    if ((control & (CONS32_GFX2_STOP | CONS32_GFX2_ONCE)) == 0) {
        return CONS32_GFX_REFUSED;
    }
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if ((control & CONS32_GFX2_STOP) != 0 &&
        CONS32_GFX2_FRAME_STATE(status) == CONS32_GFX2_FRAME_IDLE &&
        commit != CONS32_GFX2_COMMIT_VALIDATING && commit != CONS32_GFX2_COMMIT_PENDING) {
        return ++*idle > IDLE_TRIES ? CONS32_DEVICE_IO : CONS32_DEVICE_OK;
    }
    gfx_wait(GFX2_WAIT_HINT());
    return CONS32_DEVICE_OK;
}

/* Sends one chunk. Busy and locked are waited on where the caller can sleep. */
static Cons32DeviceStatus send(uint32_t vram, const uint32_t *words, uint32_t bytes, bool sleeps)
{
    uint32_t idle = 0;

    sleeps = sleeps && __builtin_rdctx(7) != 0;
    for (;;) {
        uint32_t result = chunk(vram, words, bytes);
        if (result == 0) {
            return CONS32_DEVICE_OK;
        }
        if (result == OPEN_RANGE) {
            return CONS32_DEVICE_IO;
        }
        if (result == PUSH_REFUSED) {
            return CONS32_DEVICE_REFUSED;
        }
        if (!sleeps) {
            return CONS32_DEVICE_BUSY;
        }
        if (result == OPEN_LOCKED) {
            Cons32DeviceStatus status = lock_wait(&idle);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        } else {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
}

/* Whether a block operation may read the bytes: not in the live data-stack homes. */
static bool block_readable(const uint8_t *bytes, uint32_t length)
{
    uint32_t address = (uint32_t)bytes;
    uint32_t base = __builtin_rdctx(3);
    uint32_t limit = __builtin_rdctx(2);

    return !(address < base && (address >= limit || length > limit - address));
}

bool gfx2_upload_direct(const uint8_t *bytes, uint32_t length)
{
    return ((uint32_t)bytes & 3u) == 0 && block_readable(bytes, length);
}

/* Bytes into the chunk buffer with a block move, about 8 edges a byte, or one at a time where a
 * block move may not read them. */
static void buffer_bytes(uint8_t *packed, const uint8_t *bytes, uint32_t count)
{
    if (count != 0 && block_readable(bytes, count)) {
        (void)__builtin_moveb(packed, bytes, count);
    } else {
        memcpy(packed, bytes, count);
    }
}

/* The words of the next chunk: the caller's own, or a copy in the buffer. */
static const uint32_t *chunk_words(const uint8_t *bytes, uint32_t count)
{
    if (gfx2_upload_direct(bytes, count)) {
        return (const uint32_t *)bytes;
    }
    buffer_bytes((uint8_t *)buffer.words, bytes, count);
    return buffer.words;
}

Cons32DeviceStatus gfx2_upload_step(uint32_t vram, const uint8_t *bytes, uint32_t length)
{
    uint32_t count = length > CHUNK_BYTES ? CHUNK_BYTES : length;

    return send(vram, chunk_words(bytes, count), count, false);
}

Cons32DeviceStatus gfx2_upload(uint32_t vram, const uint8_t *bytes, uint32_t length,
                               uint32_t *done)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;
    uint32_t sent = 0;

    while (sent < length && status == CONS32_DEVICE_OK) {
        uint32_t count = length - sent > CHUNK_BYTES ? CHUNK_BYTES : length - sent;
        status = send(vram + sent, chunk_words(bytes + sent, count), count, true);
        if (status == CONS32_DEVICE_OK) {
            sent += count;
        }
    }
    if (done) {
        *done = sent;
    }
    return status;
}

/* Whether no upload is open or draining. A chunk's last words drain within four edges of its
 * span, so this is busy only while another task's upload is open. */
Cons32DeviceStatus gfx2_uploads_drained(void)
{
    for (uint32_t poll = 0; poll < DRAIN_POLLS; poll++) {
        if (CONS32_GFX2_UPLOAD_STATE(*CONS32_GFX2_UPLOAD_STATUS) == CONS32_GFX2_UPLOAD_IDLE) {
            return CONS32_DEVICE_OK;
        }
    }
    return CONS32_DEVICE_BUSY;
}

void gfx2_pack_begin(uint32_t vram)
{
    buffer.vram = vram;
    buffer.fill = 0;
}

uint32_t gfx2_pack_room(void)
{
    return CHUNK_BYTES - buffer.fill;
}

/* Packs count bytes and then zeros, which the caller keeps within the room. */
void gfx2_pack_add(const uint8_t *bytes, uint32_t count, uint32_t zeros)
{
    uint8_t *packed = (uint8_t *)buffer.words + buffer.fill;

    buffer_bytes(packed, bytes, count);
    for (uint32_t i = 0; i < zeros; i++) {
        packed[count + i] = 0;
    }
    buffer.fill += count + zeros;
}

/* Sends what is packed, whole words, as one chunk, and moves on in VRAM. */
Cons32DeviceStatus gfx2_pack_send(bool sleeps)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (buffer.fill != 0) {
        status = send(buffer.vram, buffer.words, buffer.fill, sleeps);
    }
    if (status == CONS32_DEVICE_OK) {
        buffer.vram += buffer.fill;
        buffer.fill = 0;
    }
    return status;
}

/* One row into the buffer: its bytes, then zeros up to the pitch. The caller has made room. */
static void pack_row(const uint8_t *bytes, uint32_t width, uint32_t pitch, bool block)
{
    uint8_t *packed = (uint8_t *)buffer.words + buffer.fill;

    if (block) {
        (void)__builtin_moveb(packed, bytes, width);
    } else {
        memcpy(packed, bytes, width);
    }
    for (uint32_t i = width; i < pitch; i++) {
        packed[i] = 0;
    }
    buffer.fill += pitch;
}

/* Rows of `width` bytes, `stride` apart in RAM, to rows `pitch` apart in VRAM, each padded with
 * zero bytes to the pitch, which is a multiple of 4 and at most a chunk. Rows that already lie so
 * in RAM go as one range. The others are packed, whole rows to a chunk. */
Cons32DeviceStatus gfx2_upload_rows(uint32_t vram, const uint8_t *source, uint32_t stride,
                                    uint32_t width, uint32_t rows, uint32_t pitch)
{
    bool block = block_readable(source, (rows - 1u) * stride + width);

    if (stride == pitch && width == pitch) {
        return gfx2_upload(vram, source, rows * pitch, NULL);
    }
    gfx2_pack_begin(vram);
    for (uint32_t row = 0; row < rows; row++) {
        if (CHUNK_BYTES - buffer.fill < pitch) {
            Cons32DeviceStatus status = gfx2_pack_send(true);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
        pack_row(source + row * stride, width, pitch, block);
    }
    return gfx2_pack_send(true);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
