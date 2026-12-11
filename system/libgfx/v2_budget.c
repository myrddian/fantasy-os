/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The sprite budget (spec/abi/libgfx-v3.md#the-sprite-budget): the V2 device has none, so the
 * driver applies the rule of peripherals v4 before it builds a scene, and both drivers draw the
 * same sprites. A sprite's cost is worked out once, by the call that sets it, so a submit only
 * adds the costs up. */

#define SPRITE_ENABLE 1u
#define SPRITE_AFFINE 2u
#define HALF(word) ((int32_t)(((word) & 0xffffu) ^ 0x8000u) - 0x8000)
#define KEPT(value, limit) ((value) < 0 ? 0 : (value) > (limit) ? (limit) : (value))

/* The V1 destination box: the plain box of the pivot and the size in tiles, or the affine box of
 * words 8 and 9, cut by the viewport. */
uint32_t gfx2_sprite_box(const uint32_t *words, uint32_t scene_size, uint32_t *rows)
{
    int32_t left = HALF(words[0]);
    int32_t top = HALF(words[0] >> 16);
    int32_t width, height;

    *rows = 0;
    if ((words[3] & SPRITE_ENABLE) == 0) {
        return 0;
    }
    if ((words[3] & SPRITE_AFFINE) != 0) {
        left += HALF(words[8]);
        top += HALF(words[8] >> 16);
        width = 1 + (int32_t)(words[9] & 0x7ffu);
        height = 1 + (int32_t)((words[9] >> 16) & 0x7ffu);
    } else {
        left -= HALF(words[1]);
        top -= HALF(words[1] >> 16);
        width = 8 * (1 + (int32_t)((words[2] >> 16) & 0x3fu));
        height = 8 * (1 + (int32_t)((words[2] >> 24) & 0x3fu));
    }
    int32_t scene_width = (int32_t)(scene_size & 0xffffu);
    int32_t scene_height = (int32_t)(scene_size >> 16);
    int32_t right = left + width, bottom = top + height;
    int32_t columns = KEPT(right, scene_width) - KEPT(left, scene_width);
    int32_t kept = KEPT(bottom, scene_height) - KEPT(top, scene_height);

    if (columns <= 0 || kept <= 0) {
        return 0;
    }
    *rows = (uint32_t)kept;
    return (uint32_t)columns * (uint32_t)kept;
}

/* The accepted sprites, a bit each, into painter's order: `next` holds where each priority's
 * part of the list begins, priority 3 first, and the walk goes from the highest index down. */
static void painters_order(const Gfx2Scene *scene, const uint32_t *accepted, uint32_t *next,
                           Gfx2Painter *painter)
{
    for (uint32_t word = GFX2_SPRITES / 32u; word > 0; word--) {
        uint32_t bits = accepted[word - 1u];
        for (uint32_t bit = 32; bits != 0; bit--, bits <<= 1) {
            uint32_t index = 32u * (word - 1u) + bit - 1u;
            if ((bits & 0x80000000u) != 0) {
                painter->order[next[3u - ((scene->sprites[index][3] >> 4) & 3u)]++] = (uint8_t)index;
            }
        }
    }
}

/* The enabled sprites in index order with a running total. The first whose cost would raise
 * the total above the budget is dropped with every enabled sprite after it, even one that costs
 * nothing. A sprite clipped away costs 0 and counts as drawn. */
uint32_t gfx2_budget(const Gfx2Scene *scene, Gfx2Painter *painter, uint32_t *samples,
                     uint32_t *dropped)
{
    uint32_t accepted[GFX2_SPRITES / 32u] = {0, 0, 0, 0};
    uint32_t count[4] = {0, 0, 0, 0};
    uint32_t total = 0, drawn = 0, lost = 0;

    for (uint32_t word = 0; word < GFX2_SPRITES / 32u; word++) {
        uint32_t bits = scene->enabled[word];
        for (uint32_t bit = 0; bits != 0; bit++, bits >>= 1) {
            uint32_t index = 32u * word + bit;
            if ((bits & 1u) == 0) {
                continue;
            }
            if (lost != 0 || scene->cost[index] > GFX2_SPRITE_BUDGET - total) {
                lost++;
                continue;
            }
            total += scene->cost[index];
            accepted[word] |= 1u << bit;
            count[3u - ((scene->sprites[index][3] >> 4) & 3u)]++;
            drawn++;
        }
    }
    painter->first[0] = 0;
    for (uint32_t rank = 0; rank < 4u; rank++) {
        painter->first[rank + 1u] = painter->first[rank] + count[rank];
        count[rank] = painter->first[rank];
    }
    if (drawn != 0) {
        painters_order(scene, accepted, count, painter);
    }
    *samples = total;
    *dropped = lost;
    return drawn;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
