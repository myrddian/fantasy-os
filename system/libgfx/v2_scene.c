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

/* What a layer samples: its tile block and its map at the size its control word selects.
 * False when the list of needs is full. */
bool gfx2_layer_needs(const Gfx2Scene *scene, uint32_t layer)
{
    uint32_t control = scene->layer[layer][1];
    uint32_t entries = (32u << ((control >> 4) & 3u)) * (32u << ((control >> 6) & 3u));
    Gfx2Run run;

    if ((control & BG_ENABLED) == 0) {
        return true;
    }
    return gfx2_need(GFX2_SPACE_INPUT, GFX2_TILE_STORE + GFX2_MAP_BYTES * ((control >> 8) & 7u),
                     GFX2_MAP_BYTES, false, &run) &&
           gfx2_need(GFX2_SPACE_MAP, GFX2_MAP_STORE + GFX2_MAP_BYTES * layer, 2u * entries, false,
                     &run);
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
        Cons32DeviceStatus status =
            step ? gfx2_commit_start(GFX2_PART_SCENE, scene_flip != 0, stamp)
                 : gfx2_commit(GFX2_PART_SCENE, scene_flip != 0, stamp);
        if (status != CONS32_DEVICE_BUSY) {
            gfx2_batch_close();
        }
        return status;
    }
    return gfx2_batch_commit(GFX2_PART_BOTH, (gfx_state.route == 0 ? FLIP_RASTER : 0u) | scene_flip,
                             step, stamp);
}

/* A frame of the scene part alone, without the scene flip, once the part is the session's to
 * write: the COPYs that place the staged map entries and, with `loads`, the loads of a plan that
 * has more of them than a part has transfers. Never sleeps. */
static Cons32DeviceStatus only_frame(const Gfx2Plan *loads, bool step, uint32_t *stamp)
{
    Gfx2Part part;
    Cons32DeviceStatus status = admit(CONS32_GFX_FRAME_STARTED, 0);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_part_begin(&part);
    gfx2_stores_head(&part);
    if (loads != NULL) {
        gfx2_part_loads(&part, loads, 0, loads->loads);
    }
    if (!gfx2_part_end(&part)) {
        return CONS32_DEVICE_NO_SPACE;
    }
    status = commit(0, step, stamp);
    if (status == CONS32_DEVICE_OK) {
        gfx2_stores_placed();
    }
    return status;
}

/* The same with the wait for the frame's publication, after which scene staging is free again
 * and the scene part can be written anew. A caller with interrupts off cannot wait: the frame
 * is committed, so that it is not asked for again, and the call is busy. */
static Cons32DeviceStatus load_frame(const Gfx2Plan *loads)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    uint32_t stamp;
    Cons32DeviceStatus status = only_frame(loads, false, &stamp);

    while (status == CONS32_DEVICE_BUSY && sleeps) {
        gfx_wait(GFX2_WAIT_HINT());
        status = only_frame(loads, false, &stamp);
    }
    if (loads != NULL) {
        gfx2_plan_done(status == CONS32_DEVICE_OK);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    return sleeps ? gfx2_wait(stamp, CONS32_GFX_FRAME_PUBLISHED, NO_LIMIT) : CONS32_DEVICE_BUSY;
}

/* The commit of a frame that only places the staged map entries, for a step. */
Cons32DeviceStatus gfx2_scene_place_step(uint32_t *stamp)
{
    return only_frame(NULL, true, stamp);
}

Cons32DeviceStatus gfx2_scene_place(void)
{
    return load_frame(NULL);
}

/* The accepted sprites by priority, 512 bytes: kept off the stack. With them, what the budget
 * gave the scene being submitted, which gfx_frame_status reports once its frame is committed. */
static Gfx2Painter painter;
static uint32_t budget_drawn, budget_dropped, budget_samples;

/* The scene's plan, once nothing has to be committed before its frame. Each turn admits the
 * scene, lists what it samples, applies the sprite budget and plans. A plan with more loads
 * than a part has transfers, or with no transfers left beside the staged map entries, first
 * commits a frame that only loads or places, and the next turn plans what is left. */
static Cons32DeviceStatus planned(Gfx2Scene *scene, Gfx2Plan *plan, uint32_t *result)
{
    for (;;) {
        Cons32DeviceStatus status = admit(CONS32_GFX_FRAME_PUBLISHED, 0);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        gfx2_needs_begin();
        bool listed = gfx2_layer_needs(scene, 0) && gfx2_layer_needs(scene, 1);
        budget_drawn = gfx2_budget(scene, &painter, &budget_samples, &budget_dropped);
        plan->transfers = gfx2_stores_staged();
        *result = listed && painter.listed ? gfx2_plan(plan, scene, &painter) : GFX2_PLAN_REFUSED;
        if (*result == GFX2_PLAN_REFUSED) {
            return CONS32_DEVICE_NO_SPACE;
        }
        if (plan->load_frames == 0) {
            return CONS32_DEVICE_OK;
        }
        status = load_frame(*result == GFX2_PLAN_RESIDENT ? plan : NULL);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
}

/* A resident plan's loads are in TRAM once its frame is committed. A streamed frame's bands
 * write over TRAM, so after it only what the frame itself left in place is resident. */
Cons32DeviceStatus gfx2_scene_submit(uint32_t *fence)
{
    Gfx2Plan plan;
    uint32_t result, stamp;
    Gfx2Scene *scene;
    Cons32DeviceStatus status = gfx2_scene_record(&scene);

    if (status == CONS32_DEVICE_OK) {
        status = planned(scene, &plan, &result);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    bool streamed = result == GFX2_PLAN_STREAMED;
    if (gfx2_scene_build(scene, &painter, &plan)) {
        gfx2_state.scene_size = scene->size;
        status = commit(FLIP_SCENE, false, &stamp);
    } else {
        status = CONS32_DEVICE_NO_SPACE;
    }
    if (!streamed) {
        gfx2_plan_done(status == CONS32_DEVICE_OK);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (streamed) {
        gfx2_stream_committed();
    }
    gfx2_stores_placed();
    gfx2_state.sprites_drawn = budget_drawn;
    gfx2_state.sprites_dropped = budget_dropped;
    gfx2_state.samples = budget_samples;
    gfx2_state.streamed = streamed ? 1u : 0u;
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
