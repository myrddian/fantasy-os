/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

/* Ruling L12: until the V2 driver opens, a hardware session on a V2 machine is refused before it
 * claims the device or writes a register, and leaves nothing open. */
static int32_t interim(void)
{
    Cons32GfxCaps caps;
    CHECK(gfx_open(CONS32_GFX_BUFFERED_1024, 0) == CONS32_DEVICE_FAULT_UNAVAILABLE);
    CHECK(gfx_open_begin(CONS32_GFX_DEFAULT, 0) == CONS32_DEVICE_FAULT_UNAVAILABLE);
    CHECK(gfx_open(CONS32_GFX_DEFAULT, CONS32_GFX_TEXT_OVERLAY) == CONS32_DEVICE_INVALID);
    CHECK(gfx_caps(&caps) == CONS32_DEVICE_INVALID);
    CHECK(gfx_close() == CONS32_DEVICE_INVALID);
    return 0;
}

int32_t main(void)
{
    int32_t result = interim();
    if (result) {
        Print("LIBGFX V2 interim check %d\n", result);
        return 1;
    }
    Print("LIBGFX V2 interim open refused\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
