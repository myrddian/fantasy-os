/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>

#define CTRL_C 3

static bool quit_requested(void)
{
    while (KeyAvail()) {
        int32_t key = GetChar();
        if (key == CTRL_C || key == 'q' || key == 'Q') {
            return true;
        }
    }
    return false;
}

static bool paint_sparks(void)
{
    static const uint16_t sparks[10][2] = {
        {23, 27},  {50, 95},  {83, 11},   {161, 119}, {212, 47},
        {324, 24}, {433, 35}, {500, 120}, {595, 54},  {622, 109},
    };
    for (uint32_t i = 0; i < 10; i++) {
        int32_t x = sparks[i][0];
        int32_t y = sparks[i][1];
        if (!demo_fill(x - 2, y, 5, 1, SPARK_INDEX) || !demo_fill(x, y - 2, 1, 5, SPARK_INDEX)) {
            return false;
        }
    }
    return true;
}

static bool paint_stage(void)
{
    if (!demo_fill(0, 0, RASTER_WIDTH, RASTER_HEIGHT, SKY_INDEX) || !paint_sparks() ||
        !demo_fill(0, SPLIT_Y, RASTER_WIDTH, 2, LINE_INDEX) ||
        !demo_fill(0, SPLIT_Y + 5, RASTER_WIDTH, 1, LINE_INDEX)) {
        return false;
    }
    for (uint32_t i = 0; i < 6; i++) {
        uint32_t length = 60 - 5 * i;
        int32_t y = 183 + (int32_t)(12 * i + i * i);
        if (!demo_fill(0, y, length, 1, LINE_INDEX) ||
            !demo_fill(RASTER_WIDTH - (int32_t)length, y, length, 1, LINE_INDEX)) {
            return false;
        }
    }
    return demo_fill(0, 452, RASTER_WIDTH, 1, LINE_INDEX) &&
           demo_fill(0, 460, RASTER_WIDTH, 2, LINE_INDEX) &&
           demo_fill(0, 472, RASTER_WIDTH, 1, LINE_INDEX);
}

static bool prepare_display(void)
{
    Cons32GfxComposition composition = {
        0, LOGO_X, LOGO_Y, {0, 0, RASTER_WIDTH, RASTER_HEIGHT}, SKY_INDEX,
    };
    if (!demo_setup_logo() || gfx_scene_compose(&composition) != CONS32_DEVICE_OK ||
        !demo_setup_display()) {
        return false;
    }
    for (uint32_t page = 0; page < 2; page++) {
        if (!paint_stage() || gfx_present(NULL) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static bool draw_frame(uint32_t frame)
{
    uint32_t fence;
    if (!demo_fill(OBJECT_X, OBJECT_Y, OBJECT_WIDTH, OBJECT_HEIGHT, SKY_INDEX) ||
        !demo_draw_object(frame) || !demo_wobble(frame) ||
        gfx_scene_submit(&fence) != CONS32_DEVICE_OK ||
        gfx_present(NULL) != CONS32_DEVICE_OK) {
        return false;
    }
    return gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

int main(void)
{
    if (gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_HIDDEN) != CONS32_DEVICE_OK) {
        Print("COPBLIT: graphics device busy\n");
        return 1;
    }
    Print("COPBLIT. Q or Ctrl-C returns to the shell.\n");
    if (!prepare_display() || !draw_frame(0) || gfx_reveal() != CONS32_DEVICE_OK) {
        Print("COPBLIT: transfer refused\n");
        return 1;
    }
    for (uint32_t frame = 1; !quit_requested(); frame++) {
        if (!draw_frame(frame)) {
            Print("COPBLIT: transfer refused\n");
            return 1;
        }
    }
    return gfx_close() == CONS32_DEVICE_OK ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
