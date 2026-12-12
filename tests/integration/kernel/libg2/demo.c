/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../../../system/graphics/copblit.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

/* The V1 copblit's frames measured, for tests/integration/kernel/copblit_v2.sh and the perf log
 * (V2 library plan Task 16): the V1 demo's own logo, Copper and object code (logo.c, copper.c,
 * vector.c, unchanged in behaviour), with copblit.c's frame, run 120 times. It prints the frames
 * presented, the blanks they took and the CPU edges a frame spent before its wait. */

#define FRAMES 120u

static bool frame(uint32_t n, uint32_t *edges)
{
    uint32_t fence;
    uint32_t start = TimeEdges();
    bool ok = demo_fill(OBJECT_X, OBJECT_Y, OBJECT_WIDTH, OBJECT_HEIGHT, SKY_INDEX) &&
              demo_draw_object(n) && demo_wobble(n) &&
              gfx_scene_submit(&fence) == CONS32_DEVICE_OK && gfx_present(NULL) == CONS32_DEVICE_OK;
    *edges += TimeEdges() - start;
    return ok && gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

int main(void)
{
    Cons32GfxComposition composition = {
        0, LOGO_X, LOGO_Y, {0, 0, RASTER_WIDTH, RASTER_HEIGHT}, SKY_INDEX,
    };
    uint32_t edges = 0;

    if (gfx_open(CONS32_GFX_BUFFERED_640, 0) != CONS32_DEVICE_OK || !demo_setup_logo() ||
        gfx_scene_compose(&composition) != CONS32_DEVICE_OK || !demo_setup_display()) {
        Print("COPBLIT1 setup failed\n");
        return 1;
    }
    for (uint32_t page = 0; page < 2; page++) {
        if (!demo_fill(0, 0, RASTER_WIDTH, RASTER_HEIGHT, SKY_INDEX) ||
            gfx_present(NULL) != CONS32_DEVICE_OK) {
            return 1;
        }
    }
    uint32_t blank = *CONS32_VIDEO_FRAME;
    for (uint32_t n = 1; n <= FRAMES; n++) {
        if (!frame(n, &edges)) {
            Print("COPBLIT1 frame %u refused\n", n);
            return 1;
        }
    }
    Print("COPBLIT1 frames %u blanks %u cpu %u\n", FRAMES, *CONS32_VIDEO_FRAME - blank,
          edges / FRAMES);
    return gfx_close() == CONS32_DEVICE_OK ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
