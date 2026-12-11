/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* gfx_raster_copy under the V2 driver (spec/abi/libgfx-v3.md#what-callers-observe, item 6): the
 * rows are uploaded to raster staging and one replace COPY places them, so the copy is whole or
 * absent. There is no clipping and no logic mode, as under V1.
 *
 * How the rows lie in staging is the driver's choice. Rows that start on the same byte of a word
 * are uploaded from where they are, from the word that holds their first byte, and the COPY skips
 * the bytes before it: as one range when the rows are close together in RAM, else a row at a
 * time. Narrow rows, and rows a block store cannot read in place, are packed, since an OPEN for
 * each would cost more than copying them. */

#define DIRECT_WIDTH 64u /* rows narrower than this are packed */
#define JOIN_BYTES 128u /* rows this close together in RAM are uploaded as one range */
#define ATTEMPTS 4u

typedef struct {
    uint32_t pitch; /* bytes from one staged row to the next */
    uint32_t lead; /* bytes before the first pixel in each staged row */
    uint32_t row; /* bytes uploaded for a row */
    uint32_t bytes; /* the staged extent */
    bool direct; /* uploaded from where the rows are */
} Layout;

static Layout layout(const uint8_t *source, uint32_t stride, uint32_t width, uint32_t height)
{
    Layout l = {(width + 3u) & ~3u, 0, (width + 3u) & ~3u, 0, false};
    uint32_t lead = (uint32_t)source & 3u;
    uint32_t row = (lead + width + 3u) & ~3u;

    if ((stride & 3u) == 0 && width >= DIRECT_WIDTH &&
        gfx2_upload_direct(source - lead, (height - 1u) * stride + row)) {
        l.direct = true;
        l.lead = lead;
        l.row = row;
        l.pitch = stride >= row && stride - row <= JOIN_BYTES ? stride : row;
    }
    l.bytes = (height - 1u) * l.pitch + l.row;
    return l;
}

static Cons32DeviceStatus rows_upload(uint32_t vram, const uint8_t *source, uint32_t stride,
                                      uint32_t width, uint32_t height, const Layout *l)
{
    const uint8_t *first = source - l->lead;
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (!l->direct) {
        return gfx2_upload_rows(vram, source, stride, width, height, l->pitch);
    }
    if (l->pitch == stride) {
        return gfx2_upload(vram, first, l->bytes, NULL);
    }
    for (uint32_t row = 0; row < height && status == CONS32_DEVICE_OK; row++) {
        status = gfx2_upload(vram + row * l->pitch, first + row * stride, l->row, NULL);
    }
    return status;
}

/* gfx_raster_copy after its checks. The transfer, its staging and its surface are taken in one
 * batch before any byte is uploaded: a batch without room for them is flushed, and staging that
 * the frame in flight still locks is free after one more frame. */
Cons32DeviceStatus gfx2_raster_copy(int32_t x, int32_t y, const uint8_t *source, uint32_t stride,
                                    uint32_t width, uint32_t height)
{
    Layout l = layout(source, stride, width, height);
    GfxSurface staged = {0, l.pitch, l.lead + width, height, false};
    Gfx2Transfer copy = {GFX2_OP_COPY, 0, GFX2_SLOT_RASTER, CONS32_PACK_XY(l.lead, 0),
                         CONS32_PACK_XY(x, y), CONS32_PACK_XY(width, height), 0,
                         CONS32_GFX_REPLACE, 0};

    for (uint32_t attempt = 0; attempt < ATTEMPTS && copy.source == 0; attempt++) {
        Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(&copy), true);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        staged.base = gfx2_stage(l.bytes);
        if (staged.base != 0) {
            copy.source = gfx2_surface(&staged, GFX2_FORMAT_8BPP);
        }
        if (copy.source == 0) {
            status = gfx2_flush_full(true);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
    }
    if (copy.source == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }
    Cons32DeviceStatus status = rows_upload(staged.base, source, stride, width, height, &l);
    if (status == CONS32_DEVICE_OK) {
        gfx2_append(&copy);
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
