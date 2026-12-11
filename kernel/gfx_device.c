/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx_device.h"

#include "seq_internal.h"

#define SYSTEM_FEATURES 0xF005E018u

bool gfx_device_v2;

/* Peripherals v14 §Device selection: SYSTEM_FEATURES bit 3, read behind the bit-8 probe as LIBGFX
 * reads it. A machine without the CPU control aperture predates the register and is a V1 machine,
 * and the selection is fixed for the life of the machine. */
void gfx_device_init(void)
{
    uint32_t features = 0;

#if __CONS32_PROFILE__
    if (seq_available()) {
        __builtin_mmio_read32((const volatile uint32_t *)SYSTEM_FEATURES, &features);
    }
#endif
    gfx_device_v2 = (features & CONS32_FEATURE_GRAPHICS_V2) != 0;
}

void gfx_device_release(void)
{
    if (gfx_device_v2) {
        gfx_v2_release();
    } else {
        gfx_v1_release();
    }
}

void gfx_device_start(void)
{
    if (!gfx_device_v2) {
        gfx_v1_start();
    }
}

bool gfx_device_quiet(void)
{
    return gfx_device_v2 ? gfx_v2_quiet() : gfx_v1_quiet();
}

bool gfx_device_settle(void)
{
    return gfx_device_v2 ? gfx_v2_settle() : gfx_v1_settle();
}

void gfx_device_zero_set(void)
{
    if (gfx_device_v2) {
        gfx_v2_zero_set();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
