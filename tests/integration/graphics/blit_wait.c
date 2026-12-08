/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "glyphs.h"

/* Banded LIBGFX blits and BlitWait (ADR 0030 §6), in an open BUFFERED_1024 session. Each
 * Blitter command LIBGFX issues lasts at most 32,768 edges, which BLIT_EDGES shows. */
#define BAND_EDGES 32768u

static Cons32DeviceStatus finish_job(void)
{
    Cons32DeviceStatus status;
    do {
        status = gfx_step(0, 0, 0);
        if (*CONS32_BLIT_EDGES > BAND_EDGES) {
            return CONS32_DEVICE_CONFLICT;
        }
        if (status == CONS32_DEVICE_PENDING && BlitWait() != 0) {
            return CONS32_DEVICE_CONFLICT;
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

static int32_t banded_fill(void)
{
    CHECK(gfx_fill_begin(0, 0, 1024, 768, 9) == CONS32_DEVICE_PENDING);
    OK(finish_job());
    CHECK(PIXEL_1024(0, 0) == 9 && PIXEL_1024(1023, 767) == 9 && PIXEL_1024(512, 384) == 9);
    OK(gfx_fill(0, 0, 1024, 768, 12));
    CHECK(*CONS32_BLIT_EDGES <= BAND_EDGES);
    CHECK(PIXEL_1024(0, 0) == 12 && PIXEL_1024(1023, 767) == 12 && PIXEL_1024(700, 100) == 12);
    return 0;
}

static int32_t stripes(void)
{
    for (int32_t y = 0; y < 768; ++y) {
        OK(gfx_fill(0, y, 1024, 1, (uint32_t)y & 255u));
    }
    return 0;
}

/* Row y holds colour (y - shift) & 255 for y from first, and row y below first holds y & 255. */
static bool rows_hold(int32_t first, int32_t shift)
{
    for (int32_t y = 0; y < 768; ++y) {
        uint32_t want = (uint32_t)(y >= first ? y - shift : y) & 255u;
        if (PIXEL_1024(0, y) != want || PIXEL_1024(511, y) != want || PIXEL_1024(1023, y) != want) {
            return false;
        }
    }
    return true;
}

/* Full-page copies within the raster in both overlap directions keep pre-copy values. The
 * timer keeps ticking while LIBGFX sleeps in BlitWait between bands. */
static int32_t overlapping_copies(void)
{
    Cons32GfxBlit down = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 0, 0, 0, 1, 1024, 767, 0};
    Cons32GfxBlit up = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 0, 1, 0, 0, 1024, 767, 0};

    OK(stripes());
    uint32_t before = TimeMs();
    OK(gfx_blit(&down));
    CHECK(TimeMs() > before);
    CHECK(*CONS32_BLIT_EDGES <= BAND_EDGES && rows_hold(1, 1));
    OK(gfx_blit(&up));
    CHECK(rows_hold(767, 1));
    return 0;
}

/* A program starts a full-page blit and sleeps in BlitWait until the band it admitted retires. */
static int32_t started_blit(void)
{
    Cons32GfxBlit copy = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 0, 0, 0, 0, 1024, 768, 0};

    CHECK(BlitWait() == 0);
    CHECK(gfx_blit_begin(&copy, 0) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(0, 0, 0) == CONS32_DEVICE_PENDING);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0 && *CONS32_BLIT_EDGES <= BAND_EDGES);
    CHECK(BlitWait() == 0 && (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0);
    CHECK(gfx_cancel() == CONS32_DEVICE_PENDING);
    OK(finish_job());
    OK(gfx_blit(&copy));
    return 0;
}

int32_t blit_wait_checks(void)
{
    int32_t result = banded_fill();
    if (result == 0) {
        result = overlapping_copies();
    }
    if (result == 0) {
        result = started_blit();
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
