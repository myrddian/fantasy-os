/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Guarded spans (spec/abi/libg2-v1.md#guarded-spans, design ruling V16). A lender keeps running
 * while its screen is lent, so every device write of the library is made with interrupts off
 * after a test that the session still holds the device. No borrow can land inside the span. */

/* Whether the screen is the session's. With the kernel's GraphicsOwned that is its answer.
 * Without it (plan ruling N6) the display is lost as the frame builder's ruling F11 has it: a
 * GRAPHICS_RELEASE clears ONCE, or another owner changed RASTER or MODE. ONCE is clear until the
 * open's bind frame is committed, so the open counts on its own claim until then. A raw list
 * that runs freely has ONCE clear too; then the release's STOP is the mark. */
static bool owned_now(void)
{
    if (g2_state.graphics_owned != NULL) {
        return g2_state.graphics_owned() == 1;
    }
    if (g2_state.opening) {
        return true;
    }
    uint32_t control = *CONS32_GFX2_CONTROL;
    bool marked = g2_state.free_running ? (control & CONS32_GFX2_STOP) == 0
                                        : (control & CONS32_GFX2_ONCE) != 0;
    return marked && *CONS32_VIDEO_RASTER == g2_state.raster &&
           *CONS32_MODE == g2_state.display_mode;
}

uint32_t g2_epoch_now(void)
{
    return g2_state.graphics_epoch != NULL ? g2_state.graphics_epoch() : 0u;
}

/* A call's task cannot change during the call, so g2_submit tests it once (`task_known`). */
Cons32DeviceStatus g2_owned(void)
{
    if (!g2_state.open || (!g2_state.task_known && g2_state.owner != TaskId())) {
        return CONS32_DEVICE_INVALID;
    }
    return owned_now() ? CONS32_DEVICE_OK : CONS32_DEVICE_CONFLICT;
}

Cons32DeviceStatus g2_access(void)
{
    Cons32DeviceStatus status = g2_owned();

    if (status == CONS32_DEVICE_OK && g2_epoch_now() != g2_state.epoch) {
        status = CONS32_DEVICE_LOST;
    }
    return status;
}

uint32_t g2_guard_begin(Cons32DeviceStatus *status)
{
    uint32_t enabled = gfx_irq_save();

    *status = g2_access();
    if (g2_state.probe != NULL) {
        *status = g2_state.probe(*status);
    }
    return enabled;
}

/* The close's span tests ownership alone: the session ends whatever the epoch. */
uint32_t g2_guard_owned(Cons32DeviceStatus *status)
{
    uint32_t enabled = gfx_irq_save();

    *status = g2_owned();
    return enabled;
}

void g2_guard_end(uint32_t enabled)
{
    gfx_irq_restore(enabled);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
