/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "v2_needs.h"

#include <cons32_gfx2.h>
#include <string.h>

/* The streamed plan (spec/abi/libgfx-v3-frames.md#the-plan): a scene whose needs do not fit
 * TRAM together is cut, in painter's order, into the fewest consecutive groups that each fit.
 * A group has TRAM to itself while it draws: its extents are laid out with nothing else there.
 * The band body holds each group's LOADs before its draws, and the output buffer carries the
 * picture from one group to the next. What those LOADs are is v2_stream_rows.c's: only the rows
 * that another group wrote over. */

#define ITEMS (GFX2_SPRITES + 2u)
#define ITEM_LAYER GFX2_SPRITES /* item 128 is BG0 and 129 BG1; a lower one is that sprite */
#define BG_ENABLED 1u

/* Painter's order as one list, from the plan to the build of the same submit. It is kept from
 * the end of the array downwards: item i of the order is ITEM(i), so that a run of sprites
 * lies as gfx2_build_sprites walks it, from its last entry to its first. */
static uint8_t items[ITEMS];
static uint32_t item_count;
#define ITEM(i) items[ITEMS - 1u - (i)]

/* Where each group has its extents, from the plan to the build of the same submit. */
static Gfx2Layout layout;

/* The backdrop, which samples nothing, is not listed: it is drawn before the first group. A
 * priority's sprites are drawn from the end of its list, which is the order kept here. */
static void painters_order(const Gfx2Scene *scene, const Gfx2Painter *painter)
{
    uint32_t at = ITEMS;

    for (uint32_t p = 4; p > 0; p--) {
        uint32_t enabled_here = BG_ENABLED + 2u * (p - 1u);
        uint32_t sprites = painter->count[p - 1u];
        if ((scene->layer[1][1] & 7u) == enabled_here) {
            items[--at] = (uint8_t)(ITEM_LAYER + 1u);
        }
        if ((scene->layer[0][1] & 7u) == enabled_here) {
            items[--at] = (uint8_t)ITEM_LAYER;
        }
        at -= sprites;
        memcpy(&items[at], painter->list[p - 1u], sprites);
    }
    item_count = ITEMS - at;
}

/* Lists what an item samples. False when the list of needs is full. Sprites share their runs:
 * `held` is the listed range that the last sprite's run lay in, and one whose run lies in it
 * too adds nothing, which `added` tells. */
static bool item_needs(const Gfx2Scene *scene, uint32_t item, Gfx2Run *held, bool *added)
{
    *added = true;
    if (item >= ITEM_LAYER) {
        held->end = 0;
        return gfx2_layer_needs(scene, item - ITEM_LAYER);
    }
    if (scene->source[item] >= held->source && scene->end[item] <= held->end) {
        *added = false;
        return true;
    }
    return gfx2_need(GFX2_SPACE_INPUT, scene->source[item], scene->end[item] - scene->source[item],
                     true, held);
}

/* The longest group from item `first`: the item after its last, with the group's needs listed.
 * The item that no longer fits has changed the list, which is then made again without it. */
static uint32_t group_end(const Gfx2Scene *scene, uint32_t first)
{
    Gfx2Run held = {0, 0, 0};
    uint32_t end = first;
    bool added;

    gfx2_needs_begin();
    while (end < item_count && item_needs(scene, ITEM(end), &held, &added) &&
           (!added || gfx2_needs_fit())) {
        end++;
    }
    if (end < item_count) {
        held.end = 0;
        gfx2_needs_begin();
        for (uint32_t i = first; i < end; i++) {
            (void)item_needs(scene, ITEM(i), &held, &added);
        }
    }
    return end;
}

/* The listed needs as the group's extents: what sprites sample from the start of input TRAM
 * upwards, and the rest from the end of its space downwards. False when the extents of the
 * groups so far are more than a part has transfers, a run that wraps being two. */
static bool group_layout(uint32_t *extents, uint32_t *transfers)
{
    uint32_t low = 0, high = *CONS32_GFX2_TRAM_INPUT_SIZE, map = *CONS32_GFX2_TRAM_MAP_SIZE;
    uint32_t count;
    const Gfx2Need *needs = gfx2_needs(&count);

    for (uint32_t i = 0; i < count; i++) {
        const Gfx2Need *need = &needs[i];
        Gfx2Extent extent = {need->space, need->source, need->bytes, low, 0};
        if (need->space == GFX2_SPACE_MAP) {
            map -= need->bytes;
            extent.offset = map;
        } else if (need->low) {
            low += need->bytes;
        } else {
            high -= need->bytes;
            extent.offset = high;
        }
        *transfers += gfx2_need_pieces(need->space, need->source, need->bytes);
        if (*transfers > GFX2_SCENE_TRANSFERS) {
            return false;
        }
        layout.extent[(*extents)++] = extent;
    }
    return true;
}

/* The staged map entries take scene transfers too. When the loads do not fit beside them, a
 * frame of their own places them first, and the plan is made again with none staged. */
uint32_t gfx2_stream_plan(Gfx2Plan *plan, const Gfx2Scene *scene, const Gfx2Painter *painter)
{
    uint32_t extents = 0, transfers = 0;

    painters_order(scene, painter);
    layout.groups = 0;
    for (uint32_t first = 0; first < item_count;) {
        uint32_t end = group_end(scene, first);
        layout.first[layout.groups] = (uint8_t)extents;
        plan->group_item[layout.groups] = (uint8_t)first;
        if (end == first || !group_layout(&extents, &transfers)) {
            return GFX2_PLAN_REFUSED;
        }
        layout.groups++;
        first = end;
    }
    layout.first[layout.groups] = (uint8_t)extents;
    plan->group_item[layout.groups] = (uint8_t)item_count;
    plan->groups = layout.groups;
    transfers = gfx2_stream_rows(plan, &layout);
    if (plan->transfers + transfers > GFX2_SCENE_TRANSFERS) {
        plan->load_frames = 1;
    }
    plan->transfers += transfers;
    return GFX2_PLAN_STREAMED;
}

/* Where a range of a store lies in TRAM while a group draws: in one of the group's extents. A
 * range in the part of a run that wrapped past the store's end is given alone. */
void gfx2_stream_run(uint32_t group, uint32_t space, uint32_t source, uint32_t bytes,
                     Gfx2Run *run)
{
    uint32_t delta;

    run->source = source;
    run->end = source + bytes;
    run->offset = 0;
    for (uint32_t i = layout.first[group]; i < layout.first[group + 1u]; i++) {
        const Gfx2Extent *extent = &layout.extent[i];
        if (extent->space != space ||
            !gfx2_range_inside(source, bytes, extent->source, extent->bytes, &delta)) {
            continue;
        }
        run->offset = extent->offset + delta;
        if (source >= extent->source) {
            run->source = extent->source;
            run->end = extent->source + extent->bytes;
            run->offset = extent->offset;
        }
        return;
    }
}

/* The band body after the backdrop: each group's loads of the rows that another group wrote
 * over, then its layers and its runs of sprites. Every sprite's slot is written, with the tile
 * base of its own group's layout, so each is marked dirty first, and is out of date again for
 * the scene after this one. */
void gfx2_stream_body(Gfx2Build *build)
{
    const Gfx2Plan *plan = build->plan;
    uint32_t group = 0;

    memset(build->scene->dirty, 0xff, sizeof(build->scene->dirty));
    for (uint32_t item = 0; item < item_count;) {
        if (group < plan->groups && item == plan->group_item[group]) {
            build->group = group;
            build->run.end = 0;
            gfx2_part_loads(&build->part, plan, plan->group_first[group],
                            plan->group_first[group + 1u]);
            group++;
        }
        if (ITEM(item) >= ITEM_LAYER) {
            gfx2_build_background(build, ITEM(item) - ITEM_LAYER);
            item++;
            continue;
        }
        uint32_t end = item;
        while (end < plan->group_item[group] && ITEM(end) < ITEM_LAYER) {
            end++;
        }
        gfx2_build_sprites(build, &items[ITEMS - end], end - item);
        item = end;
    }
    gfx2_state.sprites_stale = true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
