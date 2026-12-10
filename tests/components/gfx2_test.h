/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TEST_H
#define CONS32_GFX2_TEST_H

#include "cons32_devices.h"

#include <assert.h>
#include <stdlib.h>

#define GFX2_MIN_INPUT UINT32_C(65536)
#define GFX2_MIN_MAP UINT32_C(16384)
#define GFX2_MIN_OUTPUT UINT32_C(32768)
#define GFX2_MIN_VRAM UINT32_C(16777216)
#define GFX2_MIN_BYTES UINT32_C(53095296)

/* A reset V2 machine with the guaranteed minimum sizes. */
static inline uint8_t *gfx2_machine(void)
{
    uint8_t *state = calloc(GFX2_MIN_BYTES, 1);
    assert(state != NULL);
    uint32_t bytes = cons32_devices_configure(state, GFX2_MIN_BYTES, CONS32_GRAPHICS_V2,
                                              GFX2_MIN_INPUT, GFX2_MIN_MAP, GFX2_MIN_OUTPUT,
                                              GFX2_MIN_VRAM);
    assert(bytes == GFX2_MIN_BYTES);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    return state;
}

static inline uint32_t gfx2_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
