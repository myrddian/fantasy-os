/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Raster regions (peripherals v11). The words take effect at the next vertical blank, and the
 * display Copper can move them per row through CONS32_COPPER_REGION(i, j). */

#define REGION_FIELD_MAX 0xffffu

static bool region_valid(const Cons32GfxRegion *r)
{
    return r->x <= REGION_FIELD_MAX && r->y <= REGION_FIELD_MAX && r->w <= REGION_FIELD_MAX &&
           r->h <= REGION_FIELD_MAX && r->source_x <= REGION_FIELD_MAX &&
           r->source_y <= REGION_FIELD_MAX && r->scroll_x <= REGION_FIELD_MAX &&
           r->scroll_y <= REGION_FIELD_MAX;
}

static void region_write(uint32_t index, uint32_t origin, uint32_t size, uint32_t source,
                         uint32_t scroll)
{
    *CONS32_REGION(index, 0) = origin;
    *CONS32_REGION(index, 1) = size;
    *CONS32_REGION(index, 2) = source;
    *CONS32_REGION(index, 3) = scroll;
}

/* The reset table: region 0 the 1024 × 768 identity and regions 1-15 disabled. */
void gfx_regions_reset(void)
{
    region_write(0, 0, CONS32_PACK_XY(1024, 768), 0, 0);
    for (uint32_t index = 1; index < CONS32_REGION_COUNT; ++index) {
        region_write(index, 0, 0, 0, 0);
    }
}

Cons32DeviceStatus gfx_region_set(uint32_t index, const Cons32GfxRegion *r)
{
    if (index >= CONS32_REGION_COUNT || !gfx_word_buffer(r, sizeof(*r)) || !region_valid(r)) {
        return CONS32_DEVICE_INVALID;
    }
    /* The table is no Blitter operand, so the call also works while an operation is admitted. */
    if (gfx_access() != CONS32_DEVICE_OK || !gfx_state.opened || gfx_state.job.kind == GFX_CLOSE) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane || gfx_state.scene) {
        return CONS32_GFX_REFUSED;
    }
    if (GFX_PREPARED_BANK_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    uint32_t enabled = gfx_irq_save();
    region_write(index, CONS32_PACK_XY(r->x, r->y), CONS32_PACK_XY(r->w, r->h),
                 CONS32_PACK_XY(r->source_x, r->source_y), CONS32_PACK_XY(r->scroll_x, r->scroll_y));
    gfx_irq_restore(enabled);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
