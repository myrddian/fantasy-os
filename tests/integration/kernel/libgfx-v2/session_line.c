/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "session.h"

/* A line that the V2 driver steps, with interrupts off (LIBGFX v3 ruling G14): all its runs in
 * one batch, or busy with none recorded, as gfx_buffered_bands. The line is the diagonal from
 * (-32768, -32768) to (639, 639), whose first end is outside the signed 16-bit range of a window
 * that does not start at 0, so the driver steps it and records one FILL for each pixel the clip
 * keeps. A batch holds 223 transfers: slots 192 to 254 and then 32 to 191. */

#define FAR_LOW (-32768)
#define NEAR 639
#define COLOR 0xD3u
#define LATER 0xD4u

static int32_t diagonal(uint32_t color)
{
    __builtin_di();
    int32_t status = gfx_line(FAR_LOW, FAR_LOW, NEAR, NEAR, color);
    uint32_t enabled = __builtin_rdctx(7);
    __builtin_ei();
    return enabled != 0 ? -1 : status;
}

int32_t session_line(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 1));
    for (int32_t i = 1; i < 100; i++) {
        OK(gfx_pixel(i, 0, 2));
    }
    OK(gfx_clip(300, 300, 200, 180));

    /* 180 runs do not fit after 100 transfers: the batch is flushed, the next cannot open before
     * that frame starts, and nothing of the line is in the slot its first run would take. */
    uint32_t seq = *COMMIT_SEQ;
    CHECK(diagonal(COLOR) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 1u);
    CHECK(SLOT(69)[7] != COLOR && SLOT(192)[7] != COLOR);
    /* The step form with interrupts off is busy too, and admits no operation (ruling G14). */
    Cons32GfxProgress next;
    __builtin_di();
    int32_t begun = gfx_line_begin(FAR_LOW, FAR_LOW, NEAR, NEAR, COLOR);
    __builtin_ei();
    CHECK(begun == CONS32_DEVICE_BUSY && gfx_progress(&next) == CONS32_DEVICE_INVALID);
    CHECK(SLOT(192)[7] != COLOR && *COMMIT_SEQ == seq + 1u);
    CHECK(gfx_line_begin(FAR_LOW, FAR_LOW, NEAR, NEAR, COLOR) == CONS32_DEVICE_PENDING);
    OK(gfx_cancel());

    /* With room for every run the same call draws: one FILL a pixel from (300, 300) to
     * (479, 479), in one batch and with no commit. */
    OK(gfx_pixel(310, 300, 2)); /* inside the clip: it waits for the frame and opens a batch */
    CHECK(diagonal(COLOR) == CONS32_DEVICE_OK && *COMMIT_SEQ == seq + 1u);
    CHECK(LIST[2] == 0x350000C1u && SLOT(193)[3] == ((300u << 16) | 300u));
    CHECK(SLOT(193)[6] == 0x00010001u && SLOT(193)[7] == COLOR && SLOT(193)[8] == 0);
    CHECK(LIST[181] == 0x35000095u && SLOT(149)[3] == ((479u << 16) | 479u));
    CHECK(SLOT(149)[7] == COLOR && SLOT(150)[7] != COLOR);

    /* 479 runs are more than an empty batch holds: busy with interrupts off whatever the batch
     * holds, and drawn over three frames by a caller that can wait. */
    OK(gfx_present(NULL));
    OK(gfx_clip(1, 0, 639, 480));
    OK(gfx_pixel(5, 5, 2));
    CHECK(diagonal(LATER) == CONS32_DEVICE_BUSY && SLOT(193)[7] != LATER);
    WaitFrame();
    WaitFrame();
    OK(gfx_pixel(5, 6, 2));
    CHECK(diagonal(LATER) == CONS32_DEVICE_BUSY && SLOT(193)[7] != LATER);
    OK(gfx_line(FAR_LOW, FAR_LOW, NEAR, NEAR, LATER));
    CHECK(SLOT(193)[7] == LATER);
    OK(gfx_clip(0, 0, 640, 480));
    OK(gfx_close());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
