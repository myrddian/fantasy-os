/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

static void save_controls(void)
{
    gfx_state.saved.mode = *CONS32_MODE;
    gfx_state.saved.raster = *CONS32_VIDEO_RASTER;
    gfx_state.saved.control = *CONS32_PRESENT_CONTROL;
    gfx_state.saved.origin = *CONS32_PRESENT_ORIGIN;
    gfx_state.saved.clip_origin = *CONS32_PRESENT_CLIP_ORIGIN;
    gfx_state.saved.clip_size = *CONS32_PRESENT_CLIP_SIZE;
    gfx_state.saved.key = *CONS32_PRESENT_KEY;
}

static void restore_controls(void)
{
    *CONS32_PRESENT_CONTROL = gfx_state.saved.control;
    *CONS32_PRESENT_ORIGIN = gfx_state.saved.origin;
    *CONS32_PRESENT_CLIP_ORIGIN = gfx_state.saved.clip_origin;
    *CONS32_PRESENT_CLIP_SIZE = gfx_state.saved.clip_size;
    *CONS32_PRESENT_KEY = gfx_state.saved.key;
    *CONS32_GLYPH_CONTROL = 0;
    gfx_regions_reset();
    *CONS32_VIDEO_RASTER = gfx_state.saved.raster;
    *CONS32_MODE = gfx_state.saved.mode;
}

/* For the V2 driver's close and its failed open (v2_session.c). */
void gfx_controls_restore(void)
{
    restore_controls();
}

Cons32DeviceStatus gfx_waiting(uint32_t wait)
{
    gfx_state.job.wait = wait;
    return CONS32_DEVICE_PENDING;
}

static void set_raster(uint32_t mode, uint32_t flags)
{
    bool high = mode == CONS32_GFX_BUFFERED_1024 || mode == CONS32_GFX_DIRECT_1024;
    bool direct = mode == CONS32_GFX_DIRECT_1024 || mode == CONS32_GFX_DIRECT_640;

    gfx_state.raster = high ? 1u : 0u;
    gfx_state.mode = 0;
    if (flags & CONS32_GFX_HIDDEN) {
        gfx_state.mode = 1u;
    } else if (flags & CONS32_GFX_TEXT_OVERLAY) {
        gfx_state.mode = 2u;
    }
    gfx_state.route = direct ? 0u : (high ? CONS32_BUFFER_1024 : CONS32_BUFFER_640);
    gfx_state.width = high ? 1024u : 640u;
    gfx_state.height = high ? 768u : 480u;
    gfx_state.raster_base = high ? (uint32_t)CONS32_HIRES_FRAMEBUFFER : (uint32_t)CONS32_FRAMEBUFFER;
}

/* Binds the driver of a scene session (spec/abi/libgfx-v3.md#the-driver-layer). Until the V2
 * driver shares the working set with a lessee, a V2 machine refuses the session and writes
 * nothing (ruling L12). */
static Cons32DeviceStatus open_scene(uint32_t requested)
{
    uint32_t driver = gfx_driver_detect();
    if (driver == CONS32_GFX_DRIVER_V2) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }
    Cons32DeviceStatus status = gfx_scene_open(requested);
    if (status == CONS32_DEVICE_OK) {
        gfx_state.driver = driver;
    }
    return status;
}

/* After the argument checks a hardware session reads SYSTEM_FEATURES and binds its driver. The
 * claim and the saved controls are the same under both. A pane session binds no driver. */
Cons32DeviceStatus gfx_open_begin(uint32_t mode, uint32_t flags)
{
    uint32_t requested = mode;
    if (mode == CONS32_GFX_DEFAULT) {
        mode = CONS32_GFX_BUFFERED_1024;
    }
    if (mode > CONS32_GFX_DIRECT_640 || flags > CONS32_GFX_HIDDEN ||
        (flags && (mode == CONS32_GFX_BUFFERED_1024 || mode == CONS32_GFX_DIRECT_1024))) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.owner != 0 || __builtin_rdctx(7) == 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (SceneLessee() == TaskId()) {
        return open_scene(requested);
    }
    if (gfx_pane_console()) {
        return gfx_pane_open(requested);
    }
    uint32_t driver = gfx_driver_detect();
    Cons32DeviceStatus claim = GraphicsAcquire();
    if (claim != CONS32_DEVICE_OK) {
        return claim;
    }

    gfx_state.owner = TaskId();
    gfx_state.driver = driver;
    gfx_state.text_step = gfx_text_step;
    set_raster(mode, flags);
    gfx_frame_fences_reset();
    gfx_job_begin(GFX_OPEN);
    uint32_t enabled = gfx_irq_save();
    save_controls();
    if (driver == CONS32_GFX_DRIVER_V2) {
        Cons32DeviceStatus begun = gfx2_open(mode);
        gfx_irq_restore(enabled);
        return begun;
    }
    gfx_release_keeping_scene();
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    gfx_irq_restore(enabled);
    return gfx_waiting(CONS32_GFX_WAIT_FRAME);
}

static Cons32DeviceStatus open_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (*CONS32_VIDEO_FRAME == job->epoch) {
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (job->phase == 0) {
        if (*CONS32_RASTER_BUFFER_CONTROL != 0 || (*CONS32_RASTER_BUFFER_STATUS & 0x303u) ||
            (*CONS32_DISPLAY_COPPER_STATUS & CONS32_COPPER_ENABLE)) {
            return CONS32_DEVICE_CONFLICT;
        }
        if (gfx_blitter_busy()) {
            return gfx_waiting(CONS32_GFX_WAIT_BLIT);
        }

        *CONS32_VIDEO_RASTER = gfx_state.raster;
        *CONS32_MODE = gfx_state.mode;
        *CONS32_PRESENT_CONTROL = 0;
        *CONS32_GLYPH_CONTROL = 0;
        gfx_regions_reset();
        *CONS32_RASTER_BUFFER_CONTROL = gfx_state.route;
        job->epoch = *CONS32_VIDEO_FRAME;
        job->phase = 1;
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }

    uint32_t count = gfx_flip_count();
    uint32_t status = *CONS32_RASTER_BUFFER_STATUS;
    if (!gfx_routing(status) || (status & CONS32_BUFFER_PENDING(gfx_state.route)) ||
        gfx_flip_count() != count) {
        return CONS32_DEVICE_CONFLICT;
    }
    gfx_state.front = gfx_front(status);
    gfx_state.flips = count;
    gfx_state.clip = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    gfx_damage_reset();
    gfx_copper_reset();
    gfx_scene_reset();
    gfx_state.logic = CONS32_GFX_REPLACE;
    gfx_state.queue_open = false;
    gfx_state.queue_handle = 0;
    gfx_state.opened = true;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_close_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_close();
    }
    if (gfx_state.scene) {
        Cons32DeviceStatus closed = gfx_scene_close();
        if (closed == CONS32_DEVICE_OK) {
            gfx_state.driver = 0;
        }
        return closed;
    }
    if (gfx_access() != CONS32_DEVICE_OK) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.job.kind == GFX_CLOSE) {
        return CONS32_DEVICE_BUSY;
    }

    gfx_prepared_reset();
    if (GFX_V2()) {
        return gfx2_close();
    }
    gfx_queue_close_seq();
    gfx_job_begin(GFX_CLOSE);
    uint32_t enabled = gfx_irq_save();
    gfx_release_keeping_scene();
    restore_controls();
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    gfx_irq_restore(enabled);
    return gfx_waiting(CONS32_GFX_WAIT_FRAME);
}

static Cons32DeviceStatus close_step(void)
{
    if (*CONS32_VIDEO_FRAME == gfx_state.job.epoch) {
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (gfx_blitter_busy()) {
        return gfx_waiting(CONS32_GFX_WAIT_BLIT);
    }

    memset(gfx_state.bitmaps, 0, sizeof(gfx_state.bitmaps));
    gfx_atlas_reset();
    gfx_state.opened = false;
    gfx_state.owner = 0;
    gfx_state.driver = 0;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_session_step(void)
{
    GfxJob *job = &gfx_state.job;
    /* Pane and scene sessions end these operations at once, so a detached session that steps
     * one is the V2 driver's. */
    if (gfx_state.detached) {
        return gfx2_session_step();
    }
    if (job->kind == GFX_FRAME) {
        return gfx_frame_step(job);
    }

    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status;
    if (job->kind == GFX_OPEN) {
        status = open_step();
        if (status < 0) {
            gfx_release_keeping_scene();
            restore_controls();
            gfx_state.owner = 0;
            gfx_state.driver = 0;
        }
    } else if (job->kind == GFX_CLOSE) {
        status = close_step();
    } else {
        status = gfx_present_step();
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_open(uint32_t mode, uint32_t flags)
{
    Cons32DeviceStatus status = gfx_open_begin(mode, flags);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

Cons32DeviceStatus gfx_close(void)
{
    Cons32DeviceStatus status = gfx_close_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
