/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"

/* identity_fills (Graphics V2 Stage 7, Task 4): filled drawing in each raster mode in turn,
 * buffered 1024, buffered 640, direct 1024 and direct 640, with two checkpoints a mode, eight in
 * all, that cons32-gfxdiff compares between a V1 and a V2 machine. Every checkpoint follows a
 * gfx_present and begins with a fill of the whole page: a buffered session draws the page the
 * last flip freed, and neither device promises what an earlier session left there. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)
#define IS(call, status) do { if ((call) != (status)) return __LINE__; } while (0)

typedef struct {
    uint32_t mode;
    int32_t width, height;
    int32_t buffered;
} Mode;

static const Mode modes[4] = {
    {CONS32_GFX_BUFFERED_1024, 1024, 768, 1},
    {CONS32_GFX_BUFFERED_640, 640, 480, 1},
    {CONS32_GFX_DIRECT_1024, 1024, 768, 0},
    {CONS32_GFX_DIRECT_640, 640, 480, 0},
};

/* Every index gets its own colour, so the result of a logic mode is told from both operands. */
static int32_t palette(void)
{
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_palette_set(i, ((i * 0x030507u) ^ 0x204060u) & 0xFFFFFFu));
    }
    return 0;
}

/* A fill of the page, a fill that the clip cuts on all four sides, a pixel in each corner, and
 * rows and columns of one pixel and of the whole page. */
static int32_t fills(const Mode *m)
{
    int32_t w = m->width, h = m->height;

    OK(gfx_fill(0, 0, (uint32_t)w, (uint32_t)h, 1));
    OK(gfx_clip(100, 80, 200, 120));
    OK(gfx_fill(50, 40, 400, 300, 2));
    OK(gfx_fill(-20, 90, 1024, 5, 3));
    OK(gfx_clip(0, 0, (uint32_t)w, (uint32_t)h));

    OK(gfx_pixel(0, 0, 4));
    OK(gfx_pixel(w - 1, 0, 5));
    OK(gfx_pixel(0, h - 1, 6));
    OK(gfx_pixel(w - 1, h - 1, 7));
    OK(gfx_pixel(w, h, 8));
    OK(gfx_hline(17, 30, 1, 9));
    OK(gfx_hline(0, 31, (uint32_t)w, 10));
    OK(gfx_vline(40, 50, 1, 11));
    OK(gfx_vline(41, 0, (uint32_t)h, 12));
    return 0;
}

/* Outlines under XOR, where a perimeter pixel drawn twice would show as one not drawn: 1 x 1,
 * 2 x 2, 300 x 200, one a row high and one that the clip cuts. Then a band of three spans, which
 * a direct session refuses on both devices. */
static int32_t outlines(const Mode *m)
{
    /* Edges that fall between pixels, so the rounding at the half shows. */
    Cons32GfxBand band = {100 * 256 + 130, 220 * 256 + 90, -300, 411, 300, 3, 0x3C};

    OK(gfx_fill(0, 0, (uint32_t)m->width, (uint32_t)m->height, 0x21));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_rect(10, 10, 1, 1, 0x0F));
    OK(gfx_rect(20, 10, 2, 2, 0x0F));
    OK(gfx_rect(50, 60, 300, 200, 0x0F));
    OK(gfx_rect(60, 70, 280, 1, 0xF0));
    OK(gfx_rect(70, 80, 1, 150, 0xF0));
    OK(gfx_clip(400, 100, 60, 60));
    OK(gfx_rect(380, 90, 50, 50, 0x55));
    OK(gfx_rect(410, 110, 100, 100, 0x55));
    OK(gfx_fill(390, 120, 200, 8, 0xAA));
    OK(gfx_clip(0, 0, (uint32_t)m->width, (uint32_t)m->height));
    IS(gfx_buffered_bands(&band, 1), m->buffered ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID);
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    return 0;
}

static int32_t session(uint32_t index)
{
    const Mode *m = &modes[index];
    int32_t status = gfx_open(m->mode, 0);

    if (status != CONS32_DEVICE_OK) {
        Print("GFXID drawing: gfx_open of mode %u refused with status %d\n", m->mode, status);
        return __LINE__;
    }
    int32_t result = index == 0 ? palette() : 0;
    if (result == 0) {
        result = fills(m);
    }
    if (result != 0) {
        return result;
    }
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(2u * index + 1u);

    result = outlines(m);
    if (result != 0) {
        return result;
    }
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(2u * index + 2u);
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    for (uint32_t index = 0; index < 4u; index++) {
        int32_t result = session(index);
        if (result != 0) {
            Print("GFXID drawing stopped at line %d in mode %u\n", result, index);
            return 1;
        }
    }
    gfx_checkpoints_end();
    Print("GFXID drawing done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
