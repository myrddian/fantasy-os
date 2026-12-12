/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The host seam (design ruling V10). The shared objects v2_set.o, v2_commit.o, v2_fence.o,
 * v2_upload.o, v2_cost.o and v2_flight.o take these names and gfx_state from the rest of LIBGFX,
 * which LIBG2 does not link. Each is defined here as an owner with no scene needs it. The linker
 * keeps every one of them local to build/libg2.o. */

#define FRAMES_PER_SECOND 60u

/* Read only for gfx_state.scene, which stays false: the library is never a scene lessee
 * (design ruling V14). */
GfxState gfx_state;

/* Interrupts off, nesting: the library's guarded spans hold across the shared code's own. */
uint32_t gfx_irq_save(void)
{
    uint32_t enabled = __builtin_rdctx(7);
    __builtin_di();
    return enabled;
}

void gfx_irq_restore(uint32_t enabled)
{
    if (enabled != 0) {
        __builtin_ei();
    }
}

/* How the library waits (design ruling V15). A copy window or a busy upload window is a yield,
 * never a vertical blank, so a span with STOP set never sleeps past the blank. A frame wait is a
 * vertical blank, so the loops that count blanks and the finite timeouts keep their bounds. */
void gfx_wait(uint32_t wait)
{
    if (wait == CONS32_GFX_WAIT_FRAME) {
        WaitFrame();
        return;
    }
    TaskYield();
}

/* g2_frame_wait's wait for a publication without a timeout. It reads FRAME_PUBLISHED first and then the frame
 * state: with a frame in flight it sleeps in GraphicsWait until a publication or an epoch change,
 * so a long frame wakes its waiter once, else a vertical blank (kernel v9 §GraphicsWait, the
 * caller's order). */
void g2_wait_publication(void)
{
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    uint32_t state = CONS32_GFX2_FRAME_STATE(*CONS32_GFX2_STATUS);

    if (state == CONS32_GFX2_FRAME_RUNNING || state == CONS32_GFX2_FRAME_COMPLETE) {
        g2_state.graphics_wait(published);
    } else {
        WaitFrame();
    }
}

/* A timeout in milliseconds as vertical blanks, rounded up. */
uint32_t gfx_timeout_frames(uint32_t timeout_ms)
{
    uint32_t seconds = timeout_ms / 1000u;
    uint32_t rest = timeout_ms % 1000u;

    return seconds * FRAMES_PER_SECOND + (rest * FRAMES_PER_SECOND + 999u) / 1000u;
}

/* The scene part is never the library's: it is free only while no task leases the scene. */
Cons32DeviceStatus gfx_scene_owned(void)
{
    return SceneLessee() == 0 ? CONS32_DEVICE_OK : CONS32_GFX_REFUSED;
}

/* The transfers of a row of `bytes` bytes at any byte offset: ceil((1 + W) / 2). */
uint32_t gfx_row_transfers(uint32_t bytes)
{
    return (bytes + 2u) / 2u;
}

/* Owned and the same epoch. Only lock_wait in v2_upload.o asks it, which the library never
 * reaches because it sends chunks without sleeping; it is defined to close the link and so that
 * a path missed elsewhere fails safe. */
bool gfx2_route_current(void)
{
    return g2_access() == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
