/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* Fences (spec/abi/libgfx-v3-frames.md#committing-a-frame, Waiting). A fence is its commit's
 * stamp. It has started when FRAME_COMMIT has reached it, and is published when FRAME_PUBLISHED
 * has reached the FRAME_STARTED value read on seeing the start. Frames start and publish only at
 * vertical blanks, so the waits sleep a frame at a time (ruling L11). */

/* Notes a new active set, with the count of the frame that it started. */
static void observe(void)
{
    uint32_t enabled = gfx_irq_save();
    uint32_t latched = *CONS32_GFX2_FRAME_COMMIT;

    if (latched != gfx2_state.seen_commit) {
        gfx2_state.seen_commit = latched;
        gfx2_state.seen_frame = *CONS32_GFX2_FRAME_STARTED;
    }
    gfx_irq_restore(enabled);
}

/* A stamp at or before the base was not issued by this session's commits: nothing waits on it. */
static bool before_session(uint32_t stamp)
{
    return GFX2_REACHED(gfx2_state.base, stamp);
}

bool gfx2_started(uint32_t stamp)
{
    if (before_session(stamp)) {
        return true;
    }
    observe();
    return GFX2_REACHED(gfx2_state.seen_commit, stamp);
}

/* A frame older than the last one seen to start was published before that one could start. */
bool gfx2_published(uint32_t stamp)
{
    if (before_session(stamp)) {
        return true;
    }
    return gfx2_started(stamp) && GFX2_REACHED(*CONS32_GFX2_FRAME_PUBLISHED, gfx2_state.seen_frame);
}

/* Whether the event has happened, or the commit that carried the stamp was discarded: by a
 * GRAPHICS_RELEASE, or with a refused set. The commit state is read before FRAME_COMMIT, so a
 * start between the two reads is seen as a start. */
static Cons32DeviceStatus poll(uint32_t stamp, uint32_t event)
{
    uint32_t commit = CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS);

    if (!gfx2_started(stamp)) {
        bool live = commit == CONS32_GFX2_COMMIT_VALIDATING || commit == CONS32_GFX2_COMMIT_PENDING;
        return live ? CONS32_DEVICE_PENDING : CONS32_DEVICE_CONFLICT;
    }
    if (event == CONS32_GFX_FRAME_STARTED || gfx2_published(stamp)) {
        return CONS32_DEVICE_OK;
    }
    return CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx2_wait(uint32_t stamp, uint32_t event, uint32_t timeout_ms)
{
    if (!GFX2_REACHED(gfx2_state.issued, stamp) || !GFX2_REACHED(stamp, gfx2_state.base)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t deadline = *CONS32_VIDEO_FRAME + gfx_timeout_frames(timeout_ms);
    for (;;) {
        /* A commit made without sleeping still needs its PENDING span before a frame starts. */
        Cons32DeviceStatus status = gfx2_commit_settle();
        if (status == CONS32_DEVICE_OK || status == CONS32_DEVICE_PENDING) {
            status = poll(stamp, event);
        }
        if (status != CONS32_DEVICE_PENDING || timeout_ms == 0 || __builtin_rdctx(7) == 0) {
            return status;
        }
        if (timeout_ms != 0xffffffffu && GFX2_REACHED(*CONS32_VIDEO_FRAME, deadline)) {
            return status;
        }
        gfx_wait(gfx2_state.settling ? CONS32_GFX_WAIT_NONE : CONS32_GFX_WAIT_FRAME);
    }
}

/* Waits for the frame state IDLE. With STOP set the device then holds no lock.
 *
 * Precondition: STOP is set and no commit can start a frame, as after a GRAPHICS_RELEASE or once
 * the session's last fence is published. The state is sampled once per WaitFrame, so with STOP
 * clear a frame may start and complete between two samples, and an IDLE reading would not mean
 * that the device stays idle. The open's step makes the same test after its own release
 * (v2_session.c); a caller elsewhere must set STOP first, as gfx_list_stop will. */
Cons32DeviceStatus gfx2_idle(void)
{
    while (CONS32_GFX2_FRAME_STATE(*CONS32_GFX2_STATUS) != CONS32_GFX2_FRAME_IDLE) {
        if (__builtin_rdctx(7) == 0) {
            return CONS32_DEVICE_BUSY;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
    return CONS32_DEVICE_OK;
}

/* Records the last fences started and published. One frame runs at a time, so only the two
 * newest stamps can still be waiting, and it is called before a third is issued. */
void gfx2_fences_note(void)
{
    uint32_t stamps[2] = {gfx2_state.prior, gfx2_state.issued};

    for (uint32_t i = 0; i < 2u; i++) {
        if (gfx2_started(stamps[i])) {
            gfx2_state.started = stamps[i];
        }
        if (gfx2_published(stamps[i])) {
            gfx2_state.published = stamps[i];
        }
    }
}

void gfx2_frame_status(Cons32GfxFrame *out)
{
    uint32_t status = *CONS32_GFX2_STATUS;

    gfx2_fences_note();
    memset(out, 0, sizeof(*out));
    out->state = CONS32_GFX2_FRAME_STATE(status);
    out->issued = gfx2_state.issued;
    out->started = gfx2_state.started;
    out->published = gfx2_state.published;
    out->cost = *CONS32_GFX2_FRAME_COST;
    out->remaining = *CONS32_GFX2_FRAME_REMAINING;
    out->deferred = (status & CONS32_GFX2_DEFERRED) != 0 ? 1u : 0u;
    out->sprites_drawn = gfx2_state.sprites_drawn;
    out->sprites_dropped = gfx2_state.sprites_dropped;
    out->samples = gfx2_state.samples;
    out->streamed = gfx2_state.streamed;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
