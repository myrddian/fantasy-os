/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

#include "video_internal.h"

#include <stddef.h>

/* The FETCH slot (pixel-processor ISA v1, §FETCH slot, §TEX, §TILE, §SPR, §Residency). A sample
 * reads TRAM through a raw V2 pointer, formed only after its bytes are checked in 64 bits
 * against the surface's extent and the size of the space. V2 operands never pass through V1's
 * surface resolution. A sample that fails a guard is transparent. */

#define FORMAT_4BPP 2u
#define FORMAT_8BPP 3u
#define TILE_PIXELS 8u
#define TILE_BYTES 32u
#define TILE_COUNT 8192u
#define MAP_ENTRY_BYTES 2u
#define MAP_CODE_MAX 2u /* A LAYER size code: 32, 64 or 128 tiles. 3 is transparent (D10). */
#define LAYER_WRAP UINT32_C(0x2000)
#define ENTRY_FLIP_X UINT32_C(0x400)
#define ENTRY_FLIP_Y UINT32_C(0x800)
#define SPRITE_FLIP_X UINT32_C(4)
#define SPRITE_FLIP_Y UINT32_C(8)

/* The subtractions cannot wrap: each follows the comparison that bounds it. */
bool gfx2_resident(const Gfx2Surface *surface, uint64_t first, uint32_t bytes)
{
    if (surface->height < 1 || bytes < 1 || first < surface->base) {
        return false;
    }
    uint64_t extent = (uint64_t)surface->base + (uint64_t)(surface->height - 1) * surface->stride +
                      surface->row_bytes;
    return first < extent && bytes <= extent - first;
}

/* The bytes at address first of the surface's space, input TRAM or map RAM, or NULL unless all
 * of them are resident and inside the space. */
static const uint8_t *resident_bytes(const Gfx2PpRow *row, const Gfx2Surface *surface,
                                     uint64_t first, uint32_t bytes)
{
    const uint8_t *memory = row->cp->memory;
    if (memory == NULL || !gfx2_resident(surface, first, bytes)) {
        return NULL;
    }
    uint64_t size;
    uint32_t space;
    switch (surface->space) {
    case GFX2_SPACE_INPUT:
        size = reg_read(memory, TRAM_INPUT_BYTES);
        space = gfx2_offset_tram_input(memory);
        break;
    case GFX2_SPACE_MAP:
        size = reg_read(memory, TRAM_MAP_BYTES);
        space = gfx2_offset_tram_map(memory);
        break;
    default:
        return NULL;
    }
    if (first >= size || bytes > size - first) {
        return NULL;
    }
    return memory + space + first;
}

/* With wrap a coordinate is reduced into [0, side); without it a coordinate outside that range
 * has no texel. */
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

/* A texel's column is below the width and its row below the height, so its byte is inside the
 * row's bytes. */
uint32_t gfx2_sample_tex(const Gfx2PpRow *row, const Gfx2Surface *surface, int64_t sx, int64_t sy)
{
    uint32_t tx, ty;
    if (surface->space != GFX2_SPACE_INPUT ||
        !texel_coordinate(sx, surface->width, surface->wrap, &tx) ||
        !texel_coordinate(sy, surface->height, surface->wrap, &ty)) {
        return 0;
    }
    uint64_t line = (uint64_t)surface->base + (uint64_t)ty * surface->stride;
    const uint8_t *byte;
    switch (surface->format) {
    case FORMAT_8BPP:
        byte = resident_bytes(row, surface, line + tx, 1);
        return byte != NULL ? *byte : 0;
    case FORMAT_4BPP:
        /* The low nibble for an even column and the high one for an odd column, as in a tile. */
        byte = resident_bytes(row, surface, line + tx / 2, 1);
        return byte != NULL ? (*byte >> (4 * (tx % 2))) & 0xfu : 0;
    default:
        return 0;
    }
}

/* The nibble at (tx, ty) of tile t, taken modulo 8,192 as V1 does before the residency test
 * (ruling P2): the byte at BASE + 32 x t + 4 x ty + tx / 2, low for even tx and high for odd.
 * A set that is not 4 bpp in input TRAM, or a byte outside it, gives 0. */
static uint32_t tile_nibble(const Gfx2PpRow *row, const Gfx2Surface *tiles, uint32_t t,
                            uint32_t tx, uint32_t ty)
{
    if (tiles->space != GFX2_SPACE_INPUT || tiles->format != FORMAT_4BPP) {
        return 0;
    }
    uint64_t at = (uint64_t)tiles->base + (uint64_t)TILE_BYTES * (t % TILE_COUNT) + 4 * ty + tx / 2;
    const uint8_t *byte = resident_bytes(row, tiles, at, 1);
    return byte != NULL ? (*byte >> (4 * (tx % 2))) & 0xfu : 0;
}

/* The five steps of §TILE. The map is at most 128 x 128 tiles, so nothing here wraps. */
uint32_t gfx2_sample_tile(const Gfx2PpRow *row, const Gfx2Surface *map, const Gfx2Surface *tiles,
                          bool affine, int64_t sx, int64_t sy)
{
    uint32_t layer = row->uniform[GFX2_U_LAYER];
    uint32_t width_code = (layer >> 4) & 3u;
    uint32_t height_code = (layer >> 6) & 3u;
    if (map->space != GFX2_SPACE_MAP || width_code > MAP_CODE_MAX || height_code > MAP_CODE_MAX) {
        return 0;
    }
    uint32_t mw = 32u << width_code;
    uint32_t mh = 32u << height_code;
    bool wrap = !affine || (layer & LAYER_WRAP);
    uint32_t px, py;
    if (!texel_coordinate(sx, TILE_PIXELS * mw, wrap, &px) ||
        !texel_coordinate(sy, TILE_PIXELS * mh, wrap, &py)) {
        return 0;
    }

    uint64_t at = (uint64_t)map->base +
                  MAP_ENTRY_BYTES * ((uint64_t)(py / TILE_PIXELS) * mw + px / TILE_PIXELS);
    const uint8_t *bytes = resident_bytes(row, map, at, MAP_ENTRY_BYTES);
    if (bytes == NULL) {
        return 0;
    }
    uint32_t entry = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8;

    uint32_t t = 1024 * ((layer >> 8) & 7u) + (entry & 0x3ffu);
    uint32_t tx = px % TILE_PIXELS;
    uint32_t ty = py % TILE_PIXELS;
    if (entry & ENTRY_FLIP_X) {
        tx = TILE_PIXELS - 1 - tx;
    }
    if (entry & ENTRY_FLIP_Y) {
        ty = TILE_PIXELS - 1 - ty;
    }
    uint32_t nibble = tile_nibble(row, tiles, t, tx, ty);
    return nibble == 0 ? 0 : 16 * (entry >> 12) + nibble;
}

/* The five steps of §SPR. W and H are at most 64 tiles, so a point inside the sprite is below
 * 512 each way and the tile sum is below 2^14. */
uint32_t gfx2_sample_spr(const Gfx2PpRow *row, const Gfx2Surface *tiles, int64_t sx, int64_t sy)
{
    uint32_t source = row->uniform[GFX2_U_SPRITE_SOURCE];
    uint32_t control = row->uniform[GFX2_U_SPRITE_CONTROL];
    uint32_t w = 1 + ((source >> 16) & 0x3fu);
    uint32_t h = 1 + ((source >> 24) & 0x3fu);
    uint32_t x, y;
    if (!texel_coordinate(sx, TILE_PIXELS * w, false, &x) ||
        !texel_coordinate(sy, TILE_PIXELS * h, false, &y)) {
        return 0;
    }
    if (control & SPRITE_FLIP_X) {
        x = TILE_PIXELS * w - 1 - x;
    }
    if (control & SPRITE_FLIP_Y) {
        y = TILE_PIXELS * h - 1 - y;
    }
    uint32_t t = (source & 0x1fffu) + (y / TILE_PIXELS) * w + x / TILE_PIXELS;
    uint32_t nibble = tile_nibble(row, tiles, t, x % TILE_PIXELS, y % TILE_PIXELS);
    return nibble == 0 ? 0 : 16 * ((control >> 8) & 0xfu) + nibble;
}

/* A fetch's surface, by its binding. The draw checked the bindings (ruling D12); one that does
 * not hold a surface makes the sample transparent. */
static bool bound_surface(const Gfx2PpRow *row, uint32_t binding, Gfx2Surface *surface)
{
    return gfx2_surface_read(row->cp->set, row->cp->surface[binding], surface);
}

/* NOP gives nothing and DST the byte before the run. TEX, TILE and SPR sample the source point
 * of the fetch's coordinate mode. */
uint32_t gfx2_pp_fetch(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane)
{
    uint32_t fop = GFX2_FETCH_FOP(fetch);
    if (fop == GFX2_FOP_DST) {
        return lane->before;
    }
    Gfx2Surface texels, map;
    if (fop < GFX2_FOP_TEX || fop > GFX2_FOP_SPR ||
        !bound_surface(row, GFX2_FETCH_S(fetch), &texels)) {
        return 0;
    }
    int64_t sx, sy;
    gfx2_pp_source(row, fetch, lane, &sx, &sy);
    switch (fop) {
    case GFX2_FOP_TEX:
        return gfx2_sample_tex(row, &texels, sx, sy);
    case GFX2_FOP_TILE:
        if (!bound_surface(row, GFX2_FETCH_M(fetch), &map)) {
            return 0;
        }
        return gfx2_sample_tile(row, &map, &texels, GFX2_FETCH_CM(fetch) == GFX2_CM_AFF, sx, sy);
    default:
        return gfx2_sample_spr(row, &texels, sx, sy);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
