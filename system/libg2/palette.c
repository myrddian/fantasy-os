/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The raster palette and the scene palette (spec/abi/libg2-v1.md#palette-and-display), 256
 * entries of 24-bit RGB each, written and read in runs of 16 entries. */

#define PALETTE_ENTRIES 256u
#define RGB_LIMIT 0xFFFFFFu

static volatile uint32_t *palette_at(uint32_t which, uint32_t first)
{
    return (which == CONS32_G2_PALETTE_SCENE ? CONS32_SCENE_PALETTE : CONS32_PALETTE) + first;
}

static bool range_valid(uint32_t which, uint32_t first, const uint32_t *rgb, uint32_t count)
{
    return which <= CONS32_G2_PALETTE_SCENE && first < PALETTE_ENTRIES &&
           count <= PALETTE_ENTRIES - first && (count == 0 || g2_word_buffer(rgb, count * 4u));
}

Cons32DeviceStatus g2_palette_set(uint32_t which, uint32_t first, const uint32_t *rgb,
                                  uint32_t count)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!range_valid(which, first, rgb, count)) {
        return CONS32_DEVICE_INVALID;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (rgb[i] > RGB_LIMIT) {
            return CONS32_DEVICE_INVALID;
        }
    }
    return g2_copy_words(palette_at(which, first), rgb, count);
}

Cons32DeviceStatus g2_palette_get(uint32_t which, uint32_t first, uint32_t *rgb, uint32_t count)
{
    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!range_valid(which, first, rgb, count)) {
        return CONS32_DEVICE_INVALID;
    }
    return g2_copy_words(rgb, palette_at(which, first), count);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
