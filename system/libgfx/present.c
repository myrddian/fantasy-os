/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* A hardware session's frames and presents (spec/abi/libgfx-v1.md): waiting for a vertical blank,
 * flipping a buffered page and revealing a hidden raster. session.c opens and closes the session
 * and runs these steps; pane and scene sessions answer here at once. */

Cons32DeviceStatus gfx_wait_frame_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_wait_frame(NULL);
    }
    if (gfx_state.scene) {
        return gfx_scene_wait_frame(NULL);
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_frame_begin();
    }
    gfx_job_begin(GFX_FRAME);
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    return gfx_waiting(CONS32_GFX_WAIT_FRAME);
}

Cons32DeviceStatus gfx_present_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_present(NULL);
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_present_begin();
    }
    gfx_job_begin(GFX_PRESENT);
    if (gfx_state.route == 0) {
        gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }
    return CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx_frame_step(GfxJob *job)
{
    uint32_t frame = *CONS32_VIDEO_FRAME;
    if (frame == job->epoch) {
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }
    job->result = frame;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_present_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (gfx_state.route == 0) {
        return gfx_epoch_current() ? gfx_frame_step(job) : CONS32_DEVICE_CONFLICT;
    }
    if (!job->admitted) {
        Cons32DeviceStatus ready = gfx_guard(false);
        if (ready != CONS32_DEVICE_OK) {
            return ready;
        }
        job->epoch = gfx_flip_count();
#if __CONS32_PROFILE__
        Cons32DeviceStatus written = gfx_write_word(CONS32_RASTER_FLIP, gfx_state.route);
        if (written != CONS32_DEVICE_OK) {
            return written;
        }
#else
        *CONS32_RASTER_FLIP = gfx_state.route;
#endif
        job->admitted = true;
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }

    uint32_t count = gfx_flip_count();
    uint32_t status = *CONS32_RASTER_BUFFER_STATUS;
    if (!gfx_routing(status)) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (gfx_flip_count() != count) {
        return CONS32_DEVICE_PENDING;
    }
    bool pending = (status & CONS32_BUFFER_PENDING(gfx_state.route)) != 0;
    uint32_t front = gfx_front(status);
    if (pending && count == job->epoch && front == gfx_state.front) {
        return gfx_waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (pending || count != job->epoch + 1u || front == gfx_state.front) {
        return CONS32_DEVICE_CONFLICT;
    }
    gfx_state.front = front;
    gfx_state.flips = count;
    gfx_damage_advance();
    job->result = count;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_present(uint32_t *fence)
{
    if (fence && !gfx_word_pointer(fence)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        return gfx_pane_present(fence);
    }
    Cons32DeviceStatus status = gfx_present_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, fence) : status;
}

Cons32DeviceStatus gfx_wait_frame(uint32_t *frame)
{
    if (frame && !gfx_word_pointer(frame)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        return gfx_pane_wait_frame(frame);
    }
    if (gfx_state.scene) {
        return gfx_scene_wait_frame(frame);
    }
    Cons32DeviceStatus status = gfx_wait_frame_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, frame) : status;
}

Cons32DeviceStatus gfx_reveal(void)
{
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t enabled = gfx_irq_save();
    if (!gfx_epoch_current()) {
        status = CONS32_DEVICE_CONFLICT;
    } else if (gfx_state.mode != 1u) {
        status = CONS32_DEVICE_INVALID;
    } else {
        *CONS32_MODE = 0;
        gfx_state.mode = 0;
    }
    gfx_irq_restore(enabled);
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
