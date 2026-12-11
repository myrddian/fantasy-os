/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* Include the call and both timer reads to bound the sampled critical section from above. */
static Cons32DeviceStatus timed_step(const uint8_t *data, uint32_t length, uint32_t *edges)
{
    uint32_t period = *CONS32_TIMER_PERIOD(0);
    __builtin_di();
    uint32_t before = *CONS32_TIMER_REMAINING(0);
    Cons32DeviceStatus status = gfx_step(data, length, 0);
    uint32_t after = *CONS32_TIMER_REMAINING(0);
    uint32_t enabled = __builtin_rdctx(7);
    __builtin_ei();
    if (period == 0 || enabled != 0) {
        return CONS32_DEVICE_CONFLICT;
    }
    *edges = before >= after ? before - after : period - (after - before);
    return status;
}

int32_t probe_timing(void)
{
    if (!probe_selected("timing")) {
        return 0;
    }
    uint32_t fill, line, copy, upload, glyph;
    static const uint8_t input[33] = {7};
    Cons32GfxBlit request = {0, 0, 1, 90, 0, 92, 32, 1, 0};
    uint32_t bitmap;

    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    CHECK(gfx_fill_begin(1, 90, 32, 1, 33) == CONS32_DEVICE_PENDING);
    OK(timed_step(0, 0, &fill));
    CHECK(gfx_line_begin(0, 93, 15, 101, 22) == CONS32_DEVICE_PENDING);
    OK(timed_step(0, 0, &line));
    CHECK(gfx_blit_begin(&request, 1) == CONS32_DEVICE_PENDING);
    OK(timed_step(0, 0, &copy));
    OK(gfx_bitmap_alloc(32, 1, &bitmap));
    CHECK(gfx_bitmap_upload_begin(bitmap, 32, 32) == CONS32_DEVICE_PENDING);
    OK(timed_step(input + 1, 32, &upload));
    OK(gfx_bitmap_free(bitmap));
    CHECK(gfx_text_begin(0, 40, 1, 18, CONS32_GFX_TRANSPARENT) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(input, 1, 0) == CONS32_DEVICE_PENDING);
    CHECK(timed_step(0, 0, &glyph) == CONS32_DEVICE_PENDING);
    OK(gfx_cancel());
    OK(gfx_close());
    Print("LIBGFX batch edges %u %u %u %u %u\n", fill, line, copy, upload, glyph);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
