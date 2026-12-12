/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The kernel enables interrupt source 8 at boot exactly when the machine has the sequencer and its
 * CPU control aperture, which holds SYSTEM_FEATURES, and never clears it. */
#define GFX_SEQ_IRQ (1u << 8)

/* The driver for the graphics device the machine carries (spec/abi/libgfx-v3.md#the-driver-layer):
 * V2 when SYSTEM_FEATURES bit 3 is set. A machine without the aperture predates the register and
 * is a V1 machine, so the register is not read there. */
uint32_t gfx_driver_detect(void)
{
    if ((*CONS32_IRQ_ENABLE & GFX_SEQ_IRQ) == 0) {
        return CONS32_GFX_DRIVER_V1;
    }
    if ((*CONS32_SYSTEM_FEATURES & CONS32_FEATURE_GRAPHICS_V2) != 0) {
        return CONS32_GFX_DRIVER_V2;
    }
    return CONS32_GFX_DRIVER_V1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
