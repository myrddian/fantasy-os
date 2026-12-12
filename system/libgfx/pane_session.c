/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The pane backend's session (spec/abi/libgfx-v2.md): on a pixel console, gfx_open opens a
 * session whose raster is the console's surface in RAM. The kernel's ConSurface and ConDamage
 * take id 0 for the caller's own console (spec/abi/kernel-v6.md#pixel-consoles). The session
 * takes no graphics claim and touches no graphics hardware: it draws on the CPU, presents by
 * marking damage and waits for a frame by sleeping. */

#define PANE_FRAME_MS 16u /* one frame at 60 Hz, rounded down to whole milliseconds */

bool gfx_pane_console(void)
{
    return ConSurface(0, NULL, NULL, NULL) == 0;
}

Cons32DeviceStatus gfx_hardware_idle(void)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status == CONS32_DEVICE_OK && gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    return status;
}

/* gfx_open_begin has validated mode and flags and found no session open. Only
 * CONS32_GFX_DEFAULT opens a pane: the hardware modes belong to full-screen programs. */
Cons32DeviceStatus gfx_pane_open(uint32_t mode)
{
    if (mode != CONS32_GFX_DEFAULT) {
        return CONS32_GFX_REFUSED;
    }
    uint8_t *pixels = NULL;
    int32_t width = 0;
    int32_t height = 0;
    if (ConSurface(0, &pixels, &width, &height) != 0) {
        return CONS32_DEVICE_INVALID;
    }

    gfx_job_begin(GFX_NONE);
    gfx_state.owner = TaskId();
    gfx_state.pane = true;
    gfx_state.detached = true;
    gfx_state.text_step = gfx_pane_text_step;
    gfx_state.raster = 0;
    gfx_state.route = 0;
    gfx_state.mode = 0;
    gfx_state.width = (uint32_t)width;
    gfx_state.height = (uint32_t)height;
    gfx_state.raster_base = (uint32_t)pixels;
    gfx_state.clip = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    gfx_state.drawn = gfx_box(0, 0, 0, 0);
    gfx_state.presents = 0;
    gfx_damage_reset();
    gfx_state.logic = CONS32_GFX_REPLACE;
    gfx_state.queue_open = false;
    gfx_state.queue_handle = 0;
    gfx_state.opened = true;
    return CONS32_DEVICE_OK;
}

/* Like v1's close, it also ends an upload that is still taking steps. */
Cons32DeviceStatus gfx_pane_close(void)
{
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened) {
        return CONS32_DEVICE_INVALID;
    }
    gfx_job_begin(GFX_NONE);
    gfx_pane_release_all();
    memset(gfx_state.bitmaps, 0, sizeof(gfx_state.bitmaps));
    gfx_atlas_reset();
    gfx_state.pane = false;
    gfx_state.detached = false;
    gfx_state.opened = false;
    gfx_state.owner = 0;
    return CONS32_DEVICE_OK;
}

/* Adds a box the session drew to the union that the next present reports. */
void gfx_pane_mark(const GfxBox *box)
{
    GfxBox *drawn = &gfx_state.drawn;
    if (gfx_empty(box)) {
        return;
    }
    if (gfx_empty(drawn)) {
        *drawn = *box;
        return;
    }
    drawn->left = box->left < drawn->left ? box->left : drawn->left;
    drawn->top = box->top < drawn->top ? box->top : drawn->top;
    drawn->right = box->right > drawn->right ? box->right : drawn->right;
    drawn->bottom = box->bottom > drawn->bottom ? box->bottom : drawn->bottom;
}

/* Marks the union of the drawing since the last present with ConDamage. The fence counts the
 * session's presents from 1. A console freed under the session is no longer the caller's, so
 * ConDamage's -4 comes back as CONS32_DEVICE_INVALID. */
Cons32DeviceStatus gfx_pane_present(uint32_t *fence)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    GfxBox *drawn = &gfx_state.drawn;
    if (!gfx_empty(drawn)) {
        int32_t marked = ConDamage(0, drawn->left, drawn->top, drawn->right - drawn->left,
                                   drawn->bottom - drawn->top);
        if (marked != 0) {
            return marked == KERR_INVALID ? CONS32_DEVICE_INVALID : CONS32_GFX_REFUSED;
        }
    }
    *drawn = gfx_box(0, 0, 0, 0);
    ++gfx_state.presents;
    if (fence) {
        *fence = gfx_state.presents;
    }
    return CONS32_DEVICE_OK;
}

/* Sleeps for one frame, 16 ms (the plan's ruling), and gives the hardware's frame count after. */
Cons32DeviceStatus gfx_pane_wait_frame(uint32_t *frame)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    TaskSleep(PANE_FRAME_MS);
    if (frame) {
        *frame = *CONS32_VIDEO_FRAME;
    }
    return CONS32_DEVICE_OK;
}

/* PaletteSet's -1, for an entry 0 to 15 from a task without the graphics claim, is
 * CONS32_GFX_REFUSED. */
Cons32DeviceStatus gfx_pane_palette_set(uint32_t index, uint32_t rgb)
{
    int32_t result = PaletteSet((int32_t)index, rgb);
    if (result == 0) {
        return CONS32_DEVICE_OK;
    }
    return result == KERR_INVALID ? CONS32_DEVICE_INVALID : CONS32_GFX_REFUSED;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
