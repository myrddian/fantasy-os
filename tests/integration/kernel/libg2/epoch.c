/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "epoch.h"

#include <string.h>

/* LIBG2 on the kernel's services (spec/abi/libg2-v1.md#holds-and-the-epoch, kernel ABI v9), run
 * by tests/integration/kernel/libg2_lend.sh. The program lends its screen to a second copy of
 * itself, started with "borrower", whose g2_open borrows and publishes, and which exits a while
 * later. While lent the lender's calls are CONFLICT and g2_restore is too; a wait asleep for a
 * long frame's publication when the borrow lands returns CONFLICT; once the screen is back every
 * call that tests the epoch is LOST, a fence from before is LOST, the calls that do not test it
 * work, and after g2_restore a frame draws and publishes again. A finite timeout ends after its
 * blanks while a long frame runs, and a raw list running freely when the screen goes and comes
 * back is LOST until g2_restore and g2_raw_begin, after which it runs again. Other arguments run
 * the handover sweep (epoch_race.c) and the hold (epoch_hold.c). */

#define PROGRAM EPOCH_PROGRAM
#define OP_FILL 0x35u
#define RASTER 1u
#define FOREVER EPOCH_FOREVER
#define EVENT_TYPE(e) ((uint32_t)(e) >> 24)
#define LENT EPOCH_LENT
#define RETURNED EPOCH_RETURNED
#define SURFACE_8BPP 0x80000003u
#define SLOT_ASSET 5u
#define SLOT_FILL 40u
#define LONG_FRAMES 40u /* long frames committed, each about 930,000 edges, until the borrow */
#define BORROWER_DELAY_MS 300u
#define BORROWER_STAY_MS 500u

static ProbeTransfer fill(uint32_t width, uint32_t height)
{
    ProbeTransfer t = {OP_FILL, 0, RASTER, 0, 0, width | height << 16, 7u, 0, 0};
    return t;
}

Cons32DeviceStatus epoch_long_part(uint32_t *fence)
{
    ProbeTransfer t = fill(1024u, 768u);

    g2_part_open();
    g2_part_add(&t);
    t.size = 1024u | 128u << 16;
    g2_part_add(&t);
    return g2_part_commit(1u, fence);
}

uint32_t epoch_graphics_event(void)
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
 * it (kernel v9 §The epoch: each rise readies every GraphicsWait sleeper), before its frame was
 * published, so the wake was the epoch's and not the publication's. */
static int32_t asleep_at_borrow(uint32_t *fence)
{
    for (uint32_t i = 0; i < LONG_FRAMES; i++) {
        OK(epoch_long_part(fence));
        uint32_t published = *FRAME_PUBLISHED;
        Cons32DeviceStatus status = g2_frame_wait(*fence, CONS32_G2_PUBLISHED, FOREVER);
        if (status == CONS32_DEVICE_CONFLICT) {
            CHECK(*FRAME_PUBLISHED == published);
            return 0;
        }
        OK(status);
    }
    return __LINE__;
}

/* A one-blank timeout on a frame of about six blanks: PENDING after that blank, not at the
 * frame's publication. */
static int32_t finite_timeout(void)
{
    ProbeTransfer t = {OP_FILL, 0, RASTER, 0, 0, 1024u | 768u << 16, 7u, 0, 0};
    uint32_t fence = 0;

    g2_part_open();
    g2_part_add(&t);
    g2_part_add(&t);
    OK(g2_part_commit(1u, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    uint32_t frame = *CONS32_VIDEO_FRAME;
    CHECK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, 16u) == CONS32_DEVICE_PENDING);
    CHECK(*CONS32_VIDEO_FRAME - frame <= 1u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* A REPEAT raw list of one fill of the asset, in raw mode. */
static Cons32DeviceStatus raw_repeat(uint32_t asset)
{
    Cons32G2Asset info;
    uint32_t words[16];
    uint32_t list[2] = {OP_FILL << 24 | SLOT_FILL, 0};
    uint32_t fence = 0;
    Cons32DeviceStatus status = g2_asset_info(asset, &info);

    memset(words, 0, sizeof(words));
    words[0] = info.vram;
    words[1] = 64u | 64u << 16;
    words[2] = 64u;
    words[3] = SURFACE_8BPP;
    status = status == CONS32_DEVICE_OK ? g2_raw_slot(SLOT_ASSET, words) : status;
    memset(words, 0, sizeof(words));
    words[1] = SLOT_ASSET;
    words[6] = 4u | 4u << 16;
    words[7] = 9u;
    status = status == CONS32_DEVICE_OK ? g2_raw_slot(SLOT_FILL, words) : status;
    status = status == CONS32_DEVICE_OK ? g2_raw_words(0, list, 2u) : status;
    return status == CONS32_DEVICE_OK ? g2_raw_commit(CONS32_G2_RAW_REPEAT, &fence) : status;
}

/* raw_lost: a raw list that runs freely while the screen is lent and back is LOST until
 * g2_restore and g2_raw_begin, after which it runs at every blank again. */
static int32_t raw_lost(uint32_t asset)
{
    OK(g2_raw_begin());
    OK(raw_repeat(asset));
    int32_t child = TaskRunWith(PROGRAM, "borrower", TASK_INTERACTIVE, 0);
    CHECK(child > 0 && epoch_graphics_event() == LENT);
    CHECK(epoch_graphics_event() == RETURNED && TaskWait(child) == 0);
    CHECK(raw_repeat(asset) == CONS32_DEVICE_LOST);
    OK(g2_restore());
    OK(g2_raw_begin());
    OK(raw_repeat(asset));
    WaitFrame();
    uint32_t started = *FRAME_STARTED;
    WaitFrame();
    WaitFrame();
    CHECK(*FRAME_STARTED - started == 2u);
    OK(g2_raw_stop());
    return 0;
}

static int32_t lent_away(uint32_t *fence)
{
    uint32_t colour = 0x123456u;

    CHECK(epoch_graphics_event() == LENT);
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

    CHECK(epoch_graphics_event() == RETURNED);
    CHECK(g2_palette_set(0, 9u, &colour, 1u) == CONS32_DEVICE_LOST);
    CHECK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER) == CONS32_DEVICE_LOST);
    OK(g2_caps(&caps));
    OK(g2_asset_info(asset, &info));
    CHECK(info.lost == 1u);
    OK(g2_restore());
    OK(g2_palette_set(0, 9u, &colour, 1u));
    uint32_t again = 0;
    OK(epoch_long_part(&again));
    OK(g2_frame_wait(again, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

static int32_t lender(void)
{
    uint32_t fence = 0, asset = 0;

    OK(g2_open(CONS32_G2_1024, 0));
    OK(g2_asset_alloc(4096u, 0, &asset));
    int32_t timed = finite_timeout();
    if (timed != 0) {
        return timed;
    }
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
    return result != 0 ? result : raw_lost(asset);
}

/* A decimal argument, 0 when absent. */
static uint32_t number(const char *text)
{
    uint32_t value = 0;

    while (text != NULL && *text >= '0' && *text <= '9') {
        value = value * 10u + (uint32_t)(*text++ - '0');
    }
    return value;
}

static int32_t run(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "race") == 0) {
        return epoch_race(argc > 2 ? number(argv[2]) : 0, argc > 3 ? number(argv[3]) : 0);
    }
    if (strcmp(mode, "hold") == 0 || strcmp(mode, "nohold") == 0) {
        return epoch_hold_lender(mode[0] == 'h');
    }
    return lender();
}

int32_t main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "borrower") == 0) {
        return borrower();
    }
    if (argc > 1 && strcmp(argv[1], "racer") == 0) {
        return epoch_racer();
    }
    if (argc > 1 && strcmp(argv[1], "drawer") == 0) {
        return epoch_drawer();
    }
    int32_t result = run(argc, argv);
    if (result != 0) {
        Print("LIBG2 epoch check %d\n", result);
        return 1;
    }
    Print("LIBG2 epoch checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
