/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* g2_caps (spec/abi/libg2-v1.md#sessions): the machine's four memory sizes and the session. It
 * makes no epoch test, so it works in every state of an open session, lent or lost. Until the
 * asset heap exists (plan Task 5) the heap is empty, so all of it is free. */
Cons32DeviceStatus g2_caps(Cons32G2Caps *out)
{
    if (!g2_state.open || g2_state.owner != TaskId() || !g2_word_buffer(out, sizeof(*out))) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t vram = *CONS32_GFX2_VRAM_SIZE;

    memset(out, 0, sizeof(*out));
    out->version = CONS32_G2_VERSION;
    out->tram_input = *CONS32_GFX2_TRAM_INPUT_SIZE;
    out->tram_map = *CONS32_GFX2_TRAM_MAP_SIZE;
    out->tram_output = *CONS32_GFX2_TRAM_OUTPUT_SIZE;
    out->vram = vram;
    out->asset_free = vram - G2_ASSET_BASE;
    out->pass_transfers = G2_PASS_TRANSFERS;
    out->epoch = g2_state.epoch;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
