/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32_gfx.h>
#include <kernel.h>

I32 main()
{
    if (gfx_open(CONS32_GFX_DEFAULT, 0) != CONS32_DEVICE_OK ||
        gfx_palette_set(0, 0x101820u) != CONS32_DEVICE_OK ||
        gfx_palette_set(1, 0x3282b8u) != CONS32_DEVICE_OK ||
        gfx_palette_set(2, 0xf9e79fu) != CONS32_DEVICE_OK ||
        gfx_palette_set(3, 0xe16055u) != CONS32_DEVICE_OK ||
        gfx_fill(4, 5, 20, 12, 1) != CONS32_DEVICE_OK ||
        gfx_rect(4, 5, 20, 12, 2) != CONS32_DEVICE_OK ||
        gfx_line(27, 15, 37, 25, 3) != CONS32_DEVICE_OK ||
        gfx_present(0) != CONS32_DEVICE_OK) {
        return 1;
    }

    while (1) {
        TaskYield();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
