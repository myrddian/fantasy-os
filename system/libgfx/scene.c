/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

static uint32_t active_fence;
static bool fence_live;

bool gfx_signed_half(int32_t value)
{
    return value >= -32768 && value <= 32767;
}

/* Scene mutations require an idle renderer and the scene engine (gfx_scene_owned), and in a
 * hardware session a stable raster route. A scene session has no route and no Blitter of its
 * own to wait for. */
Cons32DeviceStatus gfx_scene_guard(void)
{
    Cons32DeviceStatus status = gfx_scene_owned();
    if (status == CONS32_DEVICE_OK && !gfx_state.scene) {
        status = gfx_guard(false);
    }
    if (GFX_V2()) {
        return status; /* no V1 renderer to be busy */
    }
    if (status == CONS32_DEVICE_PENDING ||
        (status == CONS32_DEVICE_OK && (*CONS32_VIDEO_STATUS & 3u) != GFX_RENDER_IDLE)) {
        return CONS32_DEVICE_BUSY;
    }
    return status;
}

void gfx_scene_reset(void)
{
    fence_live = false;
}

/* Writes SUBMIT, with the renderer idle, and returns BUSY whenever the hardware refused it. A
 * refused write changes nothing, so the renderer is still idle and nothing was published; an
 * accepted SUBMIT leaves the renderer busy or ready, or, after a vertical blank, published. */
static Cons32DeviceStatus submit_accepted(void)
{
    uint32_t published = *CONS32_VIDEO_PUBLISHED;

    *CONS32_VIDEO_SUBMIT = 1;
    if ((*CONS32_VIDEO_STATUS & 3u) == GFX_RENDER_IDLE && *CONS32_VIDEO_PUBLISHED == published) {
        return CONS32_DEVICE_BUSY;
    }
    active_fence = published + 1u;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_scene_submit(uint32_t *fence)
{
    if (!gfx_word_pointer(fence)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_scene_submit(fence);
    }
    /* A renderer must not latch assets from a tile copy that can still fail partway. */
    if (GFX_PREPARED_TILES_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    uint32_t enabled = gfx_irq_save();
    status = gfx_scene_guard();
    if (status == CONS32_DEVICE_OK && gfx_blitter_busy()) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        status = submit_accepted();
    }
    if (status == CONS32_DEVICE_OK) {
        fence_live = true;
        *fence = active_fence;
    }
    gfx_irq_restore(enabled);
    return status;
}

/* The scene engine is still the session's, and a hardware session's route is unchanged. */
static Cons32DeviceStatus scene_current(void)
{
    Cons32DeviceStatus status = gfx_scene_owned();
    if (status == CONS32_DEVICE_OK && !gfx_state.scene && !GFX_CURRENT()) {
        return CONS32_DEVICE_CONFLICT;
    }
    return status;
}

Cons32DeviceStatus gfx_scene_poll(uint32_t fence)
{
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_scene_poll(fence);
    }
    if (!fence_live || fence != active_fence) {
        return CONS32_DEVICE_CONFLICT;
    }
    uint32_t enabled = gfx_irq_save();
    uint32_t state = *CONS32_VIDEO_STATUS & 3u;
    uint32_t published = *CONS32_VIDEO_PUBLISHED;
    Cons32DeviceStatus current = scene_current();
    if (current != CONS32_DEVICE_OK) {
        status = current;
    } else if (published == fence) {
        status = CONS32_DEVICE_OK;
    } else if (published + 1u == fence && state != GFX_RENDER_IDLE) {
        status = CONS32_DEVICE_PENDING;
    } else {
        status = CONS32_DEVICE_CONFLICT;
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_scene_wait(uint32_t fence)
{
    Cons32DeviceStatus status;
    do {
        status = gfx_scene_poll(fence);
        if (status == CONS32_DEVICE_PENDING && __builtin_rdctx(7) != 0) {
            TaskYield();
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

Cons32DeviceStatus gfx_scene_size(uint32_t width, uint32_t height, uint32_t backdrop)
{
    if (width == 0 || width > 640u || height == 0 || height > 480u || backdrop > 255u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_scene_size(width, height, backdrop);
    }
    uint32_t enabled = gfx_irq_save();
    status = gfx_scene_guard();
    if (status == CONS32_DEVICE_OK) {
        *CONS32_VIDEO_SCENE_SIZE = CONS32_PACK_XY(width, height);
        *CONS32_VIDEO_BACKDROP = backdrop;
    }
    gfx_irq_restore(enabled);
    return status;
}

/* The presentation registers stay the graphics owner's while a lease is held, so the owner
 * places the lessee's scene without waiting for its renders; a scene session is refused by
 * gfx_hardware_idle. */
static Cons32DeviceStatus compose_guard(void)
{
    if (SceneLessee() == 0) {
        return gfx_scene_guard();
    }
    Cons32DeviceStatus status = gfx_guard(false);
    return status == CONS32_DEVICE_PENDING ? CONS32_DEVICE_BUSY : status;
}

Cons32DeviceStatus gfx_scene_compose(const Cons32GfxComposition *composition)
{
    if (!gfx_word_buffer(composition, sizeof(*composition))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32GfxComposition value = *composition;
    if (value.control > 3u || value.key > 255u || !gfx_signed_half(value.x) ||
        !gfx_signed_half(value.y) || !gfx_signed_half(value.clip.x) ||
        !gfx_signed_half(value.clip.y) || value.clip.width > 65535u || value.clip.height > 65535u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_PREPARED_BANK_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    uint32_t enabled = gfx_irq_save();
    status = compose_guard();
    if (status == CONS32_DEVICE_OK) {
        *CONS32_PRESENT_ORIGIN = CONS32_PACK_XY(value.x, value.y);
        *CONS32_PRESENT_CLIP_ORIGIN = CONS32_PACK_XY(value.clip.x, value.clip.y);
        *CONS32_PRESENT_CLIP_SIZE = CONS32_PACK_XY(value.clip.width, value.clip.height);
        *CONS32_PRESENT_KEY = value.key;
        *CONS32_PRESENT_CONTROL = value.control;
    }
    gfx_irq_restore(enabled);
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
