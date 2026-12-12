/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* The LOADs of a scene part (spec/abi/libgfx-v3-frames.md#residency): each copies an extent,
 * whole rows of 256 bytes, from its store in VRAM to where the plan placed it in TRAM. They
 * come before the bands of a resident scene, at the head of each group in the band body of a
 * streamed one, and alone in a frame that only loads. */

#define WORD3_STORE 0x80000003u /* VRAM bytes */
#define WORD3_INPUT 0x80000013u /* input TRAM bytes */
#define WORD3_MAP 0x80000023u /* map RAM bytes */

static uint32_t rows_of(uint32_t bytes)
{
    return bytes / GFX2_EXTENT_ROW;
}

/* The surfaces a LOAD copies between: a store, and its TRAM space, each as rows of 256 bytes,
 * at most 4,096 of them. */
static void load_surfaces(Gfx2Part *part, const Gfx2Extent *extent, uint32_t *source,
                          uint32_t *base)
{
    bool map = extent->space == GFX2_SPACE_MAP;
    uint32_t space = map ? *CONS32_GFX2_TRAM_MAP_SIZE : *CONS32_GFX2_TRAM_INPUT_SIZE;
    uint32_t bytes = map ? 2u * GFX2_MAP_BYTES : GFX2_TILE_STORE_BYTES;

    *source = map ? GFX2_SCENE_MAP_STORE : GFX2_SCENE_TILE_STORE;
    *base = map ? GFX2_MAP_STORE : GFX2_TILE_STORE;
    gfx2_scene_surface(part, *source, *base, GFX2_EXTENT_ROW | rows_of(bytes) << 16,
                       GFX2_EXTENT_ROW, WORD3_STORE);
    gfx2_scene_surface(part, map ? GFX2_SCENE_MAP_RAM : GFX2_SCENE_INPUT, 0,
                       GFX2_EXTENT_ROW | rows_of(space) << 16, GFX2_EXTENT_ROW,
                       map ? WORD3_MAP : WORD3_INPUT);
}

/* One LOAD for each extent, and two for a sprite run that wraps past the store's end, placed
 * end to end. */
void gfx2_part_loads(Gfx2Part *part, const Gfx2Plan *plan, uint32_t first, uint32_t end)
{
    for (uint32_t i = first; i < end; i++) {
        const Gfx2Extent *extent = &plan->load[i];
        uint32_t source, base;
        load_surfaces(part, extent, &source, &base);

        uint32_t from = rows_of(extent->source - base);
        uint32_t rows = rows_of(extent->bytes);
        uint32_t kept = rows;
        if (extent->space == GFX2_SPACE_INPUT && from + rows > rows_of(GFX2_TILE_STORE_BYTES)) {
            kept = rows_of(GFX2_TILE_STORE_BYTES) - from;
        }
        Gfx2Transfer load = {GFX2_OP_LOAD, source, source + 3u, from << 16,
                             rows_of(extent->offset) << 16, GFX2_EXTENT_ROW | kept << 16, 0, 0, 0};
        gfx2_part_transfer(part, &load);
        if (kept != rows) {
            load.src_xy = 0;
            load.dst_xy += kept << 16;
            load.size = GFX2_EXTENT_ROW | (rows - kept) << 16;
            gfx2_part_transfer(part, &load);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
