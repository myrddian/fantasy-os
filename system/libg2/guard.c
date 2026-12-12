/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Guarded spans (spec/abi/libg2-v1.md#guarded-spans, design ruling V16). A lender keeps running
 * while its screen is lent, so every device write of the library is made with interrupts off
 * after a test that the session still holds the device. No borrow can land inside the span. */

/* Whether the screen is the session's: the kernel's GraphicsOwned (kernel ABI v9), which the
 * open requires, so plan ruling N6's interim test of ONCE, RASTER and MODE is gone. */
static bool owned_now(void)
{
    return g2_state.graphics_owned() == 1;
}

uint32_t g2_epoch_now(void)
{
    return g2_state.graphics_epoch();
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
    if (g2_state.probe_before != NULL) {
        g2_state.probe_before();
    }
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
