/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "session.h"

#define WINDOW_SURFACE 0x80001003u /* VALID, role 1, VRAM, 8 bpp */

/* gfx2_cost is 1 + 32 + 8 x H + 2 x T with T at its largest, and 0 for an empty transfer. */
static int32_t costs(void)
{
    Gfx2Transfer fill = {GFX2_OP_FILL, 0, 1, 0, 0, CONS32_PACK_XY(10, 3), 9, 0, 0};
    Gfx2Transfer copy = {GFX2_OP_COPY, 2, 1, 0, 0, CONS32_PACK_XY(10, 3), 0, 0, 0};

    CHECK(gfx2_cost(&fill) == 1u + 32u + 24u + 2u * 3u * 6u);
    CHECK(gfx2_cost(&copy) == 1u + 32u + 24u + 2u * 3u * 12u);
    fill.mode = CONS32_GFX_XOR;
    CHECK(gfx2_cost(&fill) == 1u + 32u + 24u + 2u * 3u * 12u);
    fill.size = CONS32_PACK_XY(0, 3);
    CHECK(gfx2_cost(&fill) == 0);
    return 0;
}

/* A direct session is one raster from its open. A buffered session leaves two pages that differ,
 * colour 3 in front. The direct session's first frame draws the other page, so it must copy the
 * whole front page first (checkpoint 2), and its second copies what the first drew
 * (checkpoint 3). */
static int32_t direct_pages(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 2));
    OK(gfx_present(NULL));
    OK(gfx_fill(0, 0, 640, 480, 3));
    OK(gfx_present(NULL));
    OK(gfx_close());

    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    OK(gfx_fill(8, 0, 8, 1, 9));
    OK(gfx_present(NULL));
    gfx_checkpoint(2);
    OK(gfx_fill(24, 0, 8, 1, 10));
    OK(gfx_present(NULL));
    gfx_checkpoint(3);
    OK(gfx_close());
    return 0;
}

/* The window surface of a clip, the thirteen surface slots of a batch, and a FILL larger than
 * its window, which the device clips. Checkpoint 1 follows the present. */
int32_t session_batch(void)
{
    GfxBox whole = {0, 0, 640, 480}, clip = {100, 80, 300, 200}, last = {300, 300, 310, 310};
    uint32_t fence = 0;

    CHECK(costs() == 0);
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 1));
    CHECK(gfx2_window(&whole) == 1u);
    uint32_t slot = gfx2_window(&clip);
    CHECK(slot == 3u && SLOT(3)[0] == 80u * 640u + 100u && SLOT(3)[1] == ((120u << 16) | 200u));
    CHECK(SLOT(3)[2] == 640u && SLOT(3)[3] == WINDOW_SURFACE && gfx2_window(&clip) == 3u);
    Gfx2Transfer wide = {GFX2_OP_FILL, 0, slot, 0, CONS32_PACK_XY(-10, -10),
                         CONS32_PACK_XY(400, 400), 9, 0, 0};
    OK(gfx2_record(&wide));

    for (int32_t i = 0; i < 12; i++) {
        GfxBox box = {i, 0, i + 8, 8};
        CHECK(gfx2_window(&box) == 4u + (uint32_t)i);
    }
    CHECK(gfx2_window(&last) == 0 && gfx2_window(&clip) == 3u);
    uint32_t seq = *COMMIT_SEQ, front = (*GFX_STATUS >> 12) & 1u;
    OK(gfx2_flush_full(true));
    CHECK(*COMMIT_SEQ == seq + 1u && gfx2_window(&last) == 0);
    OK(gfx2_reserve(1, 0, true));
    CHECK(gfx2_window(&last) == 3u && SLOT(3)[0] == 300u * 640u + 300u);
    WaitFrame();
    WaitFrame();
    CHECK(((*GFX_STATUS >> 12) & 1u) == front);

    OK(gfx_present(&fence));
    CHECK(fence == 1u && ((*GFX_STATUS >> 12) & 1u) != front);
    gfx_checkpoint(1);
    OK(gfx_close());
    return direct_pages();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
