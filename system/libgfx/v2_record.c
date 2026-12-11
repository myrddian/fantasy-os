/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Recording one transfer in the batch (v2_batch.c): the reservation, the surface slots of its
 * operands and the append, with a flush where the batch has no room or no slot left. */

Cons32DeviceStatus gfx2_record(const Gfx2Transfer *transfer)
{
    Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(transfer), true);

    if (status == CONS32_DEVICE_OK) {
        gfx2_append(transfer);
    }
    return status;
}

/* The slot of an operand: the one the transfer already carries when it has no surface of its
 * own. */
static uint32_t operand_slot(const GfxSurface *surface, uint32_t format, uint32_t given)
{
    return surface == NULL ? given : gfx2_surface(surface, format);
}

/* A batch with no surface slot left for the operands is flushed, and the new one has them. */
Cons32DeviceStatus gfx2_record_on(Gfx2Transfer *t, const GfxSurface *source,
                                  const GfxSurface *destination, bool sleeps)
{
    uint32_t format = t->op == GFX2_OP_EXPAND ? GFX2_FORMAT_1BPP : GFX2_FORMAT_8BPP;
    Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(t), sleeps);

    for (uint32_t attempt = 0; status == CONS32_DEVICE_OK; attempt++) {
        uint32_t from = operand_slot(source, format, t->source);
        uint32_t to = operand_slot(destination, GFX2_FORMAT_8BPP, t->destination);
        if ((source == NULL || from != 0) && to != 0) {
            t->source = from;
            t->destination = to;
            gfx2_append(t);
            return CONS32_DEVICE_OK;
        }
        if (attempt != 0) {
            return CONS32_DEVICE_IO;
        }
        status = gfx2_flush_full(sleeps);
        if (status == CONS32_DEVICE_OK) {
            status = gfx2_reserve(1, gfx2_charge(t), sleeps);
        }
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
