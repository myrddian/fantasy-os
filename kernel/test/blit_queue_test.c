/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* Graphics task end cancels a Blitter queue (spec/abi/kernel-v6.md#graphics-task-end): an owner
 * that exits before the next vertical blank while its queue waits for it leaves no queue, no BUSY
 * and no drawn pixel, its raster region table is back at reset, and the one-shot vertical-blank
 * bit it set again for a later queue is clear. */
#define QUEUE_COLOR 0x77u
#define QUEUE_DESCRIPTOR 0x30000u

static volatile bool queue_waiting;

/* A 64 × 4 fill of the start of scratch, as a one-entry queue that waits for the blank. */
static bool queue_fill(void)
{
    volatile uint32_t *d = (volatile uint32_t *)(CONS32_BLIT_SCRATCH + QUEUE_DESCRIPTOR);
    static const uint32_t words[12] = {
        0, 0xF0260000u, 0, 0, 0, 64, CONS32_PACK_XY(64, 4), QUEUE_COLOR, 0, 0, CONS32_BLIT_FILL, 0,
    };
    for (uint32_t i = 0; i < 12u; i++) {
        d[i] = words[i];
    }
    *CONS32_BLIT_QUEUE_CONTROL = CONS32_QUEUE_AT_VBLANK;
    *CONS32_BLIT_QUEUE = (uint32_t)d;
    bool waiting = (*CONS32_BLIT_QUEUE_STATUS & 3u) == 3u && *CONS32_BLIT_QUEUE_CONTROL == 0;
    *CONS32_BLIT_QUEUE_CONTROL = CONS32_QUEUE_AT_VBLANK;
    return waiting;
}

static void queue_and_exit(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    *CONS32_REGION(0, 1) = 0;
    *CONS32_REGION(3, 0) = CONS32_PACK_XY(10, 20);
    *CONS32_REGION(3, 1) = CONS32_PACK_XY(30, 40);
    /* Start just after a blank: the release write must land before the next one, and a frame is
     * far longer than the few instructions between here and it, whatever the code layout. */
    WaitFrame();
    __builtin_di();
    queue_waiting = queue_fill();
    TaskExit(queue_waiting ? 24 : 91);
}

static bool regions_reset(void)
{
    for (uint32_t i = 0; i < CONS32_REGION_COUNT; i++) {
        for (uint32_t j = 0; j < 4u; j++) {
            uint32_t want = i == 0 && j == 1 ? CONS32_PACK_XY(1024, 768) : 0u;
            if (*CONS32_REGION(i, j) != want) {
                return false;
            }
        }
    }
    return true;
}

bool test_blit_queue_task_end(void)
{
    for (uint32_t i = 0; i < 64u; i++) {
        CONS32_BLIT_SCRATCH[i] = 0x11;
    }
    queue_waiting = false;
    int32_t id = TaskSpawnFn(&queue_and_exit, "gfxqueue", TASK_BACKGROUND, 1);
    bool ok = id > 0 && TaskWait(id) == 24 && queue_waiting;
    ok = ok && (*CONS32_BLIT_QUEUE_STATUS & 7u) == 0 && (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0;
    ok = ok && regions_reset() && *CONS32_BLIT_QUEUE_CONTROL == 0 && BlitWait() == 0;
    WaitFrame();
    WaitFrame();
    return ok && CONS32_BLIT_SCRATCH[0] == 0x11 && CONS32_BLIT_SCRATCH[63] == 0x11 &&
           CONS32_QUEUE_COUNT(*CONS32_BLIT_QUEUE_STATUS) == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
