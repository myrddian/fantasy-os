/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* g2_submit (spec/abi/libg2-v1.md#frames-fences-and-waits): the epoch test, the list measured and
 * checked, the slot, the owner part written whole and the commit span. A list that does not fit
 * one pass is NO_SPACE until passes exist (plan Task 7B); every bank word of the part is written
 * by every submit until the shadow exists. Nothing is committed unless the call returns OK. */

#define FLAGS (CONS32_G2_FLIP | CONS32_G2_WAIT | CONS32_G2_NOWAIT | CONS32_G2_REBUILD)

/* What the call may not do before it waits: a bad argument is INVALID, raw mode and a scene
 * lease are BUSY (design ruling V14; the raw gate is tested before the slot wait). */
static Cons32DeviceStatus admitted(const Cons32G2List *list, uint32_t flags, uint32_t *fence,
                                   G2Fit *fit)
{
    Cons32DeviceStatus status = g2_access();

    if (status == CONS32_DEVICE_OK && ((flags & ~FLAGS) != 0 || !g2_word_buffer(fence, 4u))) {
        status = CONS32_DEVICE_INVALID;
    }
    if (status == CONS32_DEVICE_OK && (g2_state.raw || SceneLessee() != 0)) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_list_fit(list, fit);
    }
    return status;
}

static Cons32DeviceStatus submit(const Cons32G2List *list, uint32_t flags, uint32_t *fence)
{
    G2Fit fit;
    uint32_t stamp = 0;
    Cons32DeviceStatus status = admitted(list, flags, fence, &fit);

    g2_state.task_known = status == CONS32_DEVICE_OK;
    if (status == CONS32_DEVICE_OK) {
        status = g2_slot_wait((flags & CONS32_G2_NOWAIT) == 0);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    g2_part_open();
    status = g2_list_emit(list, &fit);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = g2_part_commit((flags & CONS32_G2_FLIP) != 0 ? 1u : 0u, &stamp);
    if (status == CONS32_DEVICE_OK) {
        g2_state.submit.commands = fit.commands;
        *fence = stamp;
    }
    return status;
}

Cons32DeviceStatus g2_submit(Cons32G2List *list, uint32_t flags, uint32_t *fence)
{
    memset(&g2_state.submit, 0, sizeof(g2_state.submit));
    g2_state.submitting = true;
    Cons32DeviceStatus status = submit(list, flags, fence);
    g2_state.submitting = false;
    g2_state.task_known = false;
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
