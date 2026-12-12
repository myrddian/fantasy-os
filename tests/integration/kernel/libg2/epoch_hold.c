/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "epoch.h"

/* lost_after_hold (spec/abi/libg2-v1.md#holds-and-the-epoch): a lender lends its screen to the
 * drawer, which draws eight rectangles every frame. With "hold" the test pushes the hold key, the
 * lender gets the held event, restores and resumes the drawer, whose next call is LOST: it
 * restores and draws again. libg2_lend.sh compares the eight rectangles with a run without the
 * hold. The lender never exits, so the screen stays the drawer's to read. */

#define OP_FILL 0x35u
#define RASTER 1u
#define RECTS 8u
#define RECT_SIZE 32u

/* Eight rectangles of colours 0x21 to 0x28 at fixed places, committed with the raster flip and
 * waited to their publication. */
static Cons32DeviceStatus draw(void)
{
    uint32_t fence = 0;

    g2_part_open();
    for (uint32_t i = 0; i < RECTS; i++) {
        uint32_t x = 40u + 70u * i;
        uint32_t y = 30u + 50u * (i & 3u);
        ProbeTransfer t = {OP_FILL, 0, RASTER, 0, y << 16 | x, RECT_SIZE | RECT_SIZE << 16,
                           0x21u + i, 0, 0};
        g2_part_add(&t);
    }
    Cons32DeviceStatus status = g2_part_commit(1u, &fence);
    return status == CONS32_DEVICE_OK ?
               g2_frame_wait(fence, CONS32_G2_PUBLISHED, EPOCH_FOREVER) : status;
}

int32_t epoch_drawer(void)
{
    if (g2_open(CONS32_G2_640, 0) != CONS32_DEVICE_OK) {
        return 2;
    }
    for (;;) {
        if (draw() == CONS32_DEVICE_LOST) {
            Print("LIBG2 drawer lost, restore %d\n", g2_restore());
        }
        TaskSleep(20);
    }
}

int32_t epoch_hold_lender(bool hold)
{
    OK(g2_open(CONS32_G2_1024, 0));
    CHECK(GraphicsLend(1) == 0);
    int32_t child = TaskRunWith(EPOCH_PROGRAM, "drawer", TASK_INTERACTIVE, 0);
    CHECK(child > 0 && epoch_graphics_event() == EPOCH_LENT);
    Print("LIBG2 lender lent\n");
    if (hold) {
        CHECK(epoch_graphics_event() == EPOCH_HELD);
        CHECK(g2_restore() == CONS32_DEVICE_OK);
        Print("LIBG2 lender resumes %d\n", GraphicsResume(child));
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
