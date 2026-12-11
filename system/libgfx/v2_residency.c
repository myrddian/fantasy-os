/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "v2_needs.h"

#include <cons32_gfx2.h>
#include <string.h>

/* Residency (spec/abi/libgfx-v3-frames.md#residency): TRAM keeps its contents between frames,
 * so the driver keeps a table of the extents that are resident and loads only what a scene
 * lacks. This file is the table and the resident plan, which makes room by evicting the least
 * recently used extents. A scene whose needs do not fit TRAM together is streamed instead, and
 * what its frame loads once and leaves in place is entered here afterwards. */

#define EXTENTS 64u
#define BIT(i) (1u << ((i) & 31u))

typedef struct {
    Gfx2Extent extents[EXTENTS]; /* an entry with no bytes is free */
    uint32_t fresh[EXTENTS / 32u]; /* the entries that the plan in hand placed, */
    uint32_t late[EXTENTS / 32u]; /* and of them those whose loads wait for a later frame */
    uint32_t top; /* no entry from here on is in use */
    uint32_t layout; /* counts the changes of what is resident */
    uint32_t clock; /* counts the plans */
} Residency;

static Residency table;

void gfx2_residency_reset(void)
{
    uint32_t layout = table.layout + 1u;

    memset(&table, 0, sizeof(table));
    table.layout = layout;
}

uint32_t gfx2_residency_layout(void)
{
    return table.layout;
}

/* After a streamed frame, whose bands wrote over TRAM: nothing that was resident is known to
 * be, and the frame's own ranges are, where it left them. They do not overlap. */
void gfx2_residency_keep(const Gfx2Extent *kept, uint32_t count)
{
    gfx2_residency_reset();
    for (uint32_t i = 0; i < count && i < EXTENTS; i++) {
        table.extents[i] = kept[i];
        table.extents[i].used = table.clock;
        table.top = i + 1u;
    }
}

/* Whether the bytes of a range of a store are resident at its offset, and nowhere else. */
bool gfx2_residency_holds(const Gfx2Extent *range)
{
    uint32_t delta;

    for (uint32_t i = 0; i < table.top; i++) {
        const Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes != 0 && extent->space == range->space &&
            gfx2_range_inside(range->source, range->bytes, extent->source, extent->bytes,
                              &delta) &&
            extent->offset + delta == range->offset) {
            return true;
        }
    }
    return false;
}

static uint32_t space_bytes(const Gfx2Need *need)
{
    uint32_t bytes = need->space == GFX2_SPACE_MAP ? *CONS32_GFX2_TRAM_MAP_SIZE
                                                   : *CONS32_GFX2_TRAM_INPUT_SIZE;
    return need->low && bytes > GFX2_SPRITE_AREA ? GFX2_SPRITE_AREA : bytes;
}

/* Whether no resident extent of the space meets `bytes` at `offset`. */
static bool vacant(uint32_t space, uint32_t offset, uint32_t bytes)
{
    for (uint32_t i = 0; i < table.top; i++) {
        const Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes != 0 && extent->space == space &&
            offset < extent->offset + extent->bytes && extent->offset < offset + bytes) {
            return false;
        }
    }
    return true;
}

/* Where a need goes: against the start of TRAM or the end of a resident extent for what sprites
 * sample, lowest first, and against the end of TRAM or the start of an extent for the rest,
 * highest first, so the backgrounds leave the sprite area to the sprites. */
static bool allocate(const Gfx2Need *need, uint32_t *offset)
{
    uint32_t limit = space_bytes(need);
    bool found = false;

    if (need->bytes > limit) {
        return false;
    }
    for (uint32_t i = 0; i <= table.top; i++) {
        const Gfx2Extent *extent = &table.extents[i == table.top ? 0 : i];
        uint32_t at = need->low ? 0 : limit - need->bytes;
        if (i < table.top) {
            if (extent->bytes == 0 || extent->space != need->space) {
                continue;
            }
            at = extent->offset + extent->bytes;
            if (!need->low) {
                if (extent->offset < need->bytes) {
                    continue;
                }
                at = extent->offset - need->bytes;
            }
        }
        if (at > limit - need->bytes || (found && (need->low ? at >= *offset : at <= *offset)) ||
            !vacant(need->space, at, need->bytes)) {
            continue;
        }
        *offset = at;
        found = true;
    }
    return found;
}

/* The resident extent that holds a need, marked as used by the plan in hand. */
static bool resident(Gfx2Need *need)
{
    uint32_t delta;

    for (uint32_t i = 0; i < table.top; i++) {
        Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes != 0 && extent->space == need->space &&
            gfx2_range_inside(need->source, need->bytes, extent->source, extent->bytes, &delta) &&
            (!need->low || extent->offset + extent->bytes <= GFX2_SPRITE_AREA)) {
            extent->used = table.clock;
            need->extent = i;
            need->offset = extent->offset + delta;
            return true;
        }
    }
    need->extent = EXTENTS;
    return false;
}

/* Gives up the least recently used extent that the plan in hand does not need: one of the
 * space that wants room, or of either space when the table itself is full. */
static bool evict(uint32_t space, bool any)
{
    uint32_t oldest = EXTENTS;

    for (uint32_t i = 0; i < table.top; i++) {
        const Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes == 0 || extent->used == table.clock || (!any && extent->space != space)) {
            continue;
        }
        if (oldest == EXTENTS ||
            table.clock - extent->used > table.clock - table.extents[oldest].used) {
            oldest = i;
        }
    }
    if (oldest == EXTENTS) {
        return false;
    }
    table.extents[oldest].bytes = 0;
    table.layout++;
    return true;
}

static uint32_t free_entry(void)
{
    for (uint32_t i = 0; i < table.top; i++) {
        if (table.extents[i].bytes == 0) {
            return i;
        }
    }
    return table.top;
}

/* A new extent for a need that is not resident, with room made by evicting. Its load goes
 * into the plan while the part has transfers left, and waits for a later frame otherwise:
 * `later` counts those transfers. False when nothing is left to evict. */
static bool place(Gfx2Need *need, Gfx2Plan *plan, uint32_t *later)
{
    uint32_t entry = free_entry(), offset = 0;

    while (entry == EXTENTS || !allocate(need, &offset)) {
        if (!evict(need->space, entry == EXTENTS)) {
            return false;
        }
        entry = free_entry();
    }
    uint32_t pieces = gfx2_need_pieces(need->space, need->source, need->bytes);
    Gfx2Extent extent = {need->space, need->source, need->bytes, offset, table.clock};
    table.layout++;
    table.extents[entry] = extent;
    table.top = entry == table.top ? entry + 1u : table.top;
    table.fresh[entry / 32u] |= BIT(entry);
    need->extent = entry;
    need->offset = offset;
    if (plan->transfers + pieces > GFX2_SCENE_TRANSFERS) {
        table.late[entry / 32u] |= BIT(entry);
        *later += pieces;
    } else {
        plan->transfers += pieces;
        plan->load[plan->loads++] = extent;
    }
    return true;
}

/* Marks what is resident of the needs as used by the plan in hand, so that none of it is
 * evicted for a need listed before it. Returns the count that is not resident. */
static uint32_t missing(void)
{
    uint32_t count, lacking = 0;
    Gfx2Need *needs = gfx2_needs(&count);

    for (uint32_t i = 0; i < count; i++) {
        lacking += resident(&needs[i]) ? 0u : 1u;
    }
    return lacking;
}

static bool place_missing(Gfx2Plan *plan, uint32_t *later)
{
    uint32_t count;
    Gfx2Need *needs = gfx2_needs(&count);
    bool placed = true;

    for (uint32_t i = 0; i < count && placed; i++) {
        placed = needs[i].extent != EXTENTS || place(&needs[i], plan, later);
    }
    return placed;
}

/* Frees the entries that the plan in hand placed and whose loads did not run: all of them, or
 * with `late` only those whose loads waited for a later frame. */
static void release(bool late)
{
    for (uint32_t word = 0; word < EXTENTS / 32u; word++) {
        uint32_t given = late ? table.late[word] : table.fresh[word];
        for (uint32_t i = 32u * word; given != 0; i++, given >>= 1) {
            if ((given & 1u) != 0 && table.extents[i].bytes != 0) {
                table.extents[i].bytes = 0;
                table.layout++;
            }
        }
        table.fresh[word] = 0;
        table.late[word] = 0;
    }
}

/* The needs fit TRAM together, so they can all be resident: beside what is resident, with the
 * least recently used of the rest evicted where a need has no room, or, when a need still has
 * none between the extents that stay, with TRAM laid out anew, which loads every need. */
static uint32_t resident_plan(Gfx2Plan *plan)
{
    uint32_t taken = plan->transfers, later = 0;

    if (!place_missing(plan, &later)) {
        memset(table.fresh, 0, sizeof(table.fresh));
        memset(table.late, 0, sizeof(table.late));
        table.top = 0;
        table.layout++;
        plan->transfers = taken;
        plan->loads = 0;
        later = 0;
        (void)missing();
        if (!place_missing(plan, &later)) {
            release(false);
            return GFX2_PLAN_REFUSED;
        }
    }
    plan->load_frames = (later + GFX2_SCENE_TRANSFERS - 1u) / GFX2_SCENE_TRANSFERS;
    return GFX2_PLAN_RESIDENT;
}

/* A scene that has everything resident, as most have, is planned by the marking alone. */
uint32_t gfx2_plan(Gfx2Plan *plan, const Gfx2Scene *scene, const Gfx2Painter *painter)
{
    plan->loads = 0;
    plan->load_frames = 0;
    plan->groups = 0;
    table.clock++;
    if (missing() == 0) {
        return GFX2_PLAN_RESIDENT;
    }
    return gfx2_needs_fit() ? resident_plan(plan) : gfx2_stream_plan(plan, scene, painter);
}

void gfx2_plan_done(bool committed)
{
    release(committed);
}

/* An upload changed bytes of a store: what was loaded from them is stale. */
void gfx2_residency_touch(uint32_t source, uint32_t bytes)
{
    uint32_t store_end = GFX2_TILE_STORE + GFX2_TILE_STORE_BYTES;

    for (uint32_t i = 0; i < table.top; i++) {
        Gfx2Extent *extent = &table.extents[i];
        uint32_t end = extent->source + extent->bytes;
        bool wraps = extent->space == GFX2_SPACE_INPUT && end > store_end;
        if (extent->bytes != 0 &&
            ((source < end && extent->source < source + bytes) ||
             (wraps && source < end - GFX2_TILE_STORE_BYTES))) {
            extent->bytes = 0;
            table.layout++;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
