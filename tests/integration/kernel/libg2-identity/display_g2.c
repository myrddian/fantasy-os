/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_g2.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"
#include "display.h"

/* identity_display, the LIBG2 twin (plan ruling N4): the three checkpoints of display_g1.c on a
 * V2 machine. The open's bind frame leaves the raster colour 0. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)

static int32_t palette_and_glyphs(void)
{
    Cons32G2Glyphs config = {1u, CONS32_G2_GLYPH_8X16, 0, TWIN_ORIGIN_X, TWIN_ORIGIN_Y};

    OK(g2_open(CONS32_G2_1024, 0));
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, twin_palette, TWIN_ENTRIES));
    OK(g2_glyphs(&config));
    OK(g2_glyph_load(0, twin_bits, TWIN_GLYPH_BYTES));
    OK(g2_glyph_cells(0, TWIN_ROW, twin_cells, TWIN_CELLS));
    (void)gfx_checkpoint(1u);
    return 0;
}

static int32_t region_and_window(void)
{
    Cons32G2Region top = {0, 0, 1024u, 600u, 0, 0, 0, 0};
    Cons32G2Region band = {0, 600u, 1024u, 100u, 0, 0, 3u, 0};
    Cons32G2Present window = {1u, CONS32_PACK_XY(100, 100), CONS32_PACK_XY(100, 100),
                              CONS32_PACK_XY(200, 100), TWIN_KEY};

    OK(g2_region_set(0, &top));
    OK(g2_region_set(1u, &band));
    uint32_t scene_rgb = TWIN_SCENE_RGB;

    OK(g2_palette_set(CONS32_G2_PALETTE_SCENE, 0, &scene_rgb, 1u));
    OK(g2_present(&window));
    (void)gfx_checkpoint(2u);
    return 0;
}

int32_t main(void)
{
    int32_t result;

    twin_data();
    result = palette_and_glyphs();
    if (result == 0) {
        result = region_and_window();
    }
    if (result == 0 && g2_copper_commit(twin_moves, TWIN_MOVES) != CONS32_DEVICE_OK) {
        result = __LINE__;
    }
    if (result != 0) {
        Print("GFXID display_g2 stopped at line %d\n", result);
        return 1;
    }
    (void)gfx_checkpoint(3u);
    gfx_checkpoints_end();
    Print("GFXID display_g2 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
