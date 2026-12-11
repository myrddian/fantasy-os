/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* Residency (spec/abi/libgfx-v3-frames.md#residency): TRAM keeps its contents between frames,
 * so the driver keeps a table of the extents that are resident and loads only what a scene
 * lacks. This file is the table and the resident plan. A scene that cannot be made resident is
 * refused here; the streamed plan cuts it into groups instead. */

#define EXTENTS 64u
#define NEEDS 48u
#define SPRITE_AREA 262144u /* where a sprite's rewritten tile base can reach */
#define TILE_STORE_END (GFX2_TILE_STORE + GFX2_TILE_STORE_BYTES)

typedef struct {
    uint32_t space, source, bytes;
    uint32_t extent; /* the table entry that holds it, once planned */
    bool low; /* sprites sample it: it lies in the sprite area */
} Need;

typedef struct {
    Gfx2Extent extents[EXTENTS]; /* an entry with no bytes is free */
    uint32_t fresh[EXTENTS / 32u]; /* the entries whose loads are not committed yet */
    Need needs[NEEDS];
    uint32_t top; /* no entry from here on is in use */
    uint32_t layout; /* counts the changes of what is resident */
    uint32_t count; /* needs listed */
    uint32_t recent; /* the need that the last lookup found */
    uint32_t clock; /* counts the plans */
} Residency;

enum { PLACED, NO_ROOM, TOO_MANY };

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

void gfx2_needs_begin(void)
{
    table.count = 0;
    table.recent = 0;
}

/* Whether a range of a store lies inside another, and how far in. A range of the tile store
 * that begins before the other's source lies in the part of it that wrapped. */
static bool inside(uint32_t source, uint32_t bytes, uint32_t outer, uint32_t outer_bytes,
                   uint32_t *delta)
{
    if (source < outer && outer + outer_bytes > TILE_STORE_END && outer < TILE_STORE_END) {
        source += GFX2_TILE_STORE_BYTES;
    }
    *delta = source - outer;
    return source >= outer && bytes <= outer_bytes && source - outer <= outer_bytes - bytes;
}

static bool need_holds(const Need *need, uint32_t space, uint32_t source, uint32_t bytes,
                       uint32_t *delta)
{
    return need->space == space && inside(source, bytes, need->source, need->bytes, delta);
}

/* Joins the needs that overlap or touch need n into it, when sprites sample either: such runs
 * share one extent. Backgrounds' blocks and maps stay units, which a small TRAM can still place
 * one by one. A range that wraps is left alone. Returns where the need is afterwards. */
static uint32_t join(uint32_t n)
{
    Need *grown = &table.needs[n];

    for (uint32_t i = 0; i < table.count;) {
        Need *other = &table.needs[i];
        uint32_t end = grown->source + grown->bytes;
        uint32_t other_end = other->source + other->bytes;
        if (i == n || other->space != grown->space || !(grown->low || other->low) ||
            end > TILE_STORE_END || other_end > TILE_STORE_END || other->source > end ||
            grown->source > other_end) {
            i++;
            continue;
        }
        uint32_t first = grown->source < other->source ? grown->source : other->source;
        grown->bytes = (end > other_end ? end : other_end) - first;
        grown->source = first;
        grown->low = true;
        *other = table.needs[--table.count];
        if (n == table.count) {
            n = i;
            grown = other;
        }
        i = 0;
    }
    return n;
}

static void held_range(const Need *need, Gfx2Run *held)
{
    held->source = need->source;
    held->end = need->source + need->bytes;
}

bool gfx2_need(uint32_t space, uint32_t source, uint32_t bytes, bool low, Gfx2Run *held)
{
    uint32_t first = source & ~(GFX2_EXTENT_ROW - 1u);
    uint32_t length = ((source + bytes + GFX2_EXTENT_ROW - 1u) & ~(GFX2_EXTENT_ROW - 1u)) - first;
    uint32_t delta;

    /* Sprites share their runs: the need that the last one found comes first. */
    for (uint32_t i = 0; i <= table.count && table.count != 0; i++) {
        uint32_t n = i == 0 ? table.recent : i - 1u;
        const Need *need = &table.needs[n];
        if (need_holds(need, space, first, length, &delta) && (need->low || !low)) {
            table.recent = n;
            held_range(need, held);
            return true;
        }
    }
    if (table.count == NEEDS) {
        return false;
    }
    Need added = {space, first, length, 0, low};
    table.needs[table.count++] = added;
    table.recent = join(table.count - 1u);
    held_range(&table.needs[table.recent], held);
    return true;
}

static uint32_t space_bytes(const Need *need)
{
    uint32_t bytes = need->space == GFX2_SPACE_MAP ? *CONS32_GFX2_TRAM_MAP_SIZE
                                                   : *CONS32_GFX2_TRAM_INPUT_SIZE;
    return need->low && bytes > SPRITE_AREA ? SPRITE_AREA : bytes;
}

/* Whether no resident extent of the space meets `bytes` at `offset`. */
static bool vacant(uint32_t space, uint32_t offset, uint32_t bytes)
{
    for (uint32_t i = 0; i < table.top; i++) {
        const Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes != 0 && extent->space == space && offset < extent->offset + extent->bytes &&
            extent->offset < offset + bytes) {
            return false;
        }
    }
    return true;
}

/* Where a need goes: against the start of TRAM or the end of a resident extent for what sprites
 * sample, lowest first, and against the end of TRAM or the start of an extent for the rest,
 * highest first, so the backgrounds leave the sprite area to the sprites. */
static bool allocate(const Need *need, uint32_t *offset)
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

/* The resident extent that holds a need, or a new one that the plan loads. */
static uint32_t place(Need *need, Gfx2Plan *plan)
{
    uint32_t spare = table.top, delta, offset;

    for (uint32_t i = 0; i < table.top; i++) {
        Gfx2Extent *extent = &table.extents[i];
        if (extent->bytes == 0) {
            spare = i;
        } else if (extent->space == need->space &&
                   inside(need->source, need->bytes, extent->source, extent->bytes, &delta) &&
                   (!need->low || extent->offset + extent->bytes <= SPRITE_AREA)) {
            extent->used = table.clock;
            need->extent = i;
            return PLACED;
        }
    }
    if (spare == EXTENTS || !allocate(need, &offset)) {
        return NO_ROOM;
    }
    /* A range that wraps past the store's end is loaded as two pieces. */
    uint32_t pieces = need->space == GFX2_SPACE_INPUT && need->source + need->bytes > TILE_STORE_END
                          ? 2u : 1u;
    if (plan->transfers + pieces > GFX2_SCENE_TRANSFERS) {
        return TOO_MANY;
    }
    Gfx2Extent extent = {need->space, need->source, need->bytes, offset, table.clock};
    plan->transfers += pieces;
    table.layout++;
    table.extents[spare] = extent;
    table.top = spare == table.top ? spare + 1u : table.top;
    table.fresh[spare / 32u] |= 1u << (spare & 31u);
    need->extent = spare;
    plan->load[plan->loads++] = extent;
    return PLACED;
}

static uint32_t place_all(Gfx2Plan *plan)
{
    uint32_t result = PLACED;

    plan->loads = 0;
    for (uint32_t i = 0; i < table.count && result == PLACED; i++) {
        result = place(&table.needs[i], plan);
    }
    return result;
}

/* Frees the entries whose loads were never committed, and with `unused` those that the plan
 * does not need. */
static void release(bool unused)
{
    for (uint32_t i = 0; i < table.top; i++) {
        bool fresh = (table.fresh[i / 32u] >> (i & 31u)) & 1u;
        if ((fresh || (unused && table.extents[i].used != table.clock)) &&
            table.extents[i].bytes != 0) {
            table.extents[i].bytes = 0;
            table.layout++;
        }
    }
    memset(table.fresh, 0, sizeof(table.fresh));
}

/* Three tries: beside what is resident, then with everything evicted that the scene does not
 * need, then with TRAM laid out anew, which loads every need. */
uint32_t gfx2_plan(Gfx2Plan *plan)
{
    uint32_t taken = plan->transfers;

    table.clock++;
    plan->crowded = false;
    for (uint32_t attempt = 0; attempt < 3u; attempt++) {
        plan->transfers = taken;
        uint32_t result = place_all(plan);
        if (result == PLACED) {
            return GFX2_PLAN_RESIDENT;
        }
        release(attempt == 0 && result == NO_ROOM);
        if (result == TOO_MANY) {
            plan->crowded = true;
            break;
        }
        if (attempt == 1u) {
            table.top = 0;
            table.layout++;
        }
    }
    return GFX2_PLAN_REFUSED;
}

void gfx2_plan_done(bool committed)
{
    if (committed) {
        memset(table.fresh, 0, sizeof(table.fresh));
    } else {
        release(false);
    }
}

/* The listed range that holds a range, and where it is resident. A range in the part of a need
 * that wrapped past the store's end is given alone. */
void gfx2_need_run(uint32_t space, uint32_t source, uint32_t bytes, Gfx2Run *run)
{
    uint32_t delta = 0, inner;

    run->source = source;
    run->end = source + bytes;
    run->offset = 0;
    for (uint32_t i = 0; i <= table.count && table.count != 0; i++) {
        uint32_t n = i == 0 ? table.recent : i - 1u;
        const Need *need = &table.needs[n];
        if (need_holds(need, space, source, bytes, &delta)) {
            const Gfx2Extent *extent = &table.extents[need->extent];
            table.recent = n;
            (void)inside(need->source, need->bytes, extent->source, extent->bytes, &inner);
            run->offset = extent->offset + inner + delta;
            if (source >= need->source) {
                held_range(need, run);
                run->offset -= delta;
            }
            return;
        }
    }
}

/* An upload changed bytes of a store: what was loaded from them is stale. */
void gfx2_residency_touch(uint32_t source, uint32_t bytes)
{
    for (uint32_t i = 0; i < table.top; i++) {
        Gfx2Extent *extent = &table.extents[i];
        uint32_t end = extent->source + extent->bytes;
        bool wraps = extent->space == GFX2_SPACE_INPUT && end > TILE_STORE_END;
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
