/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_g2.h>
#include <cons32_gfx.h>
#include <kernel.h>

/* both_libraries: a program linked with build/libgfx.o and build/libg2.o links, since each
 * library exports only its own names (spec/abi/libg2-v1.md#names-and-build). The run, in which
 * g2_open after a successful gfx_open returns BUSY and writes no register, needs the kernel's
 * GraphicsOwned (plan Task 12); until then the suite links this program and does not run it. */
int main(void)
{
    if (gfx_open(CONS32_GFX_BUFFERED_1024, 0) != CONS32_DEVICE_OK) {
        Print("LIBG2 both: gfx_open failed\n");
        return 1;
    }
    Cons32DeviceStatus status = g2_open(CONS32_G2_1024, 0);
    (void)gfx_close();
    Print("LIBG2 both: g2_open %d\n", status);
    return status == CONS32_DEVICE_BUSY ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
