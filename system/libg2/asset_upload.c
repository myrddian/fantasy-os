/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

/* An asset's bytes and description (spec/abi/libg2-v1.md#assets). An upload is the library's
 * own loop over chunks of at most 1,024 bytes (design, Guarded spans; plan ruling N2): each
 * chunk is one guarded span around gfx2_upload_step or gfx2_pack_send(false), which never
 * sleep, and the waits of host.c come between spans. gfx2_upload and gfx2_upload_rows are not
 * called: their loops sleep between unguarded chunks. */

#define CHUNK_BYTES CONS32_GFX2_UPLOAD_CHUNK
#define OPEN_LOCKED 4u
#define BUSY_YIELDS 1024u /* a busy window is a copy window or a draining chunk: edges long */
#define MAX_SIDE 4096u

/* What one span saw: the send's status, and the OPEN result and GFX_CONTROL read inside it. */
typedef struct {
    Cons32DeviceStatus status;
    uint32_t result, control;
} Sent;

/* One chunk in one guarded span. A packed chunk was packed before the span opened, so the span
 * holds only the OPEN and the block store. */
static Sent chunk_span(uint32_t vram, const uint8_t *bytes, uint32_t count, bool direct)
{
    Sent sent = {CONS32_DEVICE_OK, 0, 0};
    uint32_t enabled = g2_guard_begin(&sent.status);

    if (sent.status == CONS32_DEVICE_OK) {
        sent.status = direct ? gfx2_upload_step(vram, bytes, count) : gfx2_pack_send(false);
        sent.result = CONS32_GFX2_UPLOAD_RESULT(*CONS32_GFX2_UPLOAD_STATUS);
        sent.control = *CONS32_GFX2_CONTROL;
    }
    g2_guard_end(enabled);
    return sent;
}

/* The wait after a refused OPEN. A lock ends at the latest when the frame in flight is
 * published, so it is waited a frame at a time, at most G2_SETTLE_FRAMES; a list that runs
 * freely, with neither STOP nor ONCE, keeps its lock, and the upload is REFUSED at once. A busy
 * window is yielded. Where the task cannot sleep the upload is BUSY. */
static Cons32DeviceStatus refused_wait(const Sent *sent, uint32_t *frames, uint32_t *yields)
{
    if (__builtin_rdctx(7) == 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (sent->result != OPEN_LOCKED) {
        if (++*yields > BUSY_YIELDS) {
            return CONS32_DEVICE_BUSY;
        }
        gfx_wait(CONS32_GFX_WAIT_NONE);
        return CONS32_DEVICE_OK;
    }
    if ((sent->control & (CONS32_GFX2_STOP | CONS32_GFX2_ONCE)) == 0) {
        return CONS32_DEVICE_REFUSED;
    }
    if (++*frames > G2_SETTLE_FRAMES) {
        return CONS32_DEVICE_IO;
    }
    gfx_wait(CONS32_GFX_WAIT_FRAME);
    return CONS32_DEVICE_OK;
}

/* One chunk, sent when the device takes it. Bytes a block store cannot read in place (not
 * word-aligned, or in the data-stack homes) are packed first. */
Cons32DeviceStatus g2_upload_chunk(uint32_t vram, const uint8_t *bytes, uint32_t count)
{
    bool direct = gfx2_upload_direct(bytes, count);
    uint32_t frames = 0, yields = 0;

    if (!direct) {
        gfx2_pack_begin(vram);
        gfx2_pack_add(bytes, count, 0);
    }
    for (;;) {
        Sent sent = chunk_span(vram, bytes, count, direct);
        if (sent.status != CONS32_DEVICE_BUSY) {
            return sent.status;
        }
        Cons32DeviceStatus status = refused_wait(&sent, &frames, &yields);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
}

/* The session first, then the arguments: a call that returns INVALID has sent nothing. *done
 * is the bytes written, a multiple of 1,024 unless the whole range went. */
Cons32DeviceStatus g2_asset_upload(uint32_t asset, uint32_t offset, const uint8_t *bytes,
                                   uint32_t length, uint32_t *done)
{
    Cons32DeviceStatus status = g2_access();
    uint32_t sent = 0;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    G2Asset *entry = g2_asset_entry(asset);
    if (entry == NULL || ((offset | length) & 3u) != 0 || offset > entry->bytes ||
        length > entry->bytes - offset || !g2_byte_buffer(bytes, length) ||
        (done != NULL && !g2_word_buffer(done, sizeof(*done)))) {
        return CONS32_DEVICE_INVALID;
    }
    while (sent < length && status == CONS32_DEVICE_OK) {
        uint32_t count = length - sent > CHUNK_BYTES ? CHUNK_BYTES : length - sent;
        status = g2_upload_chunk(entry->vram + offset + sent, bytes + sent, count);
        if (status == CONS32_DEVICE_OK) {
            sent += count;
        }
    }
    if (status == CONS32_DEVICE_OK && length != 0) {
        entry->lost = false;
    }
    if (done != NULL) {
        *done = sent;
    }
    return status;
}

/* Row bytes of a surface, ceil(width x bpp / 8) (spec/graphics/command-list-v1.md#descriptors). */
static uint32_t row_bytes(uint32_t width, uint32_t format)
{
    return format == CONS32_G2_1BPP ? (width + 7u) / 8u : width;
}

/* No epoch test: a surface description is the program's and stays through LOST. Its extent,
 * (height - 1) x stride + row bytes, lies inside the asset's bytes. */
Cons32DeviceStatus g2_asset_surface(uint32_t asset, uint32_t width, uint32_t height,
                                    uint32_t stride, uint32_t format)
{
    if (!g2_state.open || g2_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    G2Asset *entry = g2_asset_entry(asset);
    if (entry == NULL || (format != CONS32_G2_1BPP && format != CONS32_G2_8BPP) || width == 0 ||
        width > MAX_SIDE || height == 0 || height > MAX_SIDE) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t row = row_bytes(width, format);
    if (stride < row || row > entry->bytes ||
        (height > 1u && stride > (entry->bytes - row) / (height - 1u))) {
        return CONS32_DEVICE_INVALID;
    }
    entry->width = width;
    entry->height = height;
    entry->stride = stride;
    entry->format = format;
    return CONS32_DEVICE_OK;
}

/* Lost by the mark, or because the epoch has moved on since the session recorded it. */
bool g2_asset_resolve(uint32_t asset, Cons32G2Asset *out)
{
    const G2Asset *entry = g2_asset_entry(asset);

    if (entry == NULL) {
        return false;
    }
    out->vram = entry->vram;
    out->bytes = entry->bytes;
    out->width = entry->width;
    out->height = entry->height;
    out->stride = entry->stride;
    out->format = entry->format;
    out->lost = entry->lost || g2_epoch_now() != g2_state.epoch ? 1u : 0u;
    return true;
}

/* No epoch test, so a program that got LOST can ask which assets to upload again. */
Cons32DeviceStatus g2_asset_info(uint32_t asset, Cons32G2Asset *out)
{
    if (!g2_state.open || g2_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    if (!g2_word_buffer(out, sizeof(*out)) || !g2_asset_resolve(asset, out)) {
        return CONS32_DEVICE_INVALID;
    }
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
