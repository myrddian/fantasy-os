/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The glyph plane, with LIBGFX v1's arguments and checks, and the reads of glyph RAM and Font RAM
 * (spec/abi/libg2-v1.md#palette-and-display). The plane is the 1024 raster's: in the 640 mode its
 * calls are INVALID, as LIBGFX v1's are. Every write is in guarded spans of at most 16 words or
 * 64 bytes. The library keeps the glyph words it wrote last for g2_restore (design ruling V11). */

#define GLYPH_CELL_LIMIT CONS32_G2_GLYPH_16X16
#define GLYPH_FONT_LIMIT 0xFFFu
#define GLYPH_STRIDE_LIMIT 65536u /* cells from one source row to the next */
#define FONT_GLYPHS 256u
#define FONT_GLYPH_BYTES 16u

static Cons32DeviceStatus plane_session(void)
{
    Cons32DeviceStatus status = g2_access();

    if (status == CONS32_DEVICE_OK && g2_state.mode != CONS32_G2_1024) {
        status = CONS32_DEVICE_INVALID;
    }
    return status;
}

static bool origin_valid(int32_t x, int32_t y)
{
    return x >= -32768 && x <= 32767 && y >= -32768 && y <= 32767;
}

Cons32DeviceStatus g2_glyphs(const Cons32G2Glyphs *config)
{
    Cons32DeviceStatus status = plane_session();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!g2_word_buffer(config, sizeof(*config))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32G2Glyphs value = *config;
    if (value.enabled > 1u || value.cell > GLYPH_CELL_LIMIT || value.font > GLYPH_FONT_LIMIT ||
        !origin_valid(value.origin_x, value.origin_y)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        g2_state.glyph[0] = value.enabled | (value.cell << 1);
        g2_state.glyph[1] = value.font;
        g2_state.glyph[2] = CONS32_PACK_XY(value.origin_x, value.origin_y);
        *CONS32_GLYPH_FONT = g2_state.glyph[1];
        *CONS32_GLYPH_ORIGIN = g2_state.glyph[2];
        *CONS32_GLYPH_CONTROL = g2_state.glyph[0];
    }
    g2_guard_end(enabled);
    return status;
}

Cons32DeviceStatus g2_glyph_cells(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t count)
{
    Cons32DeviceStatus status = plane_session();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (x >= CONS32_GLYPH_COLUMNS || y >= CONS32_GLYPH_ROWS || count > CONS32_GLYPH_COLUMNS - x ||
        !g2_word_buffer(cells, count * 4u)) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_words(CONS32_GLYPH_MAP + y * CONS32_GLYPH_COLUMNS + x, cells, count);
}

Cons32DeviceStatus g2_glyph_rows(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t stride,
                                 uint32_t count, uint32_t rows)
{
    Cons32DeviceStatus status = plane_session();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (x >= CONS32_GLYPH_COLUMNS || y >= CONS32_GLYPH_ROWS || count > CONS32_GLYPH_COLUMNS - x ||
        rows > CONS32_GLYPH_ROWS - y || stride < count || stride > GLYPH_STRIDE_LIMIT) {
        return CONS32_DEVICE_INVALID;
    }
    if (count != 0 && rows != 0 && !g2_word_buffer(cells, ((rows - 1u) * stride + count) * 4u)) {
        return CONS32_DEVICE_INVALID;
    }
    volatile uint32_t *target = CONS32_GLYPH_MAP + y * CONS32_GLYPH_COLUMNS + x;

    for (; count != 0 && rows > 0 && status == CONS32_DEVICE_OK; rows--) {
        status = g2_copy_words(target, cells, count);
        target += CONS32_GLYPH_COLUMNS;
        cells += stride;
    }
    return status;
}

static bool move_valid(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h)
{
    if (dx >= CONS32_GLYPH_COLUMNS || sx >= CONS32_GLYPH_COLUMNS || w > CONS32_GLYPH_COLUMNS - dx ||
        w > CONS32_GLYPH_COLUMNS - sx || dy >= CONS32_GLYPH_ROWS || sy >= CONS32_GLYPH_ROWS ||
        h > CONS32_GLYPH_ROWS - dy || h > CONS32_GLYPH_ROWS - sy) {
        return false;
    }
    return !(dy == sy && dx != sx && (dx > sx ? dx - sx : sx - dx) < w);
}

/* Rows go from the end that the move leaves first, so a source row is read before it is
 * written; within a row the source and the target do not overlap. */
Cons32DeviceStatus g2_glyph_move(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy, uint32_t w,
                                 uint32_t h)
{
    Cons32DeviceStatus status = plane_session();

    if (status == CONS32_DEVICE_OK && !move_valid(dx, dy, sx, sy, w, h)) {
        return CONS32_DEVICE_INVALID;
    }
    if (status != CONS32_DEVICE_OK || w == 0 || h == 0 || (dx == sx && dy == sy)) {
        return status;
    }
    int32_t step = dy > sy ? -(int32_t)CONS32_GLYPH_COLUMNS : (int32_t)CONS32_GLYPH_COLUMNS;
    uint32_t first = dy > sy ? h - 1u : 0u;
    volatile uint32_t *to = CONS32_GLYPH_MAP + (dy + first) * CONS32_GLYPH_COLUMNS + dx;
    volatile uint32_t *from = CONS32_GLYPH_MAP + (sy + first) * CONS32_GLYPH_COLUMNS + sx;

    for (; h > 0 && status == CONS32_DEVICE_OK; h--) {
        status = g2_copy_words(to, from, w);
        to += step;
        from += step;
    }
    return status;
}

/* `first` counts glyphs of the cell size the session last set. */
Cons32DeviceStatus g2_glyph_load(uint32_t first, const uint8_t *bits, uint32_t bytes)
{
    static const uint32_t glyph_bytes[4] = {16u, 8u, 32u, 16u};

    Cons32DeviceStatus status = plane_session();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t size = glyph_bytes[(g2_state.glyph[0] >> 1) & 3u];
    if (first >= CONS32_GLYPH_RAM_BYTES / size || bytes > CONS32_GLYPH_RAM_BYTES - first * size ||
        !g2_byte_buffer(bits, bytes)) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_bytes(CONS32_GLYPH_RAM + first * size, bits, bytes);
}

/* The reads work in either mode (Stage 8 ruling K18). */
Cons32DeviceStatus g2_glyph_read(uint32_t offset, uint8_t *bytes, uint32_t length)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (offset > CONS32_GLYPH_RAM_BYTES || length > CONS32_GLYPH_RAM_BYTES - offset ||
        !g2_byte_buffer(bytes, length)) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_bytes(bytes, CONS32_GLYPH_RAM + offset, length);
}

Cons32DeviceStatus g2_font_read(uint32_t first, uint8_t *rows, uint32_t glyphs)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (first >= FONT_GLYPHS || glyphs > FONT_GLYPHS - first ||
        !g2_byte_buffer(rows, glyphs * FONT_GLYPH_BYTES)) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_bytes(rows, CONS32_FONT_RAM + first * FONT_GLYPH_BYTES,
                         glyphs * FONT_GLYPH_BYTES);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
