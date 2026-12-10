/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* Committing a frame (spec/abi/libgfx-v3-frames.md#committing-a-frame). Every commit sets STOP
 * before COMMIT and only an observed PENDING clears it, so with ONCE no list runs twice. */

/* Whose a part is: the scene part is the scene holder's, and the owner part never a lessee's. */
static Cons32DeviceStatus part_owned(uint32_t part)
{
    if (part == GFX2_PART_SCENE) {
        return gfx_scene_owned();
    }
    return gfx_state.scene ? CONS32_GFX_REFUSED : CONS32_DEVICE_OK;
}

/* Step 2: a part whose frame has started is disarmed, the other session's as well as the
 * caller's, before a commit could carry it a second time. */
static void disarm_started(void)
{
    uint32_t latched = *CONS32_GFX2_FRAME_COMMIT;

    for (uint32_t part = GFX2_PART_OWNER; part <= GFX2_PART_SCENE; part++) {
        uint32_t stamp;
        if (gfx2_gate_armed(part, &stamp) && GFX2_REACHED(latched, stamp)) {
            gfx2_gate_disarm(part);
        }
    }
}

/* Step 3. A part still armed by a commit that has not started keeps its stamp, and its flip. */
static uint32_t arm(uint32_t part, uint32_t flip)
{
    uint32_t stamp;

    if (!gfx2_gate_armed(part, &stamp)) {
        stamp = *CONS32_GFX2_COMMIT_SEQ + 1u;
        gfx2_gate_arm(part, stamp);
    }
    if (flip) {
        gfx2_gate_flip(part);
    }
    return stamp;
}

Cons32DeviceStatus gfx2_commit_start(uint32_t part, uint32_t flip, uint32_t *stamp)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = part_owned(part);

    if (status == CONS32_DEVICE_OK &&
        CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) == CONS32_GFX2_COMMIT_VALIDATING) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        disarm_started();
        *stamp = arm(part, flip);
        *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
        *CONS32_GFX2_COMMIT = 1;

        gfx2_state.commit_seq = *CONS32_GFX2_COMMIT_SEQ;
        gfx2_state.part = part;
        gfx2_state.settling = true;
        if (*stamp != gfx2_state.issued && GFX2_REACHED(*stamp, gfx2_state.issued)) {
            gfx2_fences_note();
            gfx2_state.prior = gfx2_state.issued;
            gfx2_state.issued = *stamp;
        }
    }
    gfx_irq_restore(enabled);
    return status;
}

/* The second span. A refusal is the caller's only while COMMIT_SEQ is still its own commit's: a
 * later commit by the other session carried this part too, and its result is that session's. */
Cons32DeviceStatus gfx2_commit_settle(void)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (!gfx2_state.settling) {
        return status;
    }
    uint32_t enabled = gfx_irq_save();
    uint32_t state = CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS);
    if (state == CONS32_GFX2_COMMIT_VALIDATING) {
        status = CONS32_DEVICE_PENDING;
    } else {
        if (state == CONS32_GFX2_COMMIT_PENDING) {
            *CONS32_GFX2_CONTROL = CONS32_GFX2_ONCE;
        } else if (state == CONS32_GFX2_COMMIT_REFUSED &&
                   *CONS32_GFX2_COMMIT_SEQ == gfx2_state.commit_seq) {
            gfx2_gate_disarm(gfx2_state.part);
            status = CONS32_DEVICE_IO;
        }
        gfx2_state.settling = false;
    }
    gfx_irq_restore(enabled);
    return status;
}

/* With interrupts off the caller cannot sleep: an open window is BUSY before the commit, and
 * after it the window, 5,120 edges, is polled to its end. */
Cons32DeviceStatus gfx2_commit(uint32_t part, uint32_t flip, uint32_t *stamp)
{
    bool sleeps = __builtin_rdctx(7) != 0;
    Cons32DeviceStatus status = gfx2_commit_start(part, flip, stamp);

    while (status == CONS32_DEVICE_BUSY && sleeps) {
        gfx_wait(CONS32_GFX_WAIT_NONE);
        status = gfx2_commit_start(part, flip, stamp);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = gfx2_commit_settle();
    while (status == CONS32_DEVICE_PENDING) {
        if (sleeps) {
            gfx_wait(CONS32_GFX_WAIT_NONE);
        }
        status = gfx2_commit_settle();
    }
    return status;
}

/* gfx_flush until the batch exists (v2_batch.c): the owner part is committed as it stands when
 * the raster is presented, and otherwise nothing is recorded, so nothing starts. One frame at a
 * time: the earlier flush has started before the next is committed. */
Cons32DeviceStatus gfx2_flush(uint32_t flags, uint32_t *fence)
{
    uint32_t stamp = gfx2_state.issued;

    if ((flags & CONS32_GFX_FLIP) != 0) {
        if (!gfx2_started(stamp)) {
            if (__builtin_rdctx(7) == 0) {
                return CONS32_DEVICE_BUSY;
            }
            Cons32DeviceStatus waited = gfx2_wait(stamp, CONS32_GFX_FRAME_STARTED, 0xffffffffu);
            if (waited != CONS32_DEVICE_OK && waited != CONS32_DEVICE_CONFLICT) {
                return waited;
            }
        }
        Cons32DeviceStatus status = gfx2_commit(GFX2_PART_OWNER, 1, &stamp);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    if (fence) {
        *fence = stamp;
    }
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
