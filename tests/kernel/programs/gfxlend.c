/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32_gfx.h>
#include <kernel.h>
#include <stdint.h>

#include "cons32.h"

/* GFXLEND, for tests/integration/kernel/gfx_lend_v2.sh: a LIBGFX lender on a Graphics V2 machine
 * (owner decision Q2 (a), spec/abi/kernel-v9.md#the-callers). It draws in 640 x 480, lends its screen to a
 * thread that borrows it and exits, and once the returned event comes draws again: its V2
 * driver must find its working set zero and rebind itself, so the fill and the present work and
 * the picture is the new colour. It then keeps the screen for the test to read. */

#define FIRST 0x11u
#define AFTER 0x2Au
#define EVENT_TYPE(e) ((uint32_t)(e) >> 24)

static void borrower(void)
{
    TaskExit(GraphicsAcquire() == 0 ? 5 : 90);
}

static uint32_t graphics_event(void)
{
    for (;;) {
        int32_t e = GetEvent();

        if (e < 0 || EVENT_TYPE(e) == CONS32_EVENT_GRAPHICS) {
            return (uint32_t)e;
        }
    }
}

int main(void)
{
    uint32_t fence = 0;

    if (gfx_open(CONS32_GFX_BUFFERED_640, 0) != CONS32_DEVICE_OK ||
        gfx_fill(0, 0, 640, 480, FIRST) != CONS32_DEVICE_OK ||
        gfx_present(&fence) != CONS32_DEVICE_OK || GraphicsLend(1) != 0) {
        Print("GFXLEND setup failed\n");
        return 1;
    }
    int32_t console = ConCreate(0, 0);
    ConChildren(console);
    int32_t child = TaskSpawnFn(&borrower, "borrower", TASK_BACKGROUND, 0);
    ConChildren(0);
    uint32_t lent = graphics_event() & 0xFFu;
    uint32_t returned = graphics_event() & 0xFFu;
    int32_t ended = TaskWait(child);
    Cons32DeviceStatus fill = gfx_fill(0, 0, 640, 480, AFTER);
    Cons32DeviceStatus present = gfx_present(&fence);
    Print("GFXLEND lent %u returned %u ended %d fill %d present %d\n", lent, returned, ended, fill,
          present);
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
