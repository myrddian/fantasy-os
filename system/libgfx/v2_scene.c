/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* Scenes under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver):
 * gfx_scene_submit applies the sprite budget to the scene record (v2_scene_record.c), plans
 * residency, builds the scene part and commits it with what the batch has drawn, in one frame. */

#define NO_LIMIT 0xffffffffu
#define BG_ENABLED 1u
#define FLIP_RASTER 1u
#define FLIP_SCENE 2u

typedef struct {
    uint32_t fence; /* the last submitted scene's, */
    bool live; /* while there is one */
} Scenes;

static Scenes scenes;

void gfx2_scene_reset(void)
{
    scenes.live = false;
    gfx2_scene_record_free();
    gfx2_residency_reset();
    gfx2_stores_reset();
    gfx2_scene_surfaces_reset();
}

/* What the layers sample: each enabled layer's tile block and its map at the size its control
 * word selects. The budget's walk lists the sprites' runs after them. */
static bool layer_needs(const Gfx2Scene *scene)
{
    Gfx2Run run;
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
 * next drawing waits for this frame to start before it takes slots that the scene part names.
 * A step commits without the wait for the copy window, which its later steps see through. */
static Cons32DeviceStatus commit(uint32_t scene_flip, bool step, uint32_t *stamp)
{
    if (gfx2_batch_count() == 0) {
        Cons32DeviceStatus status = step ? gfx2_commit_start(GFX2_PART_SCENE, scene_flip != 0, stamp)
                                         : gfx2_commit(GFX2_PART_SCENE, scene_flip != 0, stamp);
        if (status != CONS32_DEVICE_BUSY) {
            gfx2_batch_close();
        }
        return status;
    }
    return gfx2_batch_commit(GFX2_PART_BOTH, (gfx_state.route == 0 ? FLIP_RASTER : 0u) | scene_flip,
                             step, stamp);
}

/* The listed needs made resident. The staged map entries take scene transfers too: when the
 * loads do not fit beside them, the entries are placed first, by a frame of their own, which a
 * caller with interrupts off cannot wait for. */
static Cons32DeviceStatus resident(Gfx2Plan *plan)
{
    plan->transfers = gfx2_stores_staged();
    if (gfx2_plan(plan) == GFX2_PLAN_RESIDENT) {
        return CONS32_DEVICE_OK;
    }
    if (!plan->crowded || gfx2_stores_staged() == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }
    Cons32DeviceStatus status = gfx2_scene_place();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    plan->transfers = 0;
    return gfx2_plan(plan) == GFX2_PLAN_RESIDENT ? CONS32_DEVICE_OK : CONS32_DEVICE_NO_SPACE;
}

/* The accepted sprites by priority, 512 bytes: kept off the stack. */
static Gfx2Painter painter;

Cons32DeviceStatus gfx2_scene_submit(uint32_t *fence)
{
    Gfx2Plan plan;
    uint32_t samples, dropped, stamp;
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    if (status == CONS32_DEVICE_OK) {
        status = admit(CONS32_GFX_FRAME_PUBLISHED, 0);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    bool listed = layer_needs(scene);
    uint32_t drawn = gfx2_budget(scene, &painter, &samples, &dropped);
    status = listed && painter.listed ? resident(&plan) : CONS32_DEVICE_NO_SPACE;
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!gfx2_scene_build(scene, &painter, &plan)) {
        gfx2_plan_done(false);
        return CONS32_DEVICE_NO_SPACE;
    }
    gfx2_state.scene_size = scene->size;
    status = commit(FLIP_SCENE, false, &stamp);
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

/* The commit of a frame that only places the staged map entries: the COPYs in the scene part,
 * without a scene flip, once the part is the session's to write. Never sleeps. */
Cons32DeviceStatus gfx2_scene_place_step(uint32_t *stamp)
{
    Gfx2Part part;
    Cons32DeviceStatus status = admit(CONS32_GFX_FRAME_STARTED, 0);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_part_begin(&part);
    gfx2_stores_head(&part);
    (void)gfx2_part_end(&part);
    status = commit(0, true, stamp);
    if (status == CONS32_DEVICE_OK) {
        gfx2_stores_placed();
    }
    return status;
}

/* The same for a caller that can sleep, with the wait for the frame's publication, after which
 * scene staging is free again and a scene may be submitted at once. */
Cons32DeviceStatus gfx2_scene_place(void)
{
    uint32_t stamp;
    Cons32DeviceStatus status = CONS32_DEVICE_BUSY;

    if (__builtin_rdctx(7) == 0) {
        return status;
    }
    while (status == CONS32_DEVICE_BUSY) {
        status = gfx2_scene_place_step(&stamp);
        if (status == CONS32_DEVICE_BUSY) {
            gfx_wait(GFX2_WAIT_HINT());
        }
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    return gfx2_wait(stamp, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
