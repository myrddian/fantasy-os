/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's draw list and g2_submit (spec/abi/libg2-v1.md#the-draw-list), run as the boot
 * session: list_rules, list_changed, walk_bound, sixty_hertz and front_source. front_source draws
 * last, so the monitor's last frame is its picture, which the suite samples. A COPY's
 * destination is always the raster back page: a command has no destination field, so the front
 * page cannot be named as one. */

#define NODES (16384u + 1u)
#define FOREVER 0xffffffffu
#define BASE_COLOR 1u
#define MARK 0x2Au
#define STRIP 3u
#define SHIFT_X 16
#define SHIFT_Y 8

static Cons32G2Cmd nodes[NODES];
static Cons32G2Cmd cmds[230];
static Cons32G2List list;

static Cons32G2Cmd fill_cmd(int16_t x, int16_t y, int16_t w, int16_t h, uint32_t color)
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

/* cmds[0 .. count - 1] linked in order as the list. */
static void link(uint32_t count)
{
    for (uint32_t i = 0; i + 1u < count; i++) {
        cmds[i].next = &cmds[i + 1u];
    }
    cmds[count - 1u].next = NULL;
    list.first = &cmds[0];
}

/* A submit that must fail with `status` and commit nothing. */
static int32_t refused(uint32_t flags, Cons32DeviceStatus status)
{
    uint32_t sequence = *COMMIT_SEQ;
    uint32_t fence = 0;

    CHECK(g2_submit(&list, flags, &fence) == status);
    CHECK(*COMMIT_SEQ == sequence && fence == 0);
    return 0;
}

/* An EXPAND colour with bits above 16, from an asset with a 1 bpp surface. */
static int32_t expand_colour(void)
{
    uint32_t asset, fence;

    OK(g2_asset_alloc(64u, 0, &asset));
    OK(g2_asset_surface(asset, 32u, 16u, 4u, CONS32_G2_1BPP));
    cmds[3] = fill_cmd(40, 40, 32, 16, 0x20000u);
    cmds[3].op = CONS32_G2_OP_EXPAND;
    cmds[3].source = asset;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3].color = 0x1FFFFu;
    OK(g2_submit(&list, 0, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    OK(g2_asset_free(asset));
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    return 0;
}

/* A node that is not word-aligned, and one outside RAM. */
static int32_t bad_nodes(void)
{
    cmds[2].next = (Cons32G2Cmd *)((uint32_t)&cmds[3] + 2u);
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[2].next = (Cons32G2Cmd *)0xF0000000u;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[2].next = &cmds[3];
    return 0;
}

/* Text without an atlas is NO_SPACE; a bad op, mode, reserved word, size, colour, source, line point or
 * flag is INVALID. cmds[3] is the last of the list. */
static int32_t bad_commands(void)
{
    cmds[3].op = CONS32_G2_OP_TEXT;
    cmds[3].sy = 8; /* a capacity of 8 and no glyph */
    CHECK(refused(0, CONS32_DEVICE_NO_SPACE) == 0);
    cmds[3].op = 8u;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 256u);
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, -1, 8, 2u);
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    cmds[3].mode = 4u;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    cmds[3].op = CONS32_G2_OP_COPY;
    cmds[3].source = 12345u;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3].op = CONS32_G2_OP_EXPAND;
    cmds[3].source = CONS32_G2_FRONT;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    cmds[3].reserved = 1u;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 256u);
    cmds[3].op = CONS32_G2_OP_KEY;
    cmds[3].source = CONS32_G2_FRONT;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(16384, 40, 8, 8, 2u);
    cmds[3].op = CONS32_G2_OP_LINE;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, -1, 8, 0);
    cmds[3].op = CONS32_G2_OP_CLIP;
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    CHECK(refused(16u, CONS32_DEVICE_INVALID) == 0);
    CHECK(g2_submit(&list, 0, NULL) == CONS32_DEVICE_INVALID);
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    return 0;
}

/* list_rules: what a list may hold and the counts (passes.c tests the pass limits). */
static int32_t list_rules(void)
{
    Cons32G2Frame frame;
    uint32_t fence;

    OK(g2_list_init(&list));
    CHECK(g2_list_init(NULL) == CONS32_DEVICE_INVALID);
    for (uint32_t i = 0; i < 224u; i++) {
        cmds[i] = fill_cmd((int16_t)(4u * (i % 200u)), (int16_t)(i / 2u), 4, 4, i & 255u);
    }
    link(223u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_status(&frame));
    CHECK(frame.passes == 1u && frame.transfers == 223u && frame.commands == 223u);
    CHECK(frame.bank_words == 223u * 16u + 224u && fence == *COMMIT_SEQ);

    /* A hidden command and a CLIP take nothing; one the clip removes takes nothing. */
    cmds[0] = fill_cmd(0, 0, 1024, 768, BASE_COLOR);
    cmds[1] = fill_cmd(0, 0, 8, 8, 2u);
    cmds[1].mode = CONS32_G2_HIDE;
    cmds[2] = fill_cmd(10, 10, 20, 20, 0);
    cmds[2].op = CONS32_G2_OP_CLIP;
    cmds[3] = fill_cmd(40, 40, 8, 8, 2u);
    link(4u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_status(&frame));
    CHECK(frame.transfers == 1u && frame.commands == 1u && frame.passes == 1u);

    CHECK(bad_commands() == 0 && expand_colour() == 0 && bad_nodes() == 0);

    /* Raw mode owns the list bank: BUSY before any wait (Task 6's raw gate). */
    OK(g2_raw_begin());
    CHECK(refused(CONS32_G2_FLIP, CONS32_DEVICE_BUSY) == 0);
    OK(g2_raw_end());
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    return 0;
}

/* list_changed: a 2-pass list relinked into a cycle, grown, cut short or given a bad command
 * after its walk, while g2_submit waits for the first pass's slot, is INVALID when the second
 * pass is emitted again: the first pass is committed without the flip, the front page is not
 * flipped, no fence is returned and the walk ends. The next submit of a good list draws. */
#define G2_PASS 223u /* the first pass's transfers */
#define SECOND (G2_PASS + 3u)

static void to_cycle(void)
{
    cmds[SECOND - 1u].next = &cmds[G2_PASS];
}

static void grown(void)
{
    cmds[SECOND - 1u].next = &cmds[SECOND];
}

static void cut(void)
{
    cmds[G2_PASS + 1u].next = NULL;
}

static void spoiled(void)
{
    cmds[G2_PASS + 1u].op = 9u;
}

static int32_t list_changed(void)
{
    static void (*const changes[4])(void) = {to_cycle, grown, cut, spoiled};
    Cons32G2Frame frame;
    uint32_t fence;

    for (uint32_t c = 0; c < 4u; c++) {
        for (uint32_t i = 0; i <= SECOND; i++) {
            cmds[i] = fill_cmd((int16_t)(4u * (i % 200u)), 300, 4, 4, 5u);
        }
        link(SECOND);
        OK(g2_frame_status(&frame));
        OK(g2_frame_wait(frame.issued, CONS32_G2_PUBLISHED, FOREVER));
        uint32_t sequence = *COMMIT_SEQ;
        uint32_t front = *GFX_STATUS & 0x1000u;
        fence = 0;
        g2_probe_on_wait(changes[c]);
        Cons32DeviceStatus status = g2_submit(&list, CONS32_G2_FLIP, &fence);
        g2_probe_on_wait(NULL);
        CHECK(status == CONS32_DEVICE_INVALID && fence == 0 && *COMMIT_SEQ == sequence + 1u);
        OK(g2_frame_wait(sequence + 1u, CONS32_G2_PUBLISHED, FOREVER));
        CHECK((*GFX_STATUS & 0x1000u) == front);
    }
    for (uint32_t i = 0; i < 6u; i++) {
        cmds[i] = fill_cmd((int16_t)(20u * i), 300, 16, 16, 5u);
    }
    link(6u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* walk_bound: 16,384 nodes are a list, 16,385 hidden ones and a cycle of three are INVALID,
 * commit nothing and come back within a few blanks. */
static int32_t walk_bound(void)
{
    uint32_t fence;

    for (uint32_t i = 0; i < NODES; i++) {
        nodes[i] = fill_cmd(0, 0, 1, 1, 0);
        nodes[i].mode = CONS32_G2_HIDE;
        nodes[i].next = i + 1u < NODES ? &nodes[i + 1u] : NULL;
    }
    list.first = &nodes[1];
    OK(g2_submit(&list, 0, &fence));
    uint32_t blank = *CONS32_VIDEO_FRAME;
    list.first = &nodes[0];
    CHECK(refused(0, CONS32_DEVICE_INVALID) == 0);
    cmds[0] = fill_cmd(0, 0, 8, 8, 2u);
    cmds[1] = fill_cmd(8, 0, 8, 8, 2u);
    cmds[2] = fill_cmd(16, 0, 8, 8, 2u);
    link(3u);
    cmds[2].next = &cmds[0];
    CHECK(refused(CONS32_G2_FLIP, CONS32_DEVICE_INVALID) == 0);
    CHECK(*CONS32_VIDEO_FRAME - blank < 30u);
    return 0;
}

/* sixty_hertz: 60 submits of a 20-command list whose frame costs under 200,000 edges are
 * published on 60 blanks in a row, 61 counted from the blank before the first. */
static int32_t sixty_hertz(void)
{
    Cons32G2Frame frame;
    uint32_t fence = 0;

    for (uint32_t i = 0; i < 20u; i++) {
        cmds[i] = fill_cmd((int16_t)(50u * i), (int16_t)(30u * i), 40, 40, i + 1u);
    }
    link(20u);
    WaitFrame();
    uint32_t blank = *CONS32_VIDEO_FRAME;
    for (uint32_t i = 0; i < 60u; i++) {
        cmds[i % 20u].x = (int16_t)(cmds[i % 20u].x + 1);
        OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    }
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    uint32_t blanks = *CONS32_VIDEO_FRAME - blank;
    OK(g2_frame_status(&frame));
    CHECK(frame.commands == 20u && frame.transfers == 20u && frame.submit_cost < 200000u);
    if (blanks > 61u) {
        Print("sixty_hertz: 60 submits took %u blanks\n", blanks);
        return __LINE__;
    }
    return 0;
}

/* front_source: a page of BASE_COLOR with a MARK square, then a COPY of the front page moved by
 * (SHIFT_X, SHIFT_Y) over a page of STRIP: the strips it does not cover keep STRIP. */
static int32_t front_source(void)
{
    static const uint32_t rgb[4] = {0x000000u, 0x1144AAu, 0x000000u, 0x55CC22u};
    uint32_t mark_rgb = 0xEE8811u;
    uint32_t fence;

    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, rgb, 4u));
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, MARK, &mark_rgb, 1u));
    cmds[0] = fill_cmd(0, 0, 1024, 768, BASE_COLOR);
    cmds[1] = fill_cmd(200, 200, 100, 100, MARK);
    link(2u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    cmds[0] = fill_cmd(0, 0, 1024, 768, STRIP);
    cmds[1] = fill_cmd(SHIFT_X, SHIFT_Y, 1024, 768, 0);
    cmds[1].op = CONS32_G2_OP_COPY;
    cmds[1].source = CONS32_G2_FRONT;
    link(2u);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {list_rules, list_changed, walk_bound,
                                             sixty_hertz, front_source};
    int32_t result = 0;
    uint32_t test = 0;

    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK) {
        result = -1;
    }
    for (; result == 0 && test < sizeof(tests) / sizeof(tests[0]); test++) {
        result = tests[test]();
    }
    if (result != 0) {
        Print("LIBG2 list test %u check %d\n", test - 1u, result);
    } else {
        Print("LIBG2 list checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
