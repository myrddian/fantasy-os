/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#if __CONS32_PROFILE__
Cons32DeviceStatus gfx_write_word(volatile uint32_t *target, uint32_t value)
{
    return __builtin_mmio_write32(target, value) == 0
        ? CONS32_DEVICE_OK : CONS32_DEVICE_REFUSED;
}

Cons32DeviceStatus gfx_read_word(const volatile uint32_t *source, uint32_t *out)
{
    uint32_t word;
    if (__builtin_mmio_read32(source, &word) != 0) {
        return CONS32_DEVICE_REFUSED;
    }
    *out = word;
    return CONS32_DEVICE_OK;
}

/* The caller guards routing and the complete source extent before each short batch.
 * RAM data-stack homes must be staged separately from the native instruction's operands. */
Cons32DeviceStatus gfx_copy_bytes(volatile uint8_t *target, const uint8_t *source, uint32_t length)
{
    uint32_t base = __builtin_rdctx(3);
    uint32_t limit = __builtin_rdctx(2);
    uint32_t address = (uint32_t)source;
    uint32_t staging[GFX_BATCH];
    uint32_t remaining;

    if (address < base && (address >= limit || length > limit - address)) {
        for (uint32_t i = 0; i < length; i++) {
            ((uint8_t *)staging)[i] = source[i];
        }
        source = (const uint8_t *)staging;
    }
    if ((((uint32_t)target | (uint32_t)source | length) & 3u) == 0) {
        remaining = __builtin_movew((volatile uint32_t *)target, (const uint32_t *)source,
                                   length / 4u);
    } else {
        remaining = __builtin_moveb(target, source, length);
    }
    return remaining == 0 ? CONS32_DEVICE_OK : CONS32_DEVICE_REFUSED;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
