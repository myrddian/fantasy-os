/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The glyph plane (spec/abi/libgfx-v1.md#glyph-plane, ADR 0030): plain C over the registers,
 * the map and glyph RAM. Neither memory is locked by the Blitter or by routing, so the calls
 * also work while a LIBGFX operation is admitted. */

#define GLYPH_COPY_BATCH (4u * GFX_BATCH)
#define GLYPH_FONT_LIMIT 0xFFFu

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
