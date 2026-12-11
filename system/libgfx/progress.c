/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

GfxState gfx_state;

bool gfx_input_pointer(const uint8_t *pointer, uint32_t length)
{
    uint32_t address = (uint32_t)pointer;
    uint32_t limit = *CONS32_RAM_SIZE;
    return length == 0 || (address != 0 && address < limit && length <= limit - address);
}

bool gfx_word_buffer(const void *pointer, uint32_t length)
{
    return pointer && !((uint32_t)pointer & 3u) && gfx_input_pointer(pointer, length);
}

bool gfx_word_pointer(const void *pointer)
{
    return gfx_word_buffer(pointer, 4u);
}

Cons32DeviceStatus gfx_access(void)
{
    if (gfx_state.owner == 0 || gfx_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    return CONS32_DEVICE_OK;
}

/* An open session of the caller's with no operation admitted. A scene session has no raster,
 * bitmaps or Blitter, so every call that asks this is refused there. */
Cons32DeviceStatus gfx_idle(void)
{
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.scene) {
        return CONS32_GFX_REFUSED;
    }
    if (gfx_state.queue_job != 0 && !gfx_blitter_busy()) {
        gfx_queue_close_seq();
    }
    return gfx_state.job.kind == GFX_NONE ? CONS32_DEVICE_OK : CONS32_DEVICE_BUSY;
}

void gfx_job_begin(uint32_t kind)
{
    memset(&gfx_state.job, 0, sizeof(gfx_state.job));
    gfx_state.job.kind = kind;
}

static Cons32GfxProgress progress(void)
{
    const GfxJob *job = &gfx_state.job;
    Cons32GfxProgress next = {job->wait, 0, 0};
    if (!job->cancel && job->kind == GFX_UPLOAD) {
        next.offset = gfx_upload_offset();
        next.length = gfx_upload_length();
    }
    if (!job->cancel && job->kind == GFX_TEXT && job->phase == 1u && job->index < job->length) {
        next.offset = job->index;
        next.length = 1;
    }
    return next;
}

Cons32DeviceStatus gfx_progress(Cons32GfxProgress *next)
{
    if (!gfx_word_buffer(next, sizeof(*next)) || gfx_access() != CONS32_DEVICE_OK ||
        gfx_state.job.kind == GFX_NONE) {
        return CONS32_DEVICE_INVALID;
    }
    *next = progress();
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus advance(const uint8_t *slice)
{
    switch (gfx_state.job.kind) {
    case GFX_OPEN:
    case GFX_CLOSE:
    case GFX_FRAME:
    case GFX_PRESENT:
        return gfx_session_step();
    case GFX_FILL:
    case GFX_RECT:
    case GFX_LINE:
        return gfx_raster_step();
    case GFX_UPLOAD:
        return gfx_upload_step(slice);
    case GFX_BLIT:
        return gfx_blit_step();
    case GFX_TEXT:
        /* gfx_text_step, or a pane session's own step, set at open: no per-step check. */
        return gfx_state.text_step(slice);
    case GFX_COPPER:
        return gfx_copper_step();
    case GFX_DRAW2:
        return gfx2_draw_step();
    }
    return CONS32_DEVICE_INVALID;
}

Cons32DeviceStatus gfx_step(const uint8_t *slice, uint32_t length, uint32_t *result)
{
    if (gfx_access() != CONS32_DEVICE_OK || (result && !gfx_word_pointer(result)) ||
        gfx_state.job.kind == GFX_NONE) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32GfxProgress next = progress();
    if (length != next.length || !gfx_input_pointer(slice, length)) {
        return CONS32_DEVICE_INVALID;
    }

    GfxJob *job = &gfx_state.job;
    job->wait = CONS32_GFX_WAIT_NONE;
    Cons32DeviceStatus status = advance(slice);
    if (status != CONS32_DEVICE_PENDING) {
        if (status == CONS32_DEVICE_OK && result) {
            *result = job->result;
        }
        job->kind = GFX_NONE;
    }
    return status;
}

/* Sleeps for a wait hint: until a frame, until the Blitter retires, or for one yield. The caller
 * has interrupts enabled. */
void gfx_wait(uint32_t wait)
{
#if __CONS32_PROFILE__
    if (wait == CONS32_GFX_WAIT_FRAME) {
        WaitFrame();
        return;
    }
    if (wait == CONS32_GFX_WAIT_BLIT) {
        BlitWait();
        return;
    }
#endif
    TaskYield();
}

Cons32DeviceStatus gfx_run(const uint8_t *bytes, uint32_t *result)
{
    Cons32DeviceStatus status;
    do {
        Cons32GfxProgress next = progress();
        const uint8_t *slice = next.length ? bytes + next.offset : NULL;
        status = gfx_step(slice, next.length, result);
        if (status == CONS32_DEVICE_PENDING && gfx_state.job.wait != CONS32_GFX_WAIT_NONE) {
            if (__builtin_rdctx(7) != 0) {
                gfx_wait(gfx_state.job.wait);
            } else if (gfx_state.job.kind == GFX_DRAW2 && !gfx_state.job.admitted) {
                /* The V2 driver's drawing waits for a frame, which a caller with interrupts off
                 * cannot do: nothing was recorded, and the call is busy (ruling G13). */
                gfx_state.job.kind = GFX_NONE;
                return CONS32_DEVICE_BUSY;
            }
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

Cons32DeviceStatus gfx_cancel(void)
{
    if (gfx_access() != CONS32_DEVICE_OK || gfx_state.job.kind == GFX_NONE) {
        return CONS32_DEVICE_INVALID;
    }
    GfxJob *job = &gfx_state.job;
    if (job->kind == GFX_CLOSE) {
        return CONS32_DEVICE_BUSY;
    }
    if (job->kind == GFX_OPEN) {
        return gfx_close_begin();
    }
    if (job->admitted) {
        job->cancel = true;
        return CONS32_DEVICE_PENDING;
    }
    job->kind = GFX_NONE;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
