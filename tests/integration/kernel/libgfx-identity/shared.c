/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>

#if defined(GFXID_UNIFORM) || defined(GFXID_RANGE)
#define GFX_CHECKPOINT_WITH_UNIFORM 1
#endif
#include "../libgfx/checkpoint.h"

/* The first identity program (Graphics V2 Stage 7, Task 2): calls of the shared code and of a
 * 1024 x 768 direct session (the glyph plane needs a 1024 mode), with four checkpoints that
 * cons32-gfxdiff compares between two machines. It draws a palette, a direct fill, a glyph row,
 * a raster region and a Display Copper list. Each checkpoint follows a gfx_present: under the V2
 * driver a direct session's drawing shows at a flush point (LIBGFX v3 ruling G3).
 *
 * Build variants (the Makefile generates a file that defines the name and includes this one):
 * GFXID_SKEW draws one pixel at (7, 9) before checkpoint 2 only when the answer to checkpoint 1
 * carried the skew flag, so the harness's --skew-second must report that point. GFXID_FAIL
 * exits 1 after checkpoint 2, before gfx_checkpoints_end. GFXID_BLANK posts checkpoint 1 over a
 * page of one colour, which the harness must refuse to compare. GFXID_EARLY posts each checkpoint
 * after a gfx_flush that does not wait, so on a V2 machine the frame is not yet published and the
 * harness must wait for it. GFXID_UNIFORM posts the same page of one colour as GFXID_BLANK, but
 * as a checkpoint that may be uniform, which the harness must compare, and ends there.
 * GFXID_RANGE posts uniform checkpoint 32,767, which has no word of its own: the harness must
 * stop at the word posted in its place. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#ifdef GFXID_EARLY
#define SHOW() gfx_flush(0, NULL)
#else
#define SHOW() gfx_present(NULL)
#endif

static const uint32_t palette[8] = {
    0x101820u, 0xF9E79Fu, 0x3282B8u, 0xE16055u, 0x58D68Du, 0xAF7AC5u, 0xFFFFFFu, 0x000000u,
};

static int32_t draw_palette(void)
{
    for (uint32_t i = 0; i < 8u; i++) {
        OK(gfx_palette_set(i, palette[i]));
    }
    OK(gfx_fill(0, 0, 1024, 768, 0));
    for (uint32_t i = 0; i < 8u; i++) {
        OK(gfx_fill((int32_t)(128u * i), 728, 128, 40, i));
    }
    return 0;
}

static int32_t draw_fills(int32_t skew)
{
    OK(gfx_fill(4, 4, 120, 60, 1));
    OK(gfx_fill(200, 100, 33, 17, 2));
    OK(gfx_rect(300, 150, 64, 48, 3));
    OK(gfx_hline(10, 300, 600, 4));
    OK(gfx_line(20, 320, 400, 420, 5));
    if (skew) {
        OK(gfx_pixel(7, 9, 3));
    }
    return 0;
}

/* The map is cleared to transparent cells first: a zero cell is opaque and would hide the raster.
 * The row alternates opaque and transparent cells. */
static int32_t draw_glyphs(void)
{
    static const uint8_t text[12] = {'L', 'I', 'B', 'G', 'F', 'X', ' ', 'V', '1', '/', 'V', '2'};
    Cons32GfxGlyphs config = {1, CONS32_GFX_GLYPH_8X16, 0, 0, 0};
    uint32_t clear[128];
    uint32_t row[12];

    for (uint32_t i = 0; i < 128u; i++) {
        clear[i] = gfx_glyph_cell(' ', 0, 0, 1);
    }
    for (uint32_t i = 0; i < 12u; i++) {
        row[i] = gfx_glyph_cell(text[i], 6, 2, i & 1u);
    }
    for (uint32_t y = 0; y < 96u; y++) {
        OK(gfx_glyph_cells(0, y, clear, 128));
    }
    OK(gfx_glyph_rows(3, 5, row, 12, 12, 1));
    OK(gfx_glyphs(&config));
    return 0;
}

/* Region 1 shows the fills at (4, 4) again at (400, 20), scrolled by (2, 3), and the Display
 * Copper ramps raster colour 3 from line 200 to line 263. */
static int32_t draw_region_and_copper(void)
{
    Cons32GfxRegion region = {400, 20, 160, 90, 0, 0, 2, 3};

    OK(gfx_region_set(1, &region));
    OK(gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY));
    for (uint32_t line = 200; line < 264u; line++) {
        uint32_t level = (line - 200u) * 4u;
        OK(gfx_copper_move(line, CONS32_COPPER_RASTER_RGB(3), level << 16 | (255u - level)));
    }
    OK(gfx_fill(0, 190, 1024, 90, 3));
    OK(gfx_copper_commit(0));
    return 0;
}

static int32_t run(void)
{
    int32_t skew;
#ifdef GFXID_BLANK
    OK(gfx_fill(0, 0, 1024, 768, 0));
    OK(SHOW());
    (void)gfx_checkpoint(1);
#endif
#ifdef GFXID_RANGE
    gfx_checkpoint_uniform(32767);
#endif
#ifdef GFXID_UNIFORM
    OK(gfx_fill(0, 0, 1024, 768, 0));
    OK(SHOW());
    gfx_checkpoint_uniform(1);
    gfx_checkpoints_end();
    OK(gfx_close());
    return 0;
#endif
    int32_t result = draw_palette();
    if (result != 0) {
        return result;
    }
    OK(SHOW());
    skew = gfx_checkpoint(1);
#ifndef GFXID_SKEW
    skew = 0;
#endif
    result = draw_fills(skew);
    if (result != 0) {
        return result;
    }
    OK(SHOW());
    (void)gfx_checkpoint(2);
#ifdef GFXID_FAIL
    return 1;
#endif
    result = draw_glyphs();
    if (result != 0) {
        return result;
    }
    OK(SHOW());
    (void)gfx_checkpoint(3);
    result = draw_region_and_copper();
    if (result != 0) {
        return result;
    }
    OK(SHOW());
    (void)gfx_checkpoint(4);
    gfx_checkpoints_end();
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    /* The harness prints the console of a machine that misses a checkpoint, so a refused open
     * (ruling L12, until the V2 driver opens) is named there. */
    int32_t status = gfx_open(CONS32_GFX_DIRECT_1024, 0);
    if (status != CONS32_DEVICE_OK) {
        Print("GFXID shared: gfx_open refused with status %d\n", status);
        return 1;
    }
    int32_t result = run();
    if (result != 0) {
        Print("GFXID shared stopped at line %d\n", result);
        return 1;
    }
    Print("GFXID shared done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
