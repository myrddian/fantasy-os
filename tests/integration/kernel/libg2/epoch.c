/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <kernel.h>
#include <string.h>

/* LIBG2 on the kernel's services (spec/abi/libg2-v1.md#holds-and-the-epoch, kernel ABI v9), run
 * by tests/integration/kernel/libg2_lend.sh. The program lends its screen to a second copy of
 * itself, started with "borrower", whose g2_open borrows and publishes, and which exits a while
 * later. While lent the lender's calls are CONFLICT and g2_restore is too; a wait asleep for a
 * long frame's publication when the borrow lands returns CONFLICT; once the screen is back every
 * call that tests the epoch is LOST, a fence from before is LOST, the calls that do not test it
 * work, and after g2_restore a frame draws and publishes again. */

#define PROGRAM "/BIN/TST/G2EPOCH"
#define OP_FILL 0x35u
#define RASTER 1u
#define FOREVER 0xffffffffu
#define EVENT_TYPE(e) ((uint32_t)(e) >> 24)
#define LENT 1u
#define RETURNED 3u
#define LONG_FRAMES 40u /* long frames committed, each about 930,000 edges, until the borrow */
#define BORROWER_DELAY_MS 300u
#define BORROWER_STAY_MS 500u

static ProbeTransfer fill(uint32_t width, uint32_t height)
{
    ProbeTransfer t = {OP_FILL, 0, RASTER, 0, 0, width | height << 16, 7u, 0, 0};
    return t;
}

/* A frame of about 930,000 edges: a full-page fill and a 128-row band. */
static Cons32DeviceStatus long_part(uint32_t *fence)
{
    ProbeTransfer t = fill(1024u, 768u);

    g2_part_open();
    g2_part_add(&t);
    t.size = 1024u | 128u << 16;
    g2_part_add(&t);
    return g2_part_commit(1u, fence);
}

static uint32_t graphics_event(void)
{
    for (;;) {
        int32_t e = GetEvent();

        if (e < 0 || EVENT_TYPE(e) == CONS32_EVENT_GRAPHICS) {
            return (uint32_t)e & 0xFFu;
        }
    }
}

/* The borrower: its open borrows the lent screen and publishes its bind frame. */
static int32_t borrower(void)
{
    TaskSleep(BORROWER_DELAY_MS);
    Cons32DeviceStatus status = g2_open(CONS32_G2_640, 0);
    TaskSleep(BORROWER_STAY_MS);
    return status == CONS32_DEVICE_OK ? 0 : 1;
}

/* Long frames and waits for their publication until one wait ends in CONFLICT: the borrow woke
 * it (kernel v9 §The epoch: each rise readies every GraphicsWait sleeper). */
static int32_t asleep_at_borrow(uint32_t *fence)
{
    for (uint32_t i = 0; i < LONG_FRAMES; i++) {
        OK(long_part(fence));
        Cons32DeviceStatus status = g2_frame_wait(*fence, CONS32_G2_PUBLISHED, FOREVER);
        if (status == CONS32_DEVICE_CONFLICT) {
            return 0;
        }
        OK(status);
    }
    return __LINE__;
}

static int32_t lent_away(uint32_t *fence)
{
    uint32_t colour = 0x123456u;

    CHECK(graphics_event() == LENT);
    CHECK(g2_palette_set(0, 9u, &colour, 1u) == CONS32_DEVICE_CONFLICT);
    CHECK(g2_restore() == CONS32_DEVICE_CONFLICT);
    CHECK(g2_frame_wait(*fence, CONS32_G2_PUBLISHED, 0) == CONS32_DEVICE_CONFLICT);
    return 0;
}

static int32_t lost_then_restored(uint32_t fence, uint32_t asset)
{
    uint32_t colour = 0x123456u;
    Cons32G2Asset info;
    Cons32G2Caps caps;

    CHECK(graphics_event() == RETURNED);
    CHECK(g2_palette_set(0, 9u, &colour, 1u) == CONS32_DEVICE_LOST);
    CHECK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER) == CONS32_DEVICE_LOST);
    OK(g2_caps(&caps));
    OK(g2_asset_info(asset, &info));
    CHECK(info.lost == 1u);
    OK(g2_restore());
    OK(g2_palette_set(0, 9u, &colour, 1u));
    uint32_t again = 0;
    OK(long_part(&again));
    OK(g2_frame_wait(again, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

static int32_t lender(void)
{
    uint32_t fence = 0, asset = 0;

    OK(g2_open(CONS32_G2_1024, 0));
    OK(g2_asset_alloc(4096u, 0, &asset));
    CHECK(GraphicsLend(1) == 0);
    int32_t child = TaskRunWith(PROGRAM, "borrower", TASK_INTERACTIVE, 0);
    CHECK(child > 0);
    int32_t result = asleep_at_borrow(&fence);
    if (result == 0) {
        result = lent_away(&fence);
    }
    if (result == 0) {
        result = lost_then_restored(fence, asset);
    }
    CHECK(TaskWait(child) == 0);
    return result;
}

int32_t main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "borrower") == 0) {
        return borrower();
    }
    int32_t result = lender();
    if (result != 0) {
        Print("LIBG2 epoch check %d\n", result);
        return 1;
    }
    Print("LIBG2 epoch checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
