/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "core.h"

#define FOREVER 0xffffffffu

static int32_t arguments(uint32_t fence)
{
    Cons32GfxFrame frame;
    uint32_t f = 0;

    CHECK(gfx_frame_wait(fence + 1u, CONS32_GFX_FRAME_STARTED, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_wait(fence, 0, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_wait(fence, 3, 0) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0x80000000u) == CONS32_DEVICE_INVALID);
    CHECK(gfx_flush(2, &f) == CONS32_DEVICE_INVALID && f == 0);
    CHECK(gfx_flush(0, (uint32_t *)((uint8_t *)&f + 1)) == CONS32_DEVICE_INVALID);
    CHECK(gfx_frame_status(NULL) == CONS32_DEVICE_INVALID);
    /* An empty flush starts nothing and gives the last fence. */
    uint32_t seq = *COMMIT_SEQ;
    OK(gfx_flush(0, &f));
    CHECK(f == fence && *COMMIT_SEQ == seq);
    OK(gfx_frame_status(&frame));
    CHECK(frame.state == 0 && frame.issued == fence && frame.started == fence);
    CHECK(frame.published == fence && frame.cost == *FRAME_COST && frame.remaining == 0);
    CHECK(frame.deferred == 0 && frame.sprites_drawn == 0 && frame.reserved == 0);
    return 0;
}

/* A commit left PENDING with STOP set does not start, so a wait on it times out. */
static int32_t timeout(void)
{
    uint32_t fence = 0;

    WaitFrame();
    OK(gfx_flush(CONS32_GFX_FLIP, &fence));
    *GFX_CONTROL = 3u;
    uint32_t frame = *CONS32_VIDEO_FRAME;
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 50) == CONS32_DEVICE_PENDING);
    uint32_t waited = *CONS32_VIDEO_FRAME - frame;
    CHECK(waited >= 3u && waited <= 4u);
    *GFX_CONTROL = 2u;
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 1000));
    return 0;
}

/* GRAPHICS_RELEASE before the start discards the commit: the fence can no longer happen. */
static int32_t released(void)
{
    Cons32GfxFrame frame;
    uint32_t fence = 0, last = 0;

    OK(gfx_flush(0, &last));
    WaitFrame();
    uint32_t started = *FRAME_STARTED;
    OK(gfx_flush(CONS32_GFX_FLIP, &fence));
    *GRAPHICS_RELEASE = 1u;
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, FOREVER) == CONS32_DEVICE_CONFLICT);
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0) == CONS32_DEVICE_CONFLICT);
    core_frames(2);
    CHECK(*FRAME_STARTED == started && *GFX_CONTROL == 1u);
    OK(gfx_frame_status(&frame));
    CHECK(frame.issued == fence && frame.started == last && frame.published == last);
    return 0;
}

int32_t core_frame_calls(void)
{
    uint32_t fence = 0;

    WaitFrame();
    uint32_t started = *FRAME_STARTED;
    OK(gfx_flush(CONS32_GFX_FLIP, &fence));
    CHECK(fence == *COMMIT_SEQ && *GFX_CONTROL == 2u);
    CHECK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0) == CONS32_DEVICE_PENDING);
    WaitFrame();
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0));
    CHECK(*FRAME_STARTED == started + 1u);
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, FOREVER));
    CHECK(*FRAME_PUBLISHED == started + 1u);
    OK(gfx2_idle());
    CHECK((*GFX_STATUS & 3u) == 0);

    int32_t result = arguments(fence);
    if (result == 0) {
        result = timeout();
    }
    return result ? result : released();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
