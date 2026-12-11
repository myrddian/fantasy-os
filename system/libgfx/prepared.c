/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include "../../kernel/seq_abi.h"

#define SEQ_IRQ (1u << 8)
#define SEQ_COPY 0x30000000u
#define SEQ_PUBLISH 0x80000000u
#define SEQ_DISPLAY_STAGE 0xf005e800u
#define SEQ_TERMINAL_EVENTS (SEQ_EVENT_DONE | SEQ_EVENT_ERROR | SEQ_EVENT_CANCELLED)

enum { SEQ_ARMED = 4, SEQ_DONE = 9, SEQ_CANCELLED, SEQ_ERROR };

typedef int32_t (*PrepareFn)(const SeqConfig *, const void *);
typedef int32_t (*JobFn)(uint32_t);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);

GfxPreparedJob gfx_prepared_job;
static PrepareFn prepare_job;
static JobFn start_job, close_job;
static StatusFn status_job;
static WaitFn wait_job;

bool gfx_prepared_available(void)
{
    if ((*CONS32_IRQ_ENABLE & SEQ_IRQ) == 0) {
        return false;
    }
    if (prepare_job == NULL) {
        start_job = (JobFn)SymLookup("SeqStartGraphics");
        close_job = (JobFn)SymLookup("SeqClose");
        status_job = (StatusFn)SymLookup("SeqStatus");
        wait_job = (WaitFn)SymLookup("SeqWait");
        if (start_job != NULL && close_job != NULL && status_job != NULL && wait_job != NULL) {
            prepare_job = (PrepareFn)SymLookup("SeqPrepareGraphics");
        }
    }
    return prepare_job != NULL;
}

static bool owns_job(uint32_t handle)
{
    return handle != 0 && handle == gfx_prepared_job.handle && gfx_state.opened &&
           gfx_access() == CONS32_DEVICE_OK;
}

static bool future_frame(uint32_t target)
{
    uint32_t distance = target - *CONS32_VIDEO_FRAME;
    return distance != 0 && distance <= 0x7fffffffu;
}

static Cons32DeviceStatus prepare_copy(uint32_t destination, const void *source, uint32_t length,
                                       bool display, uint32_t frame, uint32_t *out)
{
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    if (gfx_prepared_job.handle != 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (!gfx_prepared_available()) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }
    const uint32_t list[] = {SEQ_COPY, 0, display ? SEQ_PUBLISH : 0, frame, 0, 0};
    const uint32_t descriptor[] = {0, destination, length / 4u, 0};
    const SeqConfig config = {list, display ? 3u : 2u, descriptor, 1, length,
                              SEQ_AUTH_GRAPHICS, 0, 0};
    int32_t handle = prepare_job(&config, source);
    if (handle < 0) {
        return handle;
    }
    gfx_prepared_job = (GfxPreparedJob){(uint32_t)handle, frame, display, false};
    *out = gfx_prepared_job.handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_tile_upload_prepare(uint32_t first, const uint8_t *bytes,
                                            uint32_t length, uint32_t *job)
{
    if (first >= GFX_TILE_COUNT || length == 0 || length % GFX_TILE_BYTES != 0 ||
        length > (GFX_TILE_COUNT - first) * GFX_TILE_BYTES || !gfx_word_buffer(bytes, length) ||
        !gfx_word_pointer(job)) {
        return CONS32_DEVICE_INVALID;
    }
    /* The sequencer has no tile endpoint in peripherals v14 (ruling L7). */
    if (GFX_V2()) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }
    uint32_t destination = (uint32_t)(CONS32_TILE_RAM + first * GFX_TILE_BYTES);
    return prepare_copy(destination, bytes, length, false, 0, job);
}

Cons32DeviceStatus gfx_display_prepare(const Cons32GfxDisplayBank *bank, uint32_t target_frame,
                                       uint32_t *job)
{
    if (!gfx_word_buffer(bank, sizeof(*bank)) || !gfx_word_pointer(job) ||
        !future_frame(target_frame)) {
        return CONS32_DEVICE_INVALID;
    }
    return prepare_copy(SEQ_DISPLAY_STAGE, bank, sizeof(*bank), true, target_frame, job);
}

Cons32DeviceStatus gfx_prepared_start(uint32_t job)
{
    if (!owns_job(job) || gfx_prepared_job.started) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t enabled = gfx_irq_save();
    if (gfx_prepared_job.display) {
        status = gfx_scene_owned();
        if (status == CONS32_DEVICE_OK && !gfx_epoch_current()) {
            status = CONS32_DEVICE_CONFLICT;
        }
        if (status == CONS32_DEVICE_OK && !future_frame(gfx_prepared_job.target_frame)) {
            status = CONS32_DEVICE_REFUSED;
        }
    } else {
        status = gfx_scene_guard();
    }
    gfx_irq_restore(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = start_job(job);
        gfx_prepared_job.started = status == CONS32_DEVICE_OK;
    }
    return status;
}

static void copy_status(const SeqStatusInfo *native, Cons32GfxPreparedStatus *out)
{
    uint32_t state = CONS32_GFX_PREPARED_RUNNING;
    switch (native->state) {
    case SEQ_ARMED: state = CONS32_GFX_PREPARED_ARMED; break;
    case SEQ_DONE: state = CONS32_GFX_PREPARED_DONE; break;
    case SEQ_CANCELLED: state = CONS32_GFX_PREPARED_CANCELLED; break;
    case SEQ_ERROR: state = CONS32_GFX_PREPARED_ERROR; break;
    }
    *out = (Cons32GfxPreparedStatus){state, native->progress, native->error, native->error_address,
                                    (native->events & SEQ_EVENT_PUBLISHED) != 0};
}

static Cons32DeviceStatus query(uint32_t job, uint32_t timeout, bool wait,
                                Cons32GfxPreparedStatus *out)
{
    if (!owns_job(job) || !gfx_word_buffer(out, sizeof(*out)) ||
        (timeout > 0x7fffffffu && timeout != 0xffffffffu)) {
        return CONS32_DEVICE_INVALID;
    }
    if (!gfx_prepared_job.started) {
        *out = (Cons32GfxPreparedStatus){CONS32_GFX_PREPARED_STAGED, 0, 0, 0, 0};
        return wait ? CONS32_DEVICE_PENDING : CONS32_DEVICE_OK;
    }
    SeqStatusInfo native;
    int32_t status = wait ? wait_job(job, SEQ_TERMINAL_EVENTS, timeout, &native)
                          : status_job(job, &native);
    if (status < 0) {
        return status;
    }
    if (native.state >= SEQ_DONE ||
        (native.events & (SEQ_TERMINAL_EVENTS | SEQ_EVENT_PUBLISHED)) != 0) {
        /* PROGRESS and STATUS can precede an event in the first kernel snapshot. */
        status = status_job(job, &native);
        if (status < 0) {
            return status;
        }
    }
    copy_status(&native, out);
    return wait && native.state < SEQ_DONE ? CONS32_DEVICE_PENDING : CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_prepared_status(uint32_t job, Cons32GfxPreparedStatus *out)
{
    return query(job, 0, false, out);
}

Cons32DeviceStatus gfx_prepared_wait(uint32_t job, uint32_t timeout_ms, Cons32GfxPreparedStatus *out)
{
    return query(job, timeout_ms, true, out);
}

Cons32DeviceStatus gfx_prepared_close(uint32_t job)
{
    if (!owns_job(job)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = close_job(job);
    gfx_prepared_job = (GfxPreparedJob){0};
    return status;
}

void gfx_prepared_reset(void)
{
    if (gfx_prepared_job.handle != 0) {
        gfx_prepared_close(gfx_prepared_job.handle);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
