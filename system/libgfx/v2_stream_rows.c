/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* What a streamed scene loads (spec/abi/libgfx-v3-frames.md#the-plan). Each group has TRAM to
 * itself while it draws, so a group's extents lie over those of the others. A row of TRAM that
 * a group needs is one of three kinds, by the group that wrote the row last before it, in the
 * order the groups draw and from the last group of a band round to the first of the next:
 * - no other group writes the row, or the first group that does finds that the last one left
 *   its own bytes there: the row is loaded once, before the bands, and no band loads it;
 * - the group before left the same bytes there: the row is not loaded at all;
 * - the group before left other bytes: the group loads the row in every band.
 * A group's loads are the rows of the third kind, as whole ranges. The rows loaded once stay in
 * place for the whole frame, so they are resident after it, and a later frame finds them. */

#define TILE_STORE_END (GFX2_TILE_STORE + GFX2_TILE_STORE_BYTES)

enum { ROWS_SAME, ROWS_ONCE, ROWS_BAND };

/* The ranges loaded once by the plan in hand, from the plan to the commit of its frame. */
static Gfx2Extent once[GFX2_SCENE_TRANSFERS];
static uint32_t once_count;

/* Whether two extents put the same bytes of their store in the rows of TRAM that both cover.
 * The tile store is taken modulo its size, as a run that wraps past its end is. */
static bool same_bytes(const Gfx2Extent *a, const Gfx2Extent *b)
{
    uint32_t apart = (a->source - a->offset) - (b->source - b->offset);

    return (a->space == GFX2_SPACE_INPUT ? apart & (GFX2_TILE_STORE_BYTES - 1u) : apart) == 0;
}

/* The kind of the row at `at` of a group's extent, and in `next` where the rows of that kind
 * end: at the extent's end, or where an extent of another group begins or ends. */
static uint32_t row_kind(const Gfx2Layout *layout, uint32_t group, const Gfx2Extent *own,
                         uint32_t at, uint32_t *next)
{
    uint32_t end = own->offset + own->bytes;
    uint32_t nearest = layout->groups; /* how many groups back the row was written last */
    bool same = false;

    for (uint32_t i = 0, g = 0; i < layout->first[layout->groups]; i++) {
        const Gfx2Extent *other = &layout->extent[i];
        uint32_t other_end = other->offset + other->bytes;
        while (i >= layout->first[g + 1u]) {
            g++;
        }
        if (g == group || other->space != own->space || other_end <= at) {
            continue;
        }
        if (other->offset > at) {
            end = other->offset < end ? other->offset : end;
            continue;
        }
        uint32_t back = g < group ? group - g : group + layout->groups - g;
        end = other_end < end ? other_end : end;
        if (back < nearest) {
            nearest = back;
            same = same_bytes(own, other);
        }
    }
    *next = end;
    if (nearest == layout->groups) {
        return ROWS_ONCE;
    }
    if (!same) {
        return ROWS_BAND;
    }
    /* An earlier group of the same band, or the last group of the band before. */
    return nearest <= group ? ROWS_SAME : ROWS_ONCE;
}

/* The rows `from` up to `to` of an extent as a load: a range of the store and where it goes. */
static Gfx2Extent rows_of(const Gfx2Extent *own, uint32_t from, uint32_t to)
{
    Gfx2Extent rows = {own->space, own->source + (from - own->offset), to - from, from, 0};

    if (rows.space == GFX2_SPACE_INPUT && rows.source >= TILE_STORE_END) {
        rows.source -= GFX2_TILE_STORE_BYTES;
    }
    return rows;
}

/* Adds a load to the plan. False when a part has no transfers left for it. */
static bool add_load(Gfx2Plan *plan, const Gfx2Extent *rows, uint32_t *transfers)
{
    *transfers += gfx2_need_pieces(rows->space, rows->source, rows->bytes);
    if (*transfers > GFX2_SCENE_TRANSFERS) {
        return false;
    }
    plan->load[plan->loads++] = *rows;
    return true;
}

/* Rows `from` up to `to` of an extent, all of one kind: those that every band loads go into
 * the plan, and those loaded once are noted. False when either has no room. */
static bool note(Gfx2Plan *plan, const Gfx2Extent *own, uint32_t from, uint32_t to,
                 uint32_t kind, uint32_t *transfers)
{
    Gfx2Extent rows = rows_of(own, from, to);

    if (from == to || kind == ROWS_SAME) {
        return true;
    }
    if (kind == ROWS_BAND) {
        return add_load(plan, &rows, transfers);
    }
    if (once_count == GFX2_SCENE_TRANSFERS) {
        return false;
    }
    once[once_count++] = rows;
    return true;
}

/* An extent of a group, cut where the kind of its rows changes. */
static bool extent_rows(Gfx2Plan *plan, const Gfx2Layout *layout, uint32_t group,
                        const Gfx2Extent *own, uint32_t *transfers)
{
    uint32_t end = own->offset + own->bytes;
    uint32_t from = own->offset, kind = ROWS_SAME, next = end;

    for (uint32_t at = own->offset; at < end; at = next) {
        uint32_t here = row_kind(layout, group, own, at, &next);
        if (here == kind) {
            continue;
        }
        if (!note(plan, own, from, at, kind, transfers)) {
            return false;
        }
        from = at;
        kind = here;
    }
    return note(plan, own, from, end, kind, transfers);
}

/* The loads of every group, and then those that come once: of the ranges noted, the ones that
 * are not resident already, from a frame before this one. */
static bool split(Gfx2Plan *plan, const Gfx2Layout *layout, uint32_t *transfers)
{
    for (uint32_t g = 0; g < layout->groups; g++) {
        plan->group_first[g] = (uint8_t)plan->loads;
        for (uint32_t i = layout->first[g]; i < layout->first[g + 1u]; i++) {
            if (!extent_rows(plan, layout, g, &layout->extent[i], transfers)) {
                return false;
            }
        }
    }
    plan->group_first[layout->groups] = (uint8_t)plan->loads;
    for (uint32_t i = 0; i < once_count; i++) {
        if (!gfx2_residency_holds(&once[i]) && !add_load(plan, &once[i], transfers)) {
            return false;
        }
    }
    return true;
}

/* Cutting the extents can take more transfers than a part has, which the whole extents never
 * do: every group then loads all of its own in every band, and nothing is left resident. */
uint32_t gfx2_stream_rows(Gfx2Plan *plan, const Gfx2Layout *layout)
{
    uint32_t transfers = 0;

    plan->loads = 0;
    once_count = 0;
    if (split(plan, layout, &transfers)) {
        return transfers;
    }
    plan->loads = 0;
    once_count = 0;
    transfers = 0;
    for (uint32_t i = 0; i < layout->first[layout->groups]; i++) {
        (void)add_load(plan, &layout->extent[i], &transfers);
    }
    for (uint32_t g = 0; g <= layout->groups; g++) {
        plan->group_first[g] = layout->first[g];
    }
    return transfers;
}

/* The plan's frame is committed. Its bands wrote over TRAM, so of what was resident only the
 * ranges that it loaded once, or found in place, are known to be there. */
void gfx2_stream_committed(void)
{
    gfx2_residency_keep(once, once_count);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
