/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* PAINTER, for tests/integration/gui/pixels.sh and make bench-gui: a LIBGFX DEFAULT program for a
 * GUI pixel pane (spec/abi/libgfx-v2.md), which opens a pane session on its pixel console. It sets
 * palette entries 16 to 24, which any task may, and paints its surface in blocks of 32 x 32
 * pixels: block (bx, by) is index 16 + bx % 4 + 4 * (by % 2). MCP console_cells reads only text
 * consoles, so PAINTER reports on its surface: each pointer motion event it gets, with x in bits
 * 9:0 and y in bits 19:10, marks a 3 x 3 square of index 24 centred there. It ends at the
 * character q. With the argument F it instead presents its whole surface every frame, for
 * bench-gui's 320 x 240 pane fully presented. With the argument S it paints 16 stripes of equal
 * width, indices 0 to 15 from the left, so tests/integration/gui/themes.sh can read the theme's
 * palette entries 0 to 15 through frame_read. */

#define PAINTER_BLOCK 32
#define PAINTER_FIRST 16u
#define PAINTER_COLOURS 8u
#define PAINTER_MARK 24u
#define PAINTER_MARK_RGB 0xFF00FFu
#define PAINTER_MOTION 2u
#define PAINTER_CHAR 7u

static const uint32_t colours[PAINTER_COLOURS] = {
    0x102030u, 0x405060u, 0x708090u, 0xA0B0C0u, 0x112244u, 0x335577u, 0x6688AAu, 0x99BBDDu,
};

static int32_t paint(int32_t w, int32_t h)
{
    int32_t x;
    int32_t y;
    uint32_t index;

    for (y = 0; y < h; y += PAINTER_BLOCK) {
        for (x = 0; x < w; x += PAINTER_BLOCK) {
            index = PAINTER_FIRST + (uint32_t)(x / PAINTER_BLOCK % 4 + 4 * (y / PAINTER_BLOCK % 2));
            if (gfx_fill(x, y, PAINTER_BLOCK, PAINTER_BLOCK, index) != CONS32_DEVICE_OK) {
                return 0;
            }
        }
    }
    return gfx_present(NULL) == CONS32_DEVICE_OK;
}

/* The theme's colours: stripe i of 16 is index i. */
static int32_t swatch(int32_t w, int32_t h)
{
    int32_t i;

    for (i = 0; i < 16; i++) {
        if (gfx_fill(i * w / 16, 0, (uint32_t)(w / 16), (uint32_t)h, (uint32_t)i) != CONS32_DEVICE_OK) {
            return 0;
        }
    }
    return gfx_present(NULL) == CONS32_DEVICE_OK;
}

/* Bench-gui: the whole surface painted once, then marked changed and presented every frame
 * without drawing, so the GUI copies all of it each frame and the measured work is the GUI's alone,
 * not this program's drawing interleaved with it. */
static int32_t animate(int32_t w, int32_t h)
{
    Cons32GfxRect all = {0, 0, 0, 0};

    all.width = (uint32_t)w;
    all.height = (uint32_t)h;
    paint(w, h);
    for (;;) {
        gfx_damage_add(&all);
        gfx_present(NULL);
        gfx_wait_frame(NULL);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int32_t w = 0;
    int32_t h = 0;
    uint32_t e;
    uint32_t i;

    if (gfx_open(CONS32_GFX_DEFAULT, 0) != CONS32_DEVICE_OK || ConSurface(0, NULL, &w, &h) != 0) {
        cons32_print("PAINTER no pane\n");
        return 1;
    }
    for (i = 0; i < PAINTER_COLOURS; i++) {
        gfx_palette_set(PAINTER_FIRST + i, colours[i]);
    }
    gfx_palette_set(PAINTER_MARK, PAINTER_MARK_RGB);
    if (argc > 1 && argv[1][0] == 'F') {
        return animate(w, h);
    }
    if (!(argc > 1 && argv[1][0] == 'S' ? swatch(w, h) : paint(w, h))) {
        cons32_print("PAINTER paint failed\n");
        return 1;
    }
    for (;;) {
        e = (uint32_t)GetEvent();
        if (e >> 24 == PAINTER_CHAR && (e & 0xFFu) == 'q') {
            gfx_close();
            return 0;
        }
        if (e >> 24 == PAINTER_MOTION) {
            gfx_fill((int32_t)(e & 0x3FFu) - 1, (int32_t)((e >> 10) & 0x3FFu) - 1, 3, 3, PAINTER_MARK);
            gfx_present(NULL);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
