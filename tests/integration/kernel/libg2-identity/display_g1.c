/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"
#include "display.h"

/* identity_display, the LIBGFX twin (plan ruling N4): three checkpoints on a V1 machine of the
 * calls display_g2.c makes through LIBG2. The raster is filled with colour 0, as LIBG2's bind
 * frame leaves it. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)

static int32_t show(uint32_t n)
{
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(n);
    return 0;
}

static int32_t palette_and_glyphs(void)
{
    Cons32GfxGlyphs config = {1u, CONS32_GFX_GLYPH_8X16, 0, TWIN_ORIGIN_X, TWIN_ORIGIN_Y};

    OK(gfx_open(CONS32_GFX_DIRECT_1024, 0));
    OK(gfx_fill(0, 0, 1024u, 768u, 0));
    for (uint32_t i = 0; i < TWIN_ENTRIES; i++) {
        OK(gfx_palette_set(i, twin_palette[i]));
    }
    OK(gfx_glyphs(&config));
    OK(gfx_glyph_load(0, twin_bits, TWIN_GLYPH_BYTES));
    OK(gfx_glyph_cells(0, TWIN_ROW, twin_cells, TWIN_CELLS));
    return show(1);
}

static int32_t region_and_window(void)
{
    Cons32GfxRegion top = {0, 0, 1024u, 600u, 0, 0, 0, 0};
    Cons32GfxRegion band = {0, 600u, 1024u, 100u, 0, 0, 3u, 0};
    Cons32GfxComposition window = {1u, 100, 100, {100, 100, 200u, 100u}, TWIN_KEY};

    OK(gfx_region_set(0, &top));
    OK(gfx_region_set(1u, &band));
    OK(gfx_scene_palette_set(0, TWIN_SCENE_RGB));
    OK(gfx_scene_compose(&window));
    return show(2);
}

static int32_t copper(void)
{
    OK(gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY));
    for (uint32_t i = 0; i < TWIN_MOVES; i++) {
        uint32_t word = twin_moves[2u * i];
        OK(gfx_copper_move(word & 0x3FFu, (word >> 10) & 0x3FFu, twin_moves[2u * i + 1u]));
    }
    OK(gfx_copper_commit(NULL));
    return show(3);
}

int32_t main(void)
{
    int32_t result;

    twin_data();
    result = palette_and_glyphs();
    if (result == 0) {
        result = region_and_window();
    }
    if (result == 0) {
        result = copper();
    }
    if (result != 0) {
        Print("GFXID display_g1 stopped at line %d\n", result);
        return 1;
    }
    gfx_checkpoints_end();
    Print("GFXID display_g1 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
