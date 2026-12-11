/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#if !__CONS32_PROFILE__
/* Copy at most GFX_BATCH words between guards. An unaligned tile source still has
 * a valid byte representation, while map sources must hold complete halfwords. */
static void copy_scene_bytes(volatile uint8_t *target, const uint8_t *source, uint32_t length)
{
    if (((uint32_t)source & 3u) == 0 && ((uint32_t)target & 3u) == 0 && (length & 3u) == 0) {
        volatile uint32_t *words = (volatile uint32_t *)target;
        const uint32_t *input = (const uint32_t *)source;
        for (uint32_t n = 0; n < length / 4u; n++) {
            words[n] = input[n];
        }
        return;
    }
    for (uint32_t n = 0; n < length; n++) {
        target[n] = source[n];
    }
}

#endif

static Cons32DeviceStatus scene_upload(volatile uint8_t *target, const uint8_t *source,
                                       uint32_t length)
{
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2()) {
        return gfx2_store_upload((uint32_t)target, source, length);
    }
    uint32_t batch = (((uint32_t)target | (uint32_t)source) & 3u) ? GFX_BATCH : 4u * GFX_BATCH;
    for (uint32_t n = 0; n < length;) {
        uint32_t count = length - n;
        if (count > batch) {
            count = batch;
        } else if (batch > GFX_BATCH && count > GFX_BATCH && (count & 3u)) {
            count &= ~3u;
        }
        uint32_t enabled = gfx_irq_save();
        status = gfx_scene_guard();
        if (status == CONS32_DEVICE_OK) {
#if __CONS32_PROFILE__
            status = gfx_copy_bytes(target + n, source + n, count);
#else
            copy_scene_bytes(target + n, source + n, count);
#endif
        }
        gfx_irq_restore(enabled);
        if (status != CONS32_DEVICE_OK) {
            break;
        }
        n += count;
    }
    return status;
}

Cons32DeviceStatus gfx_tile_upload(uint32_t first, const uint8_t *bytes, uint32_t length)
{
    if (first > GFX_TILE_COUNT || length > (GFX_TILE_COUNT - first) * GFX_TILE_BYTES ||
        (length & (GFX_TILE_BYTES - 1u)) ||
        !gfx_input_pointer(bytes, length)) {
        return CONS32_DEVICE_INVALID;
    }
    if (GFX_PREPARED_TILES_BUSY && gfx_access() == CONS32_DEVICE_OK) {
        return CONS32_DEVICE_BUSY;
    }
    return scene_upload(CONS32_TILE_RAM + GFX_TILE_BYTES * first, bytes, length);
}

Cons32DeviceStatus gfx_map_upload(uint32_t layer, uint32_t first,
                                  const uint16_t *entries, uint32_t length)
{
    if (layer > 1u || first > 16384u || length > (16384u - first) * 2u || (length & 1u) ||
        ((uint32_t)entries & 1u) || !gfx_input_pointer((const uint8_t *)entries, length)) {
        return CONS32_DEVICE_INVALID;
    }
    return scene_upload((volatile uint8_t *)(CONS32_MAP(layer) + first),
                        (const uint8_t *)entries, length);
}

Cons32DeviceStatus gfx_scene_palette_set(uint32_t index, uint32_t rgb)
{
    if (index > 255u || rgb > 0xffffffu) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_PREPARED_BANK_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    uint32_t enabled = gfx_irq_save();
    status = gfx_scene_guard();
    if (status == CONS32_DEVICE_OK) {
#if __CONS32_PROFILE__
        status = gfx_write_word(&CONS32_SCENE_PALETTE[index], rgb);
#else
        CONS32_SCENE_PALETTE[index] = rgb;
#endif
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_scene_palette_get(uint32_t index, uint32_t *rgb)
{
    if (index > 255u || !gfx_word_pointer(rgb)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_scene_idle();
    if (status == CONS32_DEVICE_OK) {
#if __CONS32_PROFILE__
        status = gfx_read_word(&CONS32_SCENE_PALETTE[index], rgb);
#else
        *rgb = CONS32_SCENE_PALETTE[index];
#endif
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
