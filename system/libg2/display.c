/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The presentation registers and the raster region table (spec/abi/libg2-v1.md#palette-and-
 * display), each written in one guarded span. The library keeps the presentation words it
 * wrote last for g2_restore (design ruling V11). */

#define PRESENT_CONTROL_LIMIT 3u
#define KEY_LIMIT 255u
#define REGION_FIELD_LIMIT 0xFFFFu

static void region_write(uint32_t index, uint32_t origin, uint32_t size, uint32_t source,
                         uint32_t scroll)
{
    *CONS32_REGION(index, 0) = origin;
    *CONS32_REGION(index, 1) = size;
    *CONS32_REGION(index, 2) = source;
    *CONS32_REGION(index, 3) = scroll;
}

/* Region 0 covers the 1024 x 768 screen and the others are off, as LIBGFX v1's open and close
 * leave the table. One call writes the 16 words of regions 4 x group to 4 x group + 3. */
void g2_regions_reset(uint32_t group)
{
    for (uint32_t index = 4u * group; index < 4u * group + 4u; index++) {
        region_write(index, 0, index == 0 ? CONS32_PACK_XY(1024, 768) : 0, 0, 0);
    }
}

Cons32DeviceStatus g2_present(const Cons32G2Present *p)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!g2_word_buffer(p, sizeof(*p))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32G2Present value = *p;
    if (value.control > PRESENT_CONTROL_LIMIT || value.key > KEY_LIMIT) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        *CONS32_PRESENT_ORIGIN = value.origin;
        *CONS32_PRESENT_CLIP_ORIGIN = value.clip_origin;
        *CONS32_PRESENT_CLIP_SIZE = value.clip_size;
        *CONS32_PRESENT_KEY = value.key;
        *CONS32_PRESENT_CONTROL = value.control;
        g2_state.present[0] = value.control;
        g2_state.present[1] = value.origin;
        g2_state.present[2] = value.clip_origin;
        g2_state.present[3] = value.clip_size;
        g2_state.present[4] = value.key;
    }
    g2_guard_end(enabled);
    return status;
}

static bool region_valid(const Cons32G2Region *r)
{
    return r->x <= REGION_FIELD_LIMIT && r->y <= REGION_FIELD_LIMIT && r->w <= REGION_FIELD_LIMIT &&
           r->h <= REGION_FIELD_LIMIT && r->source_x <= REGION_FIELD_LIMIT &&
           r->source_y <= REGION_FIELD_LIMIT && r->scroll_x <= REGION_FIELD_LIMIT &&
           r->scroll_y <= REGION_FIELD_LIMIT;
}

Cons32DeviceStatus g2_region_set(uint32_t index, const Cons32G2Region *r)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (index >= CONS32_REGION_COUNT || !g2_word_buffer(r, sizeof(*r)) || !region_valid(r)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        region_write(index, CONS32_PACK_XY(r->x, r->y), CONS32_PACK_XY(r->w, r->h),
                     CONS32_PACK_XY(r->source_x, r->source_y),
                     CONS32_PACK_XY(r->scroll_x, r->scroll_y));
    }
    g2_guard_end(enabled);
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
