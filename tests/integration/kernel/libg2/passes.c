/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "passes.h"

#include <string.h>

/* LIBG2's passes and submit flags (spec/abi/libg2-v1.md#passes, #frames-fences-and-waits), run as
 * the boot session: whole_or_nothing, pass_limits, submit_irq_off and submit_wait here, and
 * incremental.c's incremental, history_free and shadow_invalidated. */

#define FRONT_INDEX() ((*GFX_STATUS >> 12) & 1u)
#define ASSETS 14u

Cons32G2Cmd pool[POOL];
Cons32G2List list;

Cons32G2Cmd fill_cmd(int16_t x, int16_t y, int16_t w, int16_t h, uint32_t color)
{
    Cons32G2Cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.op = CONS32_G2_OP_FILL;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.color = color;
    return cmd;
}

void link(uint32_t count)
{
    for (uint32_t i = 0; i + 1u < count; i++) {
        pool[i].next = &pool[i + 1u];
    }
    pool[count - 1u].next = NULL;
    list.first = &pool[0];
}

void fills(uint32_t count, int16_t size)
{
    for (uint32_t i = 0; i < count; i++) {
        pool[i] = fill_cmd((int16_t)(8u * (i % 120u)), (int16_t)(8u * ((i / 120u) % 90u)), size,
                           size, 1u + i % 200u);
    }
    link(count);
}

bool published(uint32_t fence)
{
    return (int32_t)(*FRAME_PUBLISHED - fence) >= 0;
}

uint32_t bank_words(void)
{
    Cons32G2Frame frame;

    return g2_frame_status(&frame) == CONS32_DEVICE_OK ? frame.bank_words : 0xffffffffu;
}

/* A measure of `count` fills of `size` pixels. */
static Cons32DeviceStatus measured(uint32_t count, int16_t size, Cons32G2Measure *out)
{
    fills(count, size);
    return g2_list_measure(&list, out);
}

/* whole_or_nothing: 300 fills take 2 passes; the raster front index changes once, at the second
 * publication, and stays as it was while only the first is published. The second pass begins
 * with a page fill, so it runs for several frames after the first is published. */
static int32_t whole_or_nothing(void)
{
    Cons32G2Measure m;
    uint32_t fence, between = 0;

    fills(300u, 4);
    pool[223] = fill_cmd(0, 0, 1024, 768, 9u);
    link(300u);
    OK(g2_list_measure(&list, &m));
    CHECK(m.passes == 2u && m.commands == 300u && m.transfers == 300u);
    uint32_t front = FRONT_INDEX();
    uint32_t sequence = *COMMIT_SEQ;
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    CHECK(fence == sequence + 2u && *COMMIT_SEQ == sequence + 2u);
    while (!published(fence)) {
        uint32_t seen = *FRAME_PUBLISHED;
        uint32_t index = FRONT_INDEX();
        if (seen == fence - 1u && *FRAME_PUBLISHED == seen) {
            CHECK(index == front);
            between++;
        }
    }
    CHECK(between != 0 && FRONT_INDEX() != front);
    return 0;
}

/* Allocates `count` 8 x 8 assets with 8 bpp surfaces. */
static int32_t assets_take(uint32_t *assets, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        OK(g2_asset_alloc(64u, 0, &assets[i]));
        OK(g2_asset_surface(assets[i], 8u, 8u, 8u, CONS32_G2_8BPP));
    }
    return 0;
}

static int32_t assets_free(const uint32_t *assets, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        OK(g2_asset_free(assets[i]));
    }
    return 0;
}

/* `count` copies, each from its own asset. */
static int32_t copies_measure(const uint32_t *assets, uint32_t count, uint32_t *passes)
{
    Cons32G2Measure m;

    for (uint32_t i = 0; i < count; i++) {
        pool[i] = fill_cmd((int16_t)(10u * i), 400, 8, 8, 0);
        pool[i].op = CONS32_G2_OP_COPY;
        pool[i].source = assets[i];
    }
    link(count);
    OK(g2_list_measure(&list, &m));
    *passes = m.passes;
    return 0;
}

/* The page fill that first makes a second pass: what is before it fits 8,000,000 edges and it
 * does not. */
static int32_t cost_limit(void)
{
    Cons32G2Measure one, before, m;

    OK(measured(1u, 1024, &one));
    uint32_t fill_cost = one.cost - FULL_FIXED;
    for (uint32_t count = 2u; count < 40u; count++) {
        OK(measured(count, 1024, &m));
        if (m.passes == 2u) {
            OK(measured(count - 1u, 1024, &before));
            CHECK(before.passes == 1u && before.cost <= PART_COST);
            CHECK(before.cost + fill_cost > PART_COST);
            return 0;
        }
    }
    return __LINE__;
}

/* pass_limits: 223 transfers, 13 surfaces and 8,000,000 edges a pass, 8 passes a list. */
static int32_t pass_limits(void)
{
    uint32_t assets[ASSETS], passes;
    Cons32G2Measure m;
    uint32_t fence = 0;

    OK(measured(224u, 4, &m));
    CHECK(m.passes == 2u && m.transfers == 224u);
    OK(measured(223u, 4, &m));
    CHECK(m.passes == 1u && m.transfers == 223u && m.commands == 223u);
    CHECK(assets_take(assets, ASSETS) == 0);
    CHECK(copies_measure(assets, ASSETS - 1u, &passes) == 0 && passes == 1u);
    CHECK(copies_measure(assets, ASSETS, &passes) == 0 && passes == 2u);
    CHECK(assets_free(assets, ASSETS) == 0);
    CHECK(cost_limit() == 0);
    OK(measured(1784u, 1, &m));
    CHECK(m.passes == 8u && m.transfers == 1784u);
    CHECK(measured(1785u, 1, &m) == CONS32_DEVICE_NO_SPACE);
    uint32_t sequence = *COMMIT_SEQ;
    CHECK(g2_submit(&list, CONS32_G2_FLIP, &fence) == CONS32_DEVICE_NO_SPACE);
    CHECK(*COMMIT_SEQ == sequence && fence == 0);
    return 0;
}

/* One flag set's three results: a single-pass submit whose predecessor has started is OK, one
 * whose predecessor is pending is BUSY, and a 2-pass list is BUSY; a BUSY commits nothing. With
 * `off` the calls are made with interrupts off. */
static int32_t no_sleep(uint32_t flags, bool off)
{
    uint32_t running, pending, fence = 0;

    fills(5u, 8);
    OK(g2_submit(&list, CONS32_G2_FLIP, &pending));
    OK(g2_frame_wait(pending, CONS32_G2_STARTED, FOREVER));
    if (off) {
        __builtin_di();
    }
    Cons32DeviceStatus started = g2_submit(&list, flags, &fence);
    __builtin_ei();
    OK(started);
    pool[0] = fill_cmd(0, 0, 1024, 768, 3u);
    pool[1] = fill_cmd(0, 0, 1024, 768, 4u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &running));
    OK(g2_submit(&list, CONS32_G2_FLIP, &pending));
    uint32_t sequence = *COMMIT_SEQ;
    fence = 0;
    if (off) {
        __builtin_di();
    }
    Cons32DeviceStatus waiting = g2_submit(&list, flags, &fence);
    Cons32DeviceStatus waits = g2_submit(&list, flags | CONS32_G2_WAIT, &fence);
    __builtin_ei();
    CHECK(waiting == CONS32_DEVICE_BUSY && waits == CONS32_DEVICE_BUSY);
    CHECK(*COMMIT_SEQ == sequence && fence == 0);
    OK(g2_frame_wait(pending, CONS32_G2_STARTED, FOREVER));
    fills(230u, 2);
    if (off) {
        __builtin_di();
    }
    Cons32DeviceStatus two = g2_submit(&list, flags, &fence);
    __builtin_ei();
    CHECK(two == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence && fence == 0);
    OK(g2_frame_wait(pending, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* submit_irq_off: with interrupts off, and with CONS32_G2_NOWAIT with them on. */
static int32_t submit_irq_off(void)
{
    int32_t result = no_sleep(CONS32_G2_FLIP, true);

    return result != 0 ? result : no_sleep(CONS32_G2_FLIP | CONS32_G2_NOWAIT, false);
}

/* submit_wait: with CONS32_G2_WAIT each call returns once its frame is published, so a loop of
 * 30 submits runs at 30 Hz: two blanks a submit. */
static int32_t submit_wait(void)
{
    uint32_t fence;

    fills(5u, 8);
    WaitFrame();
    uint32_t blank = *CONS32_VIDEO_FRAME;
    for (uint32_t i = 0; i < 30u; i++) {
        pool[i % 5u].x = (int16_t)(pool[i % 5u].x + 1);
        OK(g2_submit(&list, CONS32_G2_FLIP | CONS32_G2_WAIT, &fence));
        CHECK(published(fence));
    }
    uint32_t blanks = *CONS32_VIDEO_FRAME - blank;
    if (blanks < 59u || blanks > 62u) {
        Print("submit_wait: 30 submits took %u blanks\n", blanks);
        return __LINE__;
    }
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {whole_or_nothing, pass_limits, incremental,
                                             history_free, shadow_invalidated, submit_irq_off,
                                             submit_wait};
    int32_t result = 0;
    uint32_t test = 0;

    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK ||
        g2_list_init(&list) != CONS32_DEVICE_OK) {
        result = -1;
    }
    for (; result == 0 && test < sizeof(tests) / sizeof(tests[0]); test++) {
        result = tests[test]();
    }
    if (result != 0) {
        Print("LIBG2 passes test %u check %d\n", test - 1u, result);
    } else {
        Print("LIBG2 passes checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
