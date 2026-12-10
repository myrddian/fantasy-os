/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

#include "video_internal.h"

#include <stddef.h>

/* The FETCH slot (pixel-processor ISA v1, §FETCH slot, §TEX, §Residency). A sample reads input
 * TRAM through a raw V2 pointer, formed only after the byte's offset is checked in 64 bits
 * against the surface's extent and the size of the space. A sample that fails a guard is
 * transparent. */

#define FORMAT_4BPP 2u
#define FORMAT_8BPP 3u

/* The byte at offset of the surface's row sy, or false when it lies outside the extent
 * [BASE, BASE + (height - 1) x STRIDE + row bytes) or outside input TRAM. */
static bool texel_byte(const Gfx2PpRow *row, const Gfx2Surface *surface, uint32_t sy,
                       uint32_t offset, uint32_t *byte)
{
    const uint8_t *memory = row->cp->memory;
    if (memory == NULL || surface->space != GFX2_SPACE_INPUT || surface->height < 1 ||
        sy >= surface->height || offset >= surface->row_bytes) {
        return false;
    }
    uint64_t at = (uint64_t)surface->base + (uint64_t)sy * surface->stride + offset;
    uint64_t extent = (uint64_t)surface->base + (uint64_t)(surface->height - 1) * surface->stride +
                      surface->row_bytes;
    if (at >= extent || at >= reg_read(memory, TRAM_INPUT_BYTES)) {
        return false;
    }
    *byte = memory[gfx2_offset_tram_input(memory) + at];
    return true;
}

/* With the wrap bit a coordinate is reduced into [0, side); without it a coordinate outside
 * that range has no texel. Either way a texel's column is below the width and its row below the
 * height, so its byte is inside the row's bytes and the surface's extent. */
static bool texel_coordinate(int64_t source, uint32_t side, bool wrap, uint32_t *texel)
{
    if (side < 1) {
        return false;
    }
    if (wrap) {
        *texel = video_mod(source, side);
        return true;
    }
    if (source < 0 || source >= (int64_t)side) {
        return false;
    }
    *texel = (uint32_t)source;
    return true;
}

uint32_t gfx2_sample_tex(const Gfx2PpRow *row, const Gfx2Surface *surface, int64_t sx, int64_t sy)
{
    uint32_t tx, ty, byte;
    if (!texel_coordinate(sx, surface->width, surface->wrap, &tx) ||
        !texel_coordinate(sy, surface->height, surface->wrap, &ty)) {
        return 0;
    }
    switch (surface->format) {
    case FORMAT_8BPP:
        return texel_byte(row, surface, ty, tx, &byte) ? byte : 0;
    case FORMAT_4BPP:
        /* The low nibble for an even column and the high one for an odd column, as in a tile. */
        return texel_byte(row, surface, ty, tx / 2, &byte) ? (byte >> (4 * (tx % 2))) & 0xfu : 0;
    default:
        return 0;
    }
}

/* TEX: a texel of the surface bound to s. The draw checked the binding (ruling D12). */
static uint32_t fetch_tex(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane)
{
    Gfx2Surface surface;
    if (!gfx2_surface_read(row->cp->set, row->cp->surface[GFX2_FETCH_S(fetch)], &surface)) {
        return 0;
    }
    int64_t sx, sy;
    gfx2_pp_source(row, fetch, lane, &sx, &sy);
    return gfx2_sample_tex(row, &surface, sx, sy);
}

/* NOP gives nothing and DST the byte before the run. TILE and SPR are transparent until their
 * samples arrive. */
uint32_t gfx2_pp_fetch(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane)
{
    switch (GFX2_FETCH_FOP(fetch)) {
    case GFX2_FOP_TEX:
        return fetch_tex(row, fetch, lane);
    case GFX2_FOP_DST:
        return lane->before;
    default:
        return 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
