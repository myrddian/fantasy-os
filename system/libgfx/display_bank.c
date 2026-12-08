/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

Cons32DeviceStatus gfx_display_capture(Cons32GfxDisplayBank *bank)
{
    if (!gfx_word_buffer(bank, sizeof(*bank))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    status = gfx_scene_owned();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_PREPARED_BANK_BUSY) {
        return CONS32_DEVICE_BUSY;
    }
    if (!gfx_prepared_available()) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }

    bank->present_control = *CONS32_PRESENT_CONTROL;
    bank->present_origin = *CONS32_PRESENT_ORIGIN;
    bank->present_clip_origin = *CONS32_PRESENT_CLIP_ORIGIN;
    bank->present_clip_size = *CONS32_PRESENT_CLIP_SIZE;
    bank->present_key = *CONS32_PRESENT_KEY;
    bank->glyph_control = *CONS32_GLYPH_CONTROL;
    bank->glyph_font = *CONS32_GLYPH_FONT;
    bank->glyph_origin = *CONS32_GLYPH_ORIGIN;
    for (uint32_t region = 0; region < CONS32_REGION_COUNT; region++) {
        for (uint32_t word = 0; word < 4; word++) {
            bank->regions[region][word] = *CONS32_REGION(region, word);
        }
    }
    for (uint32_t index = 0; index < 256; index++) {
        bank->palette[index] = CONS32_SCENE_PALETTE[index];
    }
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
