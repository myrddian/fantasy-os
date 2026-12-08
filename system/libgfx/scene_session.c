/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copper.h"

/* The scene session (spec/abi/libgfx-v2.md#scene-sessions): a task that holds the scene lease
 * (spec/abi/kernel-v6.md#the-scene-lease) opens it with gfx_open(CONS32_GFX_DEFAULT, 0). It
 * drives the scene engine and its Copper, and nothing the graphics owner keeps: the raster, the
 * presentation registers, the display Copper, the glyph plane, the regions and the Blitter, whose
 * calls gfx_idle refuses with CONS32_GFX_REFUSED. The lease is cooperative, so every scene call
 * checks it, and a hardware session's scene calls are refused while another task holds it. */

/* Whose the scene engine is: a scene session's while its lease holds, and CONFLICT once the
 * lease has returned; a hardware session's while no task holds it, and REFUSED while one does.
 * SceneLessee reads one word without the lock, so a caller with interrupts off keeps the check
 * and its writes together. */
Cons32DeviceStatus gfx_scene_owned(void)
{
    int32_t lessee = SceneLessee();

    if (gfx_state.scene) {
        return lessee == gfx_state.owner ? CONS32_DEVICE_OK : CONS32_DEVICE_CONFLICT;
    }
    return lessee == 0 ? CONS32_DEVICE_OK : CONS32_GFX_REFUSED;
}

/* The scene calls' first check, in place of gfx_hardware_idle: an open session of the caller's
 * with no operation admitted, whose the scene engine is. */
Cons32DeviceStatus gfx_scene_idle(void)
{
    Cons32DeviceStatus status;

    if (!gfx_state.scene) {
        status = gfx_hardware_idle();
    } else if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened) {
        status = CONS32_DEVICE_INVALID;
    } else {
        status = gfx_state.job.kind == GFX_NONE ? CONS32_DEVICE_OK : CONS32_DEVICE_BUSY;
    }
    return status == CONS32_DEVICE_OK ? gfx_scene_owned() : status;
}

/* gfx_open_begin has validated mode and flags and found no session open, and the caller holds
 * the lease. Only CONS32_GFX_DEFAULT opens: the raster modes belong to the graphics owner. The
 * session has no raster and writes no register as it opens. */
Cons32DeviceStatus gfx_scene_open(uint32_t mode)
{
    if (mode != CONS32_GFX_DEFAULT) {
        return CONS32_GFX_REFUSED;
    }
    gfx_job_begin(GFX_NONE);
    gfx_state.owner = TaskId();
    gfx_state.scene = true;
    gfx_state.raster = 0;
    gfx_state.route = 0;
    gfx_state.mode = 0;
    gfx_state.width = 0;
    gfx_state.height = 0;
    gfx_state.clip = gfx_box(0, 0, 0, 0);
    gfx_scene_reset();
    gfx_copper_reset();
    gfx_state.queue_open = false;
    gfx_state.queue_handle = 0;
    gfx_state.opened = true;
    return CONS32_DEVICE_OK;
}

/* Ends the session at once. It writes nothing and keeps the lease, which SceneReturn or the
 * task's end gives back. */
Cons32DeviceStatus gfx_scene_close(void)
{
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened) {
        return CONS32_DEVICE_INVALID;
    }
    gfx_job_begin(GFX_NONE);
    gfx_copper_reset();
    gfx_state.scene = false;
    gfx_state.opened = false;
    gfx_state.owner = 0;
    return CONS32_DEVICE_OK;
}

/* Sleeps until the next vertical blank with WaitFrame and gives the FRAME count after it. */
Cons32DeviceStatus gfx_scene_wait_frame(uint32_t *frame)
{
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.job.kind != GFX_NONE) {
        return CONS32_DEVICE_BUSY;
    }
    WaitFrame();
    if (frame) {
        *frame = *CONS32_VIDEO_FRAME;
    }
    return CONS32_DEVICE_OK;
}

/* A Copper call's first check: the scene domain goes with the scene engine and the display
 * domain with the owner's hardware session. */
Cons32DeviceStatus gfx_copper_idle(uint32_t domain)
{
    return domain == CONS32_GFX_COPPER_SCENE ? gfx_scene_idle() : gfx_hardware_idle();
}

/* GRAPHICS_RELEASE for the owner's own session as it opens and closes. The write clears both
 * working Copper selects (peripherals v5), and while a lease is held the scene select is the
 * lessee's: it is written back at once, so the lessee's scene Copper stays selected for its next
 * SUBMIT. Nothing else the write clears is the lessee's. The caller holds interrupts off, so no
 * change of the lease falls between the read and the write back. */
void gfx_release_keeping_scene(void)
{
    bool leased = SceneLessee() != 0;
    uint32_t select = *CONS32_SCENE_COPPER;

    *CONS32_GRAPHICS_RELEASE = 1;
    if (leased) {
        *CONS32_SCENE_COPPER = select;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
