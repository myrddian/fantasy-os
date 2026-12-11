/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_IDENTITY_DISPLAY_H
#define CONS32_TEST_LIBG2_IDENTITY_DISPLAY_H

#include <cons32_gfx_values.h>
#include <stdint.h>

/* What the twins of identity_display (plan ruling N4) both show: display_g1.c through LIBGFX on
 * a V1 machine and display_g2.c through LIBG2 on a V2 machine. Each raster is colour 0, so
 * what the checkpoints compare is the palette, the glyph plane over it, the region table, the
 * presentation registers and the Display Copper. The key is 0, the raster's colour, so the
 * window shows the scene, whose pixels are 0 on both machines, through scene palette entry 0
 * wherever the glyph plane lets the raster through. A region's source or scroll changes no pixel
 * of a raster of one colour, so the probe checks the region registers instead. */

#define TWIN_ENTRIES 256u
#define TWIN_GLYPHS 16u
#define TWIN_GLYPH_BYTES (TWIN_GLYPHS * 16u)
#define TWIN_ROW 5u
#define TWIN_CELLS 64u
#define TWIN_ORIGIN_X 8
#define TWIN_ORIGIN_Y 40
#define TWIN_KEY 0u
#define TWIN_SCENE_RGB 0x3355AAu
#define TWIN_MOVES 48u

static uint32_t twin_palette[TWIN_ENTRIES];
static uint8_t twin_bits[TWIN_GLYPH_BYTES];
static uint32_t twin_cells[TWIN_CELLS];
static uint32_t twin_moves[2u * TWIN_MOVES];

/* Every entry its own colour; glyphs 0 to 15 of the 8 x 16 cell; a row of 64 cells with
 * colours 16 up and 128 up, every third transparent; and 48 moves, one each 16 lines, that
 * change a foreground entry and entry 0 in turn. */
static void twin_data(void)
{
    for (uint32_t i = 0; i < TWIN_ENTRIES; i++) {
        twin_palette[i] = ((i * 0x030507u) ^ 0x204060u) & 0xFFFFFFu;
    }
    for (uint32_t i = 0; i < TWIN_GLYPH_BYTES; i++) {
        twin_bits[i] = (uint8_t)((i * 29u) ^ (i >> 4) ^ 0x5Au);
    }
    for (uint32_t i = 0; i < TWIN_CELLS; i++) {
        uint32_t transparent = i % 3u == 2u ? 1u << 28 : 0u;
        twin_cells[i] = (i % TWIN_GLYPHS) | ((16u + i) << 12) | ((128u + i) << 20) | transparent;
    }
    for (uint32_t i = 0; i < TWIN_MOVES; i++) {
        uint32_t entry = (i & 1u) != 0 ? 0u : 16u + i;
        twin_moves[2u * i] = CONS32_COPPER_MOVE(16u * i, CONS32_COPPER_RASTER_RGB(entry));
        twin_moves[2u * i + 1u] = (i * 0x050301u + 0x102030u) & 0xFFFFFFu;
    }
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
