/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <stdlib.h>
#include <string.h>

/* Scenes under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver): the scene
 * calls store V1's register and descriptor values in the scene record, and gfx_scene_submit
 * applies the sprite budget, plans residency, builds the scene part and commits it with what the
 * batch has drawn, in one frame. The record, 6 KiB, is taken from the program's heap by the
 * first scene call of a session and starts as the V1 registers do at reset. */

#define NO_LIMIT 0xffffffffu
#define SPRITE_ENABLE 1u
#define BG_ENABLED 1u
#define FLIP_RASTER 1u
#define FLIP_SCENE 2u

typedef struct {
    Gfx2Scene *record;
    uint32_t fence; /* the last submitted scene's, */
    bool live; /* while there is one */
} Scenes;

static Scenes scenes;

void gfx2_scene_reset(void)
{
    if (scenes.record != NULL) {
        free(scenes.record);
    }
    memset(&scenes, 0, sizeof(scenes));
    gfx2_residency_reset();
    gfx2_stores_reset();
    gfx2_scene_surfaces_reset();
}

/* The record, for a session that still has its display. */
static Cons32DeviceStatus record(void)
{
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (scenes.record == NULL) {
        scenes.record = malloc(sizeof(Gfx2Scene));
        if (scenes.record == NULL) {
            return CONS32_DEVICE_NO_SPACE;
        }
        memset(scenes.record, 0, sizeof(Gfx2Scene));
        scenes.record->size = GFX2_SCENE_SIZE_RESET;
    }
    return CONS32_DEVICE_OK;
}

/* A sprite's cost and rows, for the budget and the frame's cost, and the tiles of its run. */
static void measure(Gfx2Scene *scene, uint32_t index)
{
    const uint32_t *words = scene->sprites[index];
    uint32_t rows;

    scene->cost[index] = gfx2_sprite_box(words, scene->size, &rows);
    scene->rows[index] = (uint16_t)rows;
    scene->tiles[index] =
        (uint16_t)((1u + ((words[2] >> 16) & 0x3fu)) * (1u + ((words[2] >> 24) & 0x3fu)));
}

/* A new size changes what the viewport keeps of every sprite. */
Cons32DeviceStatus gfx2_scene_size(uint32_t width, uint32_t height, uint32_t backdrop)
{
    Cons32DeviceStatus status = record();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    Gfx2Scene *scene = scenes.record;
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
    Cons32DeviceStatus status = record();

    if (status == CONS32_DEVICE_OK) {
        uint32_t *values = scenes.record->layer[layer];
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
    Cons32DeviceStatus status = record();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    Gfx2Scene *scene = scenes.record;
    uint32_t bit = 1u << (index & 31u);
    for (uint32_t i = 0; i < GFX2_SPRITE_WORDS; i++) {
        scene->sprites[index][i] = words[i];
    }
    if ((words[3] & SPRITE_ENABLE) != 0) {
        scene->enabled[index / 32u] |= bit;
        measure(scene, index);
    } else {
        scene->enabled[index / 32u] &= ~bit;
    }
    return status;
}

/* Only an enabled sprite has anything to clear. */
Cons32DeviceStatus gfx2_sprites_disable(uint32_t first, uint32_t count)
{
    Cons32DeviceStatus status = record();

    for (uint32_t i = first; status == CONS32_DEVICE_OK && i < first + count; i++) {
        uint32_t *enabled = &scenes.record->enabled[i / 32u];
        if (*enabled == 0) {
            i |= 31u;
        } else if ((*enabled >> (i & 31u)) & 1u) {
            *enabled &= ~(1u << (i & 31u));
            scenes.record->sprites[i][3] = 0;
        }
    }
    return status;
}

/* What the scene samples: each enabled layer's tile block and its map at the size its control
 * word selects, and each accepted sprite's run of tiles. Sprites share their runs, so one that
 * lies in the range the last one listed costs two compares. */
static bool needs(const Gfx2Scene *scene, const Gfx2Painter *painter)
{
    Gfx2Run run = {0, 0, 0};
    bool listed = true;

    gfx2_needs_begin();
    for (uint32_t layer = 0; layer < 2u; layer++) {
        uint32_t control = scene->layer[layer][1];
        uint32_t entries = (32u << ((control >> 4) & 3u)) * (32u << ((control >> 6) & 3u));
        if ((control & BG_ENABLED) == 0) {
            continue;
        }
        listed = listed &&
                 gfx2_need(GFX2_SPACE_INPUT, GFX2_TILE_STORE + GFX2_MAP_BYTES * ((control >> 8) & 7u),
                           GFX2_MAP_BYTES, false, &run) &&
                 gfx2_need(GFX2_SPACE_MAP, GFX2_MAP_STORE + GFX2_MAP_BYTES * layer, 2u * entries,
                           false, &run);
    }
    run.end = 0;
    for (uint32_t n = 0; listed && n < painter->first[4]; n++) {
        uint32_t index = painter->order[n];
        uint32_t source = GFX2_TILE_STORE + GFX_TILE_BYTES * (scene->sprites[index][2] & 0x1fffu);
        uint32_t end = source + GFX_TILE_BYTES * scene->tiles[index];
        if (source < run.source || end > run.end) {
            listed = gfx2_need(GFX2_SPACE_INPUT, source, end - source, true, &run);
        }
    }
    return listed;
}

/* A scene joins the batch only while its transfers lie in the owner's own slots: a batch that
 * has reached the sprite slots is committed first, without a flip, and the scene waits for its
 * frame. */
static Cons32DeviceStatus batch_ready(void)
{
    if (gfx2_batch_count() <= GFX2_OWNER_SLOTS) {
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = gfx2_flush_full(false);

    return status == CONS32_DEVICE_OK ? CONS32_DEVICE_BUSY : status;
}

/* The scene part is the session's to write once nothing of its own is pending or in flight
 * (item 9 of "What callers observe"). Its gate is disarmed here, so that a part left half
 * written is never carried by a later commit. */
static Cons32DeviceStatus admit(uint32_t event, uint32_t timeout)
{
    Cons32DeviceStatus status = gfx2_wait(gfx2_state.issued, event, timeout);

    if (status == CONS32_DEVICE_PENDING) {
        return CONS32_DEVICE_BUSY;
    }
    /* A commit that was discarded will not start: the session draws on, if it has its display. */
    if (status != CONS32_DEVICE_OK && status != CONS32_DEVICE_CONFLICT) {
        return status;
    }
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    status = batch_ready();
    if (status == CONS32_DEVICE_OK) {
        uint32_t enabled = gfx_irq_save();
        gfx2_gate_disarm(GFX2_PART_SCENE);
        gfx_irq_restore(enabled);
    }
    return status;
}

/* Commits the scene part, with the batch's drawing when it has any: one frame. A direct
 * session's drawing flips the raster, as at any flush. The batch is closed either way, so the
 * next drawing waits for this frame to start before it takes slots that the scene part names. */
static Cons32DeviceStatus commit(uint32_t scene_flip, uint32_t *stamp)
{
    if (gfx2_batch_count() == 0) {
        Cons32DeviceStatus status = gfx2_commit(GFX2_PART_SCENE, scene_flip != 0, stamp);
        if (status != CONS32_DEVICE_BUSY) {
            gfx2_batch_close();
        }
        return status;
    }
    return gfx2_batch_commit(GFX2_PART_BOTH, (gfx_state.route == 0 ? FLIP_RASTER : 0u) | scene_flip,
                             false, stamp);
}

Cons32DeviceStatus gfx2_scene_submit(uint32_t *fence)
{
    Gfx2Painter painter;
    Gfx2Plan plan;
    uint32_t samples, dropped, stamp;
    Cons32DeviceStatus status = record();

    if (status == CONS32_DEVICE_OK) {
        status = admit(CONS32_GFX_FRAME_PUBLISHED, 0);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    const Gfx2Scene *scene = scenes.record;
    uint32_t drawn = gfx2_budget(scene, &painter, &samples, &dropped);
    if (!needs(scene, &painter) || gfx2_plan(&plan) != GFX2_PLAN_RESIDENT) {
        return CONS32_DEVICE_NO_SPACE;
    }
    if (!gfx2_scene_build(scene, &painter, &plan)) {
        gfx2_plan_done(false);
        return CONS32_DEVICE_NO_SPACE;
    }
    gfx2_state.scene_size = scene->size;
    status = commit(FLIP_SCENE, &stamp);
    gfx2_plan_done(status == CONS32_DEVICE_OK);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_stores_placed();
    gfx2_state.sprites_drawn = drawn;
    gfx2_state.sprites_dropped = dropped;
    gfx2_state.samples = samples;
    gfx2_state.streamed = 0;
    scenes.fence = stamp;
    scenes.live = true;
    *fence = stamp;
    return CONS32_DEVICE_OK;
}

/* Only the last submitted scene's fence is live, as under V1. */
Cons32DeviceStatus gfx2_scene_poll(uint32_t fence)
{
    if (!scenes.live || fence != scenes.fence || !gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    return gfx2_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0);
}

/* A frame that only places the staged map entries, for a caller that can sleep: it waits for
 * the scene part, commits the COPYs without a scene flip and waits for their publication, after
 * which scene staging is free again and a scene may be submitted at once. */
Cons32DeviceStatus gfx2_scene_place(void)
{
    Gfx2Part part;
    uint32_t stamp;
    Cons32DeviceStatus status = CONS32_DEVICE_BUSY;

    if (__builtin_rdctx(7) == 0) {
        return status;
    }
    while (status == CONS32_DEVICE_BUSY) {
        status = admit(CONS32_GFX_FRAME_STARTED, NO_LIMIT);
        if (status == CONS32_DEVICE_BUSY) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_part_begin(&part);
    gfx2_stores_head(&part);
    (void)gfx2_part_end(&part);
    status = commit(0, &stamp);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_stores_placed();
    return gfx2_wait(stamp, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
