/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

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

/* The enabled sprites in index order with a running total. The first whose cost would raise
 * the total above the budget is dropped with every enabled sprite after it, even one that costs
 * nothing. A sprite clipped away costs 0 and counts as drawn. Sprites share their runs of
 * tiles, so one whose run lies in the range that the last need listed costs two compares. */
uint32_t gfx2_budget(const Gfx2Scene *scene, Gfx2Painter *painter, uint32_t *samples,
                     uint32_t *dropped)
{
    Gfx2Run run = {0, 0, 0};
    uint32_t total = 0, drawn = 0, lost = 0;

    memset(painter->count, 0, sizeof(painter->count));
    memset(painter->samples, 0, sizeof(painter->samples));
    memset(painter->rows, 0, sizeof(painter->rows));
    painter->listed = true;
    for (uint32_t word = 0; word < GFX2_SPRITES / 32u; word++) {
        uint32_t bits = scene->enabled[word];
        for (uint32_t index = 32u * word; bits != 0; index++, bits >>= 1) {
            uint32_t cost = scene->cost[index];
            if ((bits & 1u) == 0) {
                continue;
            }
            if (lost != 0 || cost > GFX2_SPRITE_BUDGET - total) {
                lost++;
                continue;
            }
            uint32_t priority = scene->kind[index] & 3u;
            uint32_t affine = scene->kind[index] >> 2;
            uint32_t source = scene->source[index];
            total += cost;
            drawn++;
            painter->list[priority][painter->count[priority]++] = (uint8_t)index;
            painter->samples[affine] += cost;
            painter->rows[affine] += scene->rows[index];
            if (source < run.source || scene->end[index] > run.end) {
                painter->listed = gfx2_need(GFX2_SPACE_INPUT, source, scene->end[index] - source,
                                            true, &run) && painter->listed;
            }
        }
    }
    *samples = total;
    *dropped = lost;
    return drawn;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
