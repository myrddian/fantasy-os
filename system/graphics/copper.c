/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"
#include "display_moves.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <stddef.h>

static bool move(uint32_t line, uint32_t target, uint32_t value)
{
    return gfx_copper_move(line, target, value) == CONS32_DEVICE_OK;
}

bool demo_setup_display(void)
{
    return gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY) == CONS32_DEVICE_OK &&
           demo_display_moves(&move) && gfx_copper_commit(NULL) == CONS32_DEVICE_OK;
}

bool demo_wobble(uint32_t frame)
{
    if (gfx_copper_begin(CONS32_GFX_COPPER_SCENE) != CONS32_DEVICE_OK) {
        return false;
    }
    for (uint32_t y = 0; y < LOGO_HEIGHT; y++) {
        int32_t offset = demo_sine(6 * y + 7 * frame) / 32;
        if (!move(y, CONS32_COPPER_BG0_SCROLL, (uint32_t)offset & 0xffffu)) {
            return false;
        }
    }
    return gfx_copper_commit(NULL) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
