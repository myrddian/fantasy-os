/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* The asset heap runs from 800000 to VRAM_SIZE - 1 (ruling L17). */
#define GFX2_ASSET_BASE 0x800000u

/* gfx_caps under the V2 driver: the four machine parameters of peripherals v14 and the heap's
 * free bytes. Until the asset heap exists the heap is empty, so all of it is free. */
Cons32DeviceStatus gfx2_caps(Cons32GfxCaps *out)
{
    uint32_t vram = *CONS32_GFX2_VRAM_SIZE;

    memset(out, 0, sizeof(*out));
    out->driver = CONS32_GFX_DRIVER_V2;
    out->tram_input = *CONS32_GFX2_TRAM_INPUT_SIZE;
    out->tram_map = *CONS32_GFX2_TRAM_MAP_SIZE;
    out->tram_output = *CONS32_GFX2_TRAM_OUTPUT_SIZE;
    out->vram = vram;
    out->asset_free = vram - GFX2_ASSET_BASE;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
