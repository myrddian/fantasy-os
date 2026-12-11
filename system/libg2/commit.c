/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The commit span of the frame builder (spec/abi/libgfx-v3-frames.md#committing-a-frame) in the
 * library's guarded spans (spec/abi/libg2-v1.md#guarded-spans). The shared gfx2_commit is
 * linked and never called: its spans make no ownership test. */

/* The PENDING span, finished before the commit returns. A failed guard writes nothing: the
 * kernel's release at the handover has already discarded the commit, so `settling` is cleared
 * and the shared code's own settle can never write GFX_CONTROL for the library. */
static Cons32DeviceStatus settle(bool sleeps)
{
    for (;;) {
        Cons32DeviceStatus status;
        uint32_t enabled = g2_guard_begin(&status);
        if (status == CONS32_DEVICE_OK) {
            status = gfx2_commit_settle();
        } else {
            gfx2_state.settling = false;
        }
        g2_guard_end(enabled);
        if (status != CONS32_DEVICE_PENDING) {
            return status;
        }
        if (sleeps) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
    }
}

/* With interrupts off the copy window of this commit is polled to its end, as the shared span
 * does: it is bounded by BANK_COPY_EDGES. Another commit's open window is BUSY instead. A commit
 * the device refuses is IO: its stamp never starts, so the last stamp issued is again the one
 * before it, which has started, and the next commit does not wait on it. */
Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    Cons32DeviceStatus status;

    for (;;) {
        uint32_t enabled = g2_guard_begin(&status);
        if (status == CONS32_DEVICE_OK) {
            status = gfx2_commit_start(part, flip, stamp);
        }
        g2_guard_end(enabled);
        if (status != CONS32_DEVICE_BUSY || !sleeps) {
            break;
        }
        gfx_wait(CONS32_GFX_WAIT_NONE);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = settle(sleeps);
    /* After a refusal no set carries *stamp: the COMMIT discarded any earlier pending set
     * (mmio-v14.md, COMMIT step 2) and the refused one was discarded too. So the last stamp that
     * can still start is `prior`, the stamp issued before *stamp, in both of
     * gfx2_commit_start's cases: a new stamp (`prior` the old `issued`), or a stamp reused from
     * a gate still armed, whose pending set this COMMIT replaced (`prior` the stamp before it,
     * which had started when *stamp was issued). frames.c's refused_reused tests the second. */
    if (status == CONS32_DEVICE_IO && gfx2_state.issued == *stamp && gfx2_state.prior != *stamp) {
        gfx2_state.issued = gfx2_state.prior;
    }
    return status;
}

/* The working set's layout with the frame descriptor naming the session's raster pair and the
 * scene pair, both valid and neither flipped, and slots 1 and 2 the raster's back and front
 * surfaces. The owner part's surface slots of an earlier session are withdrawn. gfx2_set_init
 * leaves the owner part's words unknown to the shadow. */
void g2_bind_frame(void)
{
    bool high = g2_state.mode == CONS32_G2_1024;
    uint32_t width = high ? 1024u : 640u;
    uint32_t height = high ? 768u : 480u;
    uint32_t surface[CONS32_GFX2_SLOT_WORDS] = {
        0, width | height << 16, width,
        GFX2_SURFACE_WORD3(GFX2_FORMAT_8BPP, GFX2_ROLE_RASTER_BACK)};

    gfx2_set_init();
    g2_shadow_invalidate();
    if (!high) {
        CONS32_GFX2_SLOT(GFX2_SLOT_FRAME)[0] = GFX2_RASTER_640_0;
        CONS32_GFX2_SLOT(GFX2_SLOT_FRAME)[1] = GFX2_RASTER_640_1;
    }
    for (uint32_t slot = GFX2_SLOT_OWNER_SURFACES; slot < GFX2_SLOT_SCENE_SURFACES; slot++) {
        CONS32_GFX2_SLOT(slot)[3] = 0;
    }
    gfx2_slot_write(GFX2_SLOT_RASTER, surface);
    surface[3] = GFX2_SURFACE_WORD3(GFX2_FORMAT_8BPP, GFX2_ROLE_RASTER_FRONT);
    gfx2_slot_write(GFX2_SLOT_RASTER_FRONT, surface);
}

/* A frame is published at most a few blanks after its start. The wait ends early when the
 * session loses the device, and a commit that a release discarded is never published: after
 * G2_SETTLE_FRAMES blanks that is a conflict. */
Cons32DeviceStatus g2_wait_published(uint32_t stamp)
{
    for (uint32_t blanks = 0; blanks < G2_SETTLE_FRAMES; blanks++) {
        Cons32DeviceStatus status = g2_access();
        if (status != CONS32_DEVICE_OK || gfx2_published(stamp)) {
            return status;
        }
        if (__builtin_rdctx(7) == 0) {
            return CONS32_DEVICE_BUSY;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
    return CONS32_DEVICE_CONFLICT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
