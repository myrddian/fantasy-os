/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <stdlib.h>
#include <string.h>

/* The scene record (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver): the scene calls store
 * V1's register and descriptor values in RAM, and gfx_scene_submit reads them. The record, 7 KiB,
 * is taken from the program's heap by the first scene call of a session and starts as the V1
 * registers do at reset. */

#define SPRITE_ENABLE 1u

static Gfx2Scene *held;

void gfx2_scene_record_free(void)
{
    if (held != NULL) {
        free(held);
    }
    held = NULL;
}

/* The record, for a session that still has its display. Every slot is out of date at first. */
Cons32DeviceStatus gfx2_scene_record(Gfx2Scene **scene)
{
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (held == NULL) {
        held = malloc(sizeof(Gfx2Scene));
        if (held == NULL) {
            return CONS32_DEVICE_NO_SPACE;
        }
        memset(held, 0, sizeof(Gfx2Scene));
        memset(held->dirty, 0xff, sizeof(held->dirty));
        held->size = GFX2_SCENE_SIZE_RESET;
    }
    *scene = held;
    return CONS32_DEVICE_OK;
}

/* A sprite's cost and rows, for the budget and the frame's cost, and the range of the tile
 * store that its run of W x H tiles takes. */
static void measure(Gfx2Scene *scene, uint32_t index)
{
    const uint32_t *words = scene->sprites[index];
    uint32_t tiles = (1u + ((words[2] >> 16) & 0x3fu)) * (1u + ((words[2] >> 24) & 0x3fu));
    uint32_t rows;

    scene->cost[index] = gfx2_sprite_box(words, scene->size, &rows);
    scene->rows[index] = (uint16_t)rows;
    scene->kind[index] = (uint8_t)(((words[3] >> 4) & 3u) | ((words[3] & 2u) << 1));
    scene->source[index] = GFX2_TILE_STORE + GFX_TILE_BYTES * (words[2] & 0x1fffu);
    scene->end[index] = scene->source[index] + GFX_TILE_BYTES * tiles;
}

/* A new size changes what the viewport keeps of every sprite. */
Cons32DeviceStatus gfx2_scene_size(uint32_t width, uint32_t height, uint32_t backdrop)
{
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    scene->backdrop = backdrop;
    if (scene->size != CONS32_PACK_XY(width, height)) {
        scene->size = CONS32_PACK_XY(width, height);
        for (uint32_t i = 0; i < GFX2_SPRITES; i++) {
            if ((scene->enabled[i / 32u] >> (i & 31u)) & 1u) {
                measure(scene, i);
            }
        }
    }
    return status;
}

Cons32DeviceStatus gfx2_scene_background(uint32_t layer, const Cons32GfxBackground *background)
{
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    if (status == CONS32_DEVICE_OK) {
        uint32_t *values = scene->layer[layer];
        values[0] = CONS32_PACK_XY(background->scroll_x, background->scroll_y);
        values[1] = background->control;
        if (layer == 1u) {
            values[2] = (uint32_t)background->matrix.pa;
            values[3] = (uint32_t)background->matrix.pb;
            values[4] = (uint32_t)background->matrix.pc;
            values[5] = (uint32_t)background->matrix.pd;
            values[6] = (uint32_t)background->ref_x;
            values[7] = (uint32_t)background->ref_y;
        }
    }
    return status;
}

/* The words are the caller's locals, in the data-stack homes, which a block move may not read:
 * they are stored one by one. */
Cons32DeviceStatus gfx2_scene_sprite(uint32_t index, const uint32_t *words)
{
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t bit = 1u << (index & 31u);
    for (uint32_t i = 0; i < GFX2_SPRITE_WORDS; i++) {
        scene->sprites[index][i] = words[i];
    }
    if ((words[3] & SPRITE_ENABLE) != 0) {
        scene->enabled[index / 32u] |= bit;
        scene->dirty[index / 32u] |= bit;
        measure(scene, index);
    } else {
        scene->enabled[index / 32u] &= ~bit;
    }
    return status;
}

/* Only an enabled sprite has anything to clear. */
Cons32DeviceStatus gfx2_sprites_disable(uint32_t first, uint32_t count)
{
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    for (uint32_t i = first; status == CONS32_DEVICE_OK && i < first + count; i++) {
        uint32_t *enabled = &scene->enabled[i / 32u];
        if (*enabled == 0) {
            i |= 31u;
        } else if ((*enabled >> (i & 31u)) & 1u) {
            *enabled &= ~(1u << (i & 31u));
            scene->sprites[i][3] = 0;
        }
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
