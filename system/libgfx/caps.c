/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The V1 driver's sizes (spec/abi/libgfx-v3.md#new-calls): 256 KiB of tile RAM and 64 KiB of
 * maps, and no output buffers, VRAM or asset heap. */
#define GFX_V1_TILE_RAM 262144u
#define GFX_V1_MAP_RAM 65536u

/* The bound driver and the memory sizes. Needs an open hardware or scene session of the caller's;
 * a pane session binds no driver and is refused. */
Cons32DeviceStatus gfx_caps(Cons32GfxCaps *out)
{
    if (!gfx_word_buffer(out, sizeof(*out)) || gfx_access() != CONS32_DEVICE_OK ||
        !gfx_state.opened) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    if (GFX_V2()) {
        return gfx2_caps(out);
    }

    memset(out, 0, sizeof(*out));
    out->driver = CONS32_GFX_DRIVER_V1;
    out->tram_input = GFX_V1_TILE_RAM;
    out->tram_map = GFX_V1_MAP_RAM;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
