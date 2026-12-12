/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Frames, fences and waits (spec/abi/libg2-v1.md#frames-fences-and-waits). A fence is a commit's
 * stamp, a COMMIT_SEQ value. The library commits only through g2_commit, which finishes the
 * PENDING span before it returns, so `settling` is false here and the shared fence code never
 * writes the device. Every wait sleeps with the FRAME hint and tests the session again after it
 * (design ruling V15); none waits a copy window. */

#define FOREVER 0xffffffffu

/* Whether the event has happened, or the commit that carried the stamp was discarded: by a
 * GRAPHICS_RELEASE, or with a refused set. The commit state is read before FRAME_COMMIT, so a
 * start between the two reads is seen as a start. (As poll in system/libgfx/v2_fence.c.) */
static Cons32DeviceStatus poll(uint32_t fence, uint32_t event)
{
    uint32_t commit = CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS);

    if (!gfx2_started(fence)) {
        bool live = commit == CONS32_GFX2_COMMIT_VALIDATING || commit == CONS32_GFX2_COMMIT_PENDING;
        return live ? CONS32_DEVICE_PENDING : CONS32_DEVICE_CONFLICT;
    }
    if (event == CONS32_G2_STARTED || gfx2_published(fence)) {
        return CONS32_DEVICE_OK;
    }
    return CONS32_DEVICE_PENDING;
}

/* A pending commit starts at the blank that publishes the frame before it, which takes at most
 * G2_SETTLE_FRAMES blanks for frames the library builds: the wait sleeps that many blanks at
 * most and polls once after the last. */
Cons32DeviceStatus g2_slot_wait(bool sleeps)
{
    if (g2_state.probe_wait != NULL) {
        g2_state.probe_wait();
    }
    sleeps = sleeps && __builtin_rdctx(7) != 0;
    for (uint32_t blanks = 0;; blanks++) {
        Cons32DeviceStatus status = g2_access();
        if (status == CONS32_DEVICE_OK) {
            status = poll(gfx2_state.issued, CONS32_G2_STARTED);
        }
        if (status != CONS32_DEVICE_PENDING) {
            return status;
        }
        if (!sleeps) {
            return CONS32_DEVICE_BUSY;
        }
        if (blanks == G2_SETTLE_FRAMES) {
            return CONS32_DEVICE_CONFLICT;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
}

static bool fence_issued(uint32_t fence)
{
    return GFX2_REACHED(gfx2_state.issued, fence) && GFX2_REACHED(fence, gfx2_state.base);
}

/* With interrupts off a wait that would sleep returns BUSY (the design's owner decision 5); a
 * poll, timeout 0, returns PENDING. */
Cons32DeviceStatus g2_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if ((event != CONS32_G2_STARTED && event != CONS32_G2_PUBLISHED) || !fence_issued(fence)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t deadline = *CONS32_VIDEO_FRAME + gfx_timeout_frames(timeout_ms);
    for (;;) {
        status = poll(fence, event);
        if (status != CONS32_DEVICE_PENDING || timeout_ms == 0) {
            return status;
        }
        if (__builtin_rdctx(7) == 0) {
            return CONS32_DEVICE_BUSY;
        }
        if (timeout_ms != FOREVER && GFX2_REACHED(*CONS32_VIDEO_FRAME, deadline)) {
            return status;
        }
        if (timeout_ms == FOREVER && event == CONS32_G2_PUBLISHED) {
            g2_wait_publication(); /* a start is never waited past: it may come before this */
        } else {
            gfx_wait(CONS32_GFX_WAIT_FRAME);
        }
        status = g2_access();
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
}

/* The frame in flight as the frame builder reports it, and the last submit's counts. */
Cons32DeviceStatus g2_frame_status(Cons32G2Frame *out)
{
    Cons32DeviceStatus status = g2_access();
    Cons32GfxFrame frame;

    if (status == CONS32_DEVICE_OK && !g2_word_buffer(out, sizeof(*out))) {
        status = CONS32_DEVICE_INVALID;
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx2_frame_status(&frame);
    out->state = frame.state;
    out->issued = frame.issued;
    out->started = frame.started;
    out->published = frame.published;
    out->cost = frame.cost;
    out->remaining = frame.remaining;
    out->deferred = frame.deferred;
    out->passes = g2_state.submit.passes;
    out->commands = g2_state.submit.commands;
    out->transfers = g2_state.submit.transfers;
    out->submit_cost = g2_state.submit.cost;
    out->text_bytes = g2_state.submit.text_bytes;
    out->bank_words = g2_state.submit.bank_words;
    out->refusal = g2_state.submit.refusal;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
