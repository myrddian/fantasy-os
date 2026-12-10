/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

/* Surface descriptors, slots 1-31, and display roles (command-list ISA v1, §Surface descriptor,
 * §Frame descriptor and display targets). Every check reads set data and machine parameters
 * only, never a front index or device memory (ruling T13). */

#define WORD3_FIELDS UINT32_C(0x80007177) /* Format, space, wrap, role and VALID. */
#define SURFACE_SIDE_MAX UINT32_C(4096)

/* Bits per pixel by format. Formats 1 and 4-7 are invalid; 8 makes their extent conservative. */
static const uint32_t format_bpp[8] = {1, 8, 4, 8, 8, 8, 8, 8};

bool gfx2_surface_read(const uint8_t *set, uint32_t slot, Gfx2Surface *surface)
{
    if (slot < 1 || slot >= GFX2_FREE_SLOT) {
        return false;
    }
    uint32_t word3 = gfx2_slot_word(set, slot, 3);
    if (!(word3 & GFX2_SURFACE_VALID)) {
        return false;
    }
    uint32_t size = gfx2_slot_word(set, slot, 1);
    surface->base = gfx2_slot_word(set, slot, 0);
    surface->width = size & 0xffffu;
    surface->height = size >> 16;
    surface->stride = gfx2_slot_word(set, slot, 2);
    surface->format = (uint8_t)(word3 & 7u);
    surface->space = (uint8_t)((word3 >> 4) & 7u);
    surface->role = (uint8_t)((word3 >> 12) & 7u);
    surface->wrap = (word3 >> 8) & 1u;
    surface->row_bytes = (surface->width * format_bpp[surface->format] + 7) / 8;
    return true;
}

/* The flag of the pair a role names: raster for 1 and 3, scene for 2 and 4. */
static uint32_t role_pair(uint32_t role)
{
    return (role - 1) & 1u;
}

static uint32_t role_page_bytes(uint32_t role)
{
    return role_pair(role) == 0 ? GFX2_RASTER_PAGE_BYTES : GFX2_SCENE_PAGE_BYTES;
}

/* The exclusive end of the extent, in 64 bits. The surface has width and height of at least 1. */
static uint64_t surface_end(const Gfx2Surface *surface)
{
    return (uint64_t)surface->base + (uint64_t)(surface->height - 1) * surface->stride +
           surface->row_bytes;
}

static bool side_valid(uint32_t side)
{
    return side >= 1 && side <= SURFACE_SIDE_MAX;
}

/* DESCRIPTOR: reserved bits and words, the field ranges, the stride, and a role's space and
 * pair. */
static uint32_t descriptor_code(const uint8_t *set, uint32_t slot, const Gfx2Surface *surface)
{
    if (gfx2_slot_word(set, slot, 3) & ~WORD3_FIELDS) {
        return GFX2_DESCRIPTOR;
    }
    for (uint32_t word = 4; word < GFX2_SLOT_WORDS; word++) {
        if (gfx2_slot_word(set, slot, word) != 0) {
            return GFX2_DESCRIPTOR;
        }
    }
    if (surface->format == 1 || surface->format > 3 || surface->space > GFX2_SPACE_OUTPUT1 ||
        surface->role > GFX2_ROLE_SCENE_FRONT) {
        return GFX2_DESCRIPTOR;
    }
    if (!side_valid(surface->width) || !side_valid(surface->height) ||
        surface->stride < surface->row_bytes) {
        return GFX2_DESCRIPTOR;
    }
    if (surface->role == GFX2_ROLE_NONE) {
        return GFX2_VALID;
    }
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    bool pair_valid = (flags >> role_pair(surface->role)) & 1u;
    return surface->space != GFX2_SPACE_VRAM || !pair_valid ? GFX2_DESCRIPTOR : GFX2_VALID;
}

/* The size of a space: VRAM_SIZE or the matching TRAM size. */
static uint32_t space_bytes(const uint8_t *state, uint32_t space)
{
    switch (space) {
    case GFX2_SPACE_VRAM:
        return reg_read(state, VRAM_BYTES);
    case GFX2_SPACE_INPUT:
        return reg_read(state, TRAM_INPUT_BYTES);
    case GFX2_SPACE_MAP:
        return reg_read(state, TRAM_MAP_BYTES);
    default:
        return reg_read(state, TRAM_OUTPUT_BYTES);
    }
}

/* Whether the bytes [first, end) intersect a page of a valid pair of slot 0. */
static bool hits_display_page(const uint8_t *set, uint64_t first, uint64_t end)
{
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    for (uint32_t page = 0; page < 4; page++) {
        if (!((flags >> (page / 2)) & 1u)) {
            continue;
        }
        uint64_t start = gfx2_slot_word(set, 0, page);
        uint64_t bytes = page < 2 ? GFX2_RASTER_PAGE_BYTES : GFX2_SCENE_PAGE_BYTES;
        if (first < start + bytes && start < end) {
            return true;
        }
    }
    return false;
}

/* BOUNDS for a well-formed surface: its extent inside its space or page, and a roleless VRAM
 * extent clear of every page of a valid pair. */
static uint32_t bounds_code(const uint8_t *state, const uint8_t *set, const Gfx2Surface *surface)
{
    uint64_t end = surface_end(surface);
    if (surface->role != GFX2_ROLE_NONE) {
        return end > role_page_bytes(surface->role) ? GFX2_BOUNDS : GFX2_VALID;
    }
    if (end > space_bytes(state, surface->space)) {
        return GFX2_BOUNDS;
    }
    if (surface->space == GFX2_SPACE_VRAM && hits_display_page(set, surface->base, end)) {
        return GFX2_BOUNDS;
    }
    return GFX2_VALID;
}

/* Ruling T1: every valid surface, in slot order, after the frame descriptor. */
uint32_t gfx2_surfaces_check(const uint8_t *state, const uint8_t *set)
{
    for (uint32_t slot = 1; slot < GFX2_FREE_SLOT; slot++) {
        Gfx2Surface surface;
        if (!gfx2_surface_read(set, slot, &surface)) {
            continue;
        }
        uint32_t code = descriptor_code(set, slot, &surface);
        if (code == GFX2_VALID) {
            code = bounds_code(state, set, &surface);
        }
        if (code != GFX2_VALID) {
            return code;
        }
    }
    return GFX2_VALID;
}

/* The mask is conservative for any bit pattern: the extent is clipped to VRAM, and a zero side
 * gives no bytes. A validated set has only well-formed surfaces, whose extents are exact. */
bool gfx2_surface_extent(const uint8_t *state, const uint8_t *set, uint32_t slot,
                         Gfx2Extent *extent)
{
    Gfx2Surface surface;
    if (!gfx2_surface_read(set, slot, &surface) || surface.space != GFX2_SPACE_VRAM ||
        surface.role != GFX2_ROLE_NONE || surface.width == 0 || surface.height == 0) {
        return false;
    }
    uint64_t vram = reg_read(state, VRAM_BYTES);
    uint64_t end = surface_end(&surface);
    if (surface.base >= vram) {
        return false;
    }
    extent->first = surface.base;
    extent->bytes = (uint32_t)((end < vram ? end : vram) - surface.base);
    return true;
}

uint32_t gfx2_surface_key(const Gfx2Surface *surface)
{
    if (surface->role != GFX2_ROLE_NONE) {
        return GFX2_SPACE_KEYS + surface->role;
    }
    return surface->space;
}

/* A role resolves through the running set's frame descriptor and the front indices the frame
 * started with: back is page 1 - front, front is page front. */
static uint32_t role_page(const Gfx2Cp *cp, uint32_t role)
{
    uint32_t pair = role_pair(role);
    uint32_t front = cp->front[pair] & 1u;
    uint32_t page = role >= GFX2_ROLE_RASTER_FRONT ? front : 1u - front;
    return gfx2_slot_word(cp->set, 0, 2 * pair + page);
}

uint8_t *gfx2_surface_memory(const Gfx2Cp *cp, const Gfx2Surface *surface)
{
    const uint8_t *state = cp->memory;
    if (surface->role != GFX2_ROLE_NONE) {
        return cp->memory + gfx2_offset_vram(state) + role_page(cp, surface->role);
    }
    switch (surface->space) {
    case GFX2_SPACE_VRAM:
        return cp->memory + gfx2_offset_vram(state);
    case GFX2_SPACE_INPUT:
        return cp->memory + gfx2_offset_tram_input(state);
    case GFX2_SPACE_MAP:
        return cp->memory + gfx2_offset_tram_map(state);
    default:
        return cp->memory + gfx2_offset_tram_output(state, surface->space - GFX2_SPACE_OUTPUT0);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
