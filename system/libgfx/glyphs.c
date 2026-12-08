/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_block.h>

/* The glyph plane (spec/abi/libgfx-v1.md#glyph-plane, ADR 0030): plain C over the registers,
 * the map and glyph RAM. Neither memory is locked by the Blitter or by routing, so the calls
 * also work while a LIBGFX operation is admitted. */

#define GLYPH_COPY_BATCH (4u * GFX_BATCH)
#define GLYPH_FONT_LIMIT 0xFFFu
#define GLYPH_STRIDE_LIMIT 65536u /* cells from one source row to the next; keeps the span in 32 bits */

/* An open session in a 1024 mode that is not closing. A pane or scene session refuses the
 * plane. */
static Cons32DeviceStatus glyph_session(void)
{
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened || gfx_state.job.kind == GFX_CLOSE) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane || gfx_state.scene) {
        return CONS32_GFX_REFUSED;
    }
    return gfx_state.raster == 1u ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

/* Native block moves in batches that gfx_copy_bytes can stage from data-stack homes. */
static Cons32DeviceStatus copy_in(volatile uint8_t *target, const uint8_t *source, uint32_t length)
{
    while (length != 0) {
        uint32_t count = length < GLYPH_COPY_BATCH ? length : GLYPH_COPY_BATCH;
        Cons32DeviceStatus status = gfx_copy_bytes(target, source, count);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        target += count;
        source += count;
        length -= count;
    }
    return CONS32_DEVICE_OK;
}

uint32_t gfx_glyph_cell(uint32_t glyph, uint32_t fg, uint32_t bg, uint32_t transparent)
{
    return (glyph & 0xFFFu) | ((fg & 0xFFu) << 12) | ((bg & 0xFFu) << 20) |
           (transparent != 0 ? 1u << 28 : 0u);
}

Cons32DeviceStatus gfx_glyphs(const Cons32GfxGlyphs *config)
{
    Cons32DeviceStatus session = glyph_session();
    if (session != CONS32_DEVICE_OK) {
        return session;
    }
    if (!gfx_word_buffer(config, sizeof(*config)) || config->enabled > 1u ||
        config->cell > CONS32_GFX_GLYPH_16X16 || config->font > GLYPH_FONT_LIMIT ||
        !gfx_coordinates(config->origin_x, config->origin_y)) {
        return CONS32_DEVICE_INVALID;
    }
    if (GFX_PREPARED_BANK_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    *CONS32_GLYPH_FONT = config->font;
    *CONS32_GLYPH_ORIGIN = CONS32_PACK_XY(config->origin_x, config->origin_y);
    *CONS32_GLYPH_CONTROL = config->enabled | (config->cell << 1);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_glyph_cells(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t count)
{
    Cons32DeviceStatus session = glyph_session();
    if (session != CONS32_DEVICE_OK) {
        return session;
    }
    if (x >= CONS32_GLYPH_COLUMNS || y >= CONS32_GLYPH_ROWS || count > CONS32_GLYPH_COLUMNS - x ||
        !gfx_word_buffer(cells, count * 4u)) {
        return CONS32_DEVICE_INVALID;
    }
    volatile uint32_t *target = CONS32_GLYPH_MAP + y * CONS32_GLYPH_COLUMNS + x;
    return copy_in((volatile uint8_t *)target, (const uint8_t *)cells, count * 4u);
}

/* Whether bytes [address, address + length) meet the live data-stack homes, which a MOVER may not
 * read (spec/isa/native-v6.md#rectangle-operations); gfx_copy_bytes stages such a source. */
static bool meets_stack_homes(uint32_t address, uint32_t length)
{
    uint32_t base = __builtin_rdctx(3);
    uint32_t limit = __builtin_rdctx(2);

    return address < base && (address >= limit || length > limit - address);
}

/* Copies rows x count cells, row r from cells + r x stride, into the map from (x, y), with one
 * MOVER, RAM to map, instead of a call a row (spec/abi/libgfx-v2.md#writing-glyph-rows). A source
 * that meets the data-stack homes goes a row at a time through gfx_glyph_cells's staging. */
Cons32DeviceStatus gfx_glyph_rows(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t stride,
                                  uint32_t count, uint32_t rows)
{
    Cons32DeviceStatus session = glyph_session();
    if (session != CONS32_DEVICE_OK) {
        return session;
    }
    if (x >= CONS32_GLYPH_COLUMNS || y >= CONS32_GLYPH_ROWS || count > CONS32_GLYPH_COLUMNS - x ||
        rows > CONS32_GLYPH_ROWS - y || stride < count || stride > GLYPH_STRIDE_LIMIT) {
        return CONS32_DEVICE_INVALID;
    }
    if (count == 0 || rows == 0) {
        return CONS32_DEVICE_OK;
    }
    uint32_t span = ((rows - 1u) * stride + count) * 4u;
    if (!gfx_word_buffer(cells, span)) {
        return CONS32_DEVICE_INVALID;
    }
    volatile uint32_t *target = CONS32_GLYPH_MAP + y * CONS32_GLYPH_COLUMNS + x;
    if (meets_stack_homes((uint32_t)cells, span)) {
        for (; rows > 0; rows--) {
            Cons32DeviceStatus status =
                copy_in((volatile uint8_t *)target, (const uint8_t *)cells, count * 4u);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
            target += CONS32_GLYPH_COLUMNS;
            cells += stride;
        }
        return CONS32_DEVICE_OK;
    }
    Cons32Rect rect;
    cons32_rect_set(&rect, (void *)target, cells, CONS32_GLYPH_COLUMNS * 4u, stride * 4u, count * 4u,
                    rows);
    return cons32_copy_rect(&rect) == 0 ? CONS32_DEVICE_OK : CONS32_DEVICE_REFUSED;
}

/* Moves a w x h rectangle of map cells from (sx, sy) to (dx, dy), a MOVEW a row, map to map. Rows
 * are moved in the order that reads each source row before it is overwritten: top down when the
 * rectangle moves up, bottom up when it moves down. A move within one row is refused when the
 * two ranges overlap, since one MOVEW runs upward. A scroll of a text pane moves its kept rows so
 * instead of writing them again from RAM (spec/abi/libgfx-v2.md#moving-glyph-cells). */
Cons32DeviceStatus gfx_glyph_move(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy, uint32_t w,
                                  uint32_t h)
{
    Cons32DeviceStatus session = glyph_session();
    if (session != CONS32_DEVICE_OK) {
        return session;
    }
    if (dx >= CONS32_GLYPH_COLUMNS || sx >= CONS32_GLYPH_COLUMNS || w > CONS32_GLYPH_COLUMNS - dx ||
        w > CONS32_GLYPH_COLUMNS - sx || dy >= CONS32_GLYPH_ROWS || sy >= CONS32_GLYPH_ROWS ||
        h > CONS32_GLYPH_ROWS - dy || h > CONS32_GLYPH_ROWS - sy) {
        return CONS32_DEVICE_INVALID;
    }
    if (dy == sy && dx != sx && (dx > sx ? dx - sx : sx - dx) < w) {
        return CONS32_DEVICE_INVALID;
    }
    if (w == 0 || h == 0 || (dx == sx && dy == sy)) {
        return CONS32_DEVICE_OK;
    }
    int32_t step = dy > sy ? -(int32_t)CONS32_GLYPH_COLUMNS : (int32_t)CONS32_GLYPH_COLUMNS;
    uint32_t first = dy > sy ? h - 1u : 0u;
    volatile uint32_t *to = CONS32_GLYPH_MAP + (dy + first) * CONS32_GLYPH_COLUMNS + dx;
    volatile uint32_t *from = CONS32_GLYPH_MAP + (sy + first) * CONS32_GLYPH_COLUMNS + sx;
    for (; h > 0; h--) {
        if (__builtin_movew(to, (const uint32_t *)from, w) != 0) {
            return CONS32_DEVICE_REFUSED;
        }
        to += step;
        from += step;
    }
    return CONS32_DEVICE_OK;
}

/* first counts glyphs of the cell size that GLYPH_CONTROL holds, as GLYPH_FONT does. */
Cons32DeviceStatus gfx_glyph_load(uint32_t first, const uint8_t *bits, uint32_t bytes)
{
    static const uint32_t glyph_bytes[4] = {16u, 8u, 32u, 16u}; /* 3 is refused by the device */

    Cons32DeviceStatus session = glyph_session();
    if (session != CONS32_DEVICE_OK) {
        return session;
    }
    uint32_t size = glyph_bytes[(*CONS32_GLYPH_CONTROL >> 1) & 3u];
    if (first >= CONS32_GLYPH_RAM_BYTES / size || bytes > CONS32_GLYPH_RAM_BYTES - first * size ||
        !gfx_input_pointer(bits, bytes)) {
        return CONS32_DEVICE_INVALID;
    }
    return copy_in(CONS32_GLYPH_RAM + first * size, bits, bytes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
