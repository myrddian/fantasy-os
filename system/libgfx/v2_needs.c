/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "v2_needs.h"

#include <cons32_gfx2.h>

/* What a scene samples (spec/abi/libgfx-v3-frames.md#units): the ranges of the tile store and
 * of the map store that must be in TRAM while it draws, as whole rows of 256 bytes. The list
 * is the whole scene's for a resident plan, and one group's at a time for a streamed one. */

#define NEEDS 48u
#define TILE_STORE_END (GFX2_TILE_STORE + GFX2_TILE_STORE_BYTES)

typedef struct {
    Gfx2Need needs[NEEDS];
    uint32_t count;
    uint32_t recent; /* the need that the last lookup found */
} Needs;

static Needs list;

void gfx2_needs_begin(void)
{
    list.count = 0;
    list.recent = 0;
}

Gfx2Need *gfx2_needs(uint32_t *count)
{
    *count = list.count;
    return list.needs;
}

/* A range of the tile store that passes the store's end is loaded as two pieces. */
uint32_t gfx2_need_pieces(uint32_t space, uint32_t source, uint32_t bytes)
{
    return space == GFX2_SPACE_INPUT && source + bytes > TILE_STORE_END ? 2u : 1u;
}

static bool need_holds(const Gfx2Need *need, uint32_t space, uint32_t source, uint32_t bytes,
                       uint32_t *delta)
{
    return need->space == space &&
           gfx2_range_inside(source, bytes, need->source, need->bytes, delta);
}

/* Joins the needs that overlap or touch need n into it, when sprites sample either: such runs
 * share one extent. Backgrounds' blocks and maps stay units, which a small TRAM can still place
 * one by one. A range that wraps is left alone. Returns where the need is afterwards. */
static uint32_t join(uint32_t n)
{
    Gfx2Need *grown = &list.needs[n];

    for (uint32_t i = 0; i < list.count;) {
        Gfx2Need *other = &list.needs[i];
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
        *other = list.needs[--list.count];
        if (n == list.count) {
            n = i;
            grown = other;
        }
        i = 0;
    }
    return n;
}

/* A need that may be joined with another: a run of the tile store that sprites sample and
 * that does not wrap. */
static bool joinable(const Gfx2Need *need)
{
    return need->low && need->source + need->bytes <= TILE_STORE_END;
}

/* The list is full. The run listed last is joined with the run nearest to it in the store,
 * together with the rows between them, which frees its place: a scene of more separate runs
 * than the list holds loads some rows that it does not sample, and is not refused for their
 * number. False when no two runs can be joined. */
static bool make_room(void)
{
    uint32_t last = NEEDS, nearest = NEEDS, gap = 0;

    for (uint32_t i = list.count; i > 0 && last == NEEDS; i--) {
        last = joinable(&list.needs[i - 1u]) ? i - 1u : NEEDS;
    }
    for (uint32_t i = 0; last != NEEDS && i < list.count; i++) {
        const Gfx2Need *run = &list.needs[last], *other = &list.needs[i];
        if (i == last || !joinable(other)) {
            continue;
        }
        uint32_t apart = other->source > run->source ? other->source - run->source
                                                     : run->source - other->source;
        if (nearest == NEEDS || apart < gap) {
            nearest = i;
            gap = apart;
        }
    }
    if (nearest == NEEDS) {
        return false;
    }
    Gfx2Need *grown = &list.needs[nearest], *run = &list.needs[last];
    uint32_t first = grown->source < run->source ? grown->source : run->source;
    uint32_t end = grown->source + grown->bytes, run_end = run->source + run->bytes;
    grown->bytes = (end > run_end ? end : run_end) - first;
    grown->source = first;
    *run = list.needs[--list.count];
    (void)join(nearest == list.count ? last : nearest);
    list.recent = 0;
    return true;
}

static void held_range(const Gfx2Need *need, Gfx2Run *held)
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
    for (uint32_t i = 0; i <= list.count && list.count != 0; i++) {
        uint32_t n = i == 0 ? list.recent : i - 1u;
        const Gfx2Need *need = &list.needs[n];
        if (need_holds(need, space, first, length, &delta) && (need->low || !low)) {
            list.recent = n;
            held_range(need, held);
            return true;
        }
    }
    if (list.count == NEEDS && !make_room()) {
        return false;
    }
    Gfx2Need added = {space, first, length, 0, 0, low};
    list.needs[list.count++] = added;
    list.recent = join(list.count - 1u);
    held_range(&list.needs[list.recent], held);
    return true;
}

/* Whether the needs fit TRAM with nothing else in it: what sprites sample from the start of
 * input TRAM, inside the sprite area, the rest of the tiles from its end, and the maps in map
 * RAM. A layout from nothing packs each of the three without a gap, so the sums decide. */
bool gfx2_needs_fit(void)
{
    uint32_t input = *CONS32_GFX2_TRAM_INPUT_SIZE;
    uint32_t area = input > GFX2_SPRITE_AREA ? GFX2_SPRITE_AREA : input;
    uint32_t low = 0, high = 0, maps = 0;

    for (uint32_t i = 0; i < list.count; i++) {
        const Gfx2Need *need = &list.needs[i];
        if (need->space == GFX2_SPACE_MAP) {
            maps += need->bytes;
        } else if (need->low) {
            low += need->bytes;
        } else {
            high += need->bytes;
        }
    }
    return maps <= *CONS32_GFX2_TRAM_MAP_SIZE && low <= area && high <= input - low;
}

/* The listed range that holds a range, and where it is resident. A range in the part of a need
 * that wrapped past the store's end is given alone. */
void gfx2_need_run(uint32_t space, uint32_t source, uint32_t bytes, Gfx2Run *run)
{
    uint32_t delta = 0;

    run->source = source;
    run->end = source + bytes;
    run->offset = 0;
    for (uint32_t i = 0; i <= list.count && list.count != 0; i++) {
        uint32_t n = i == 0 ? list.recent : i - 1u;
        const Gfx2Need *need = &list.needs[n];
        if (need_holds(need, space, source, bytes, &delta)) {
            list.recent = n;
            run->offset = need->offset + delta;
            if (source >= need->source) {
                held_range(need, run);
                run->offset = need->offset;
            }
            return;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
