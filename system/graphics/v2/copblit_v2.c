/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit_v2.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

/* COPBLIT2's main: the open, the palette, the logo asset, region 1, the Copper list, the stage in
 * both pages, then a frame each vertical blank until Q or Ctrl-C. A LOST submit restores the
 * session and sends its content again. With "test N" it runs N frames and prints the frame
 * count, the blanks they took, the last frame's cost and the edges a frame spent in its submit
 * (its slot wait included) and its region write, then keeps the last frame for the test to read;
 * with "bench" it prints g2_submit's edges for
 * the frame list after the object moved, unchanged, and rebuilt (CONS32_G2_REBUILD), each
 * submitted to an idle device. */

#define CTRL_C 3

static Cons32G2List list;
static uint32_t logo_asset;

static const uint32_t palette[24] = {
    0x17122d, 0x301b47, 0xfdc799, 0xbbaddd, 0x100d22, 0x93f3f5, 0x93f3f5, 0x251b42,
    0xffe7a3, 0, 0, 0, 0, 0, 0, 0,
    0xff7d43, 0xf7c475, 0x526be0, 0x8e88ff, 0xe74472, 0xac427d, 0xa7fff2, 0x37b8b2,
};

static bool quit_requested(void)
{
    while (KeyAvail()) {
        int32_t key = GetChar();
        if (key == CTRL_C || key == 'q' || key == 'Q') {
            return true;
        }
    }
    return false;
}

/* The content a session holds, sent at the start and again after LOST and g2_restore. */
static Cons32DeviceStatus content(void)
{
    uint32_t fence = 0;
    Cons32DeviceStatus status = g2_palette_set(CONS32_G2_PALETTE_RASTER, 0, palette, 24u);

    if (status == CONS32_DEVICE_OK) {
        status = demo2_logo_asset(&logo_asset);
    }
    if (status == CONS32_DEVICE_OK) {
        status = demo2_wobble(0);
    }
    if (status == CONS32_DEVICE_OK) {
        status = demo2_copper();
    }
    for (uint32_t page = 0; page < 2u && status == CONS32_DEVICE_OK; page++) {
        demo2_stage_list(&list, logo_asset);
        status = g2_submit(&list, CONS32_G2_FLIP | CONS32_G2_REBUILD, &fence);
    }
    return status;
}

static uint32_t submit_edges, copper_edges;

/* One frame: its list submitted with the flip, then its Copper list. */
static Cons32DeviceStatus frame(uint32_t n, uint32_t flags)
{
    uint32_t fence = 0;

    demo2_frame_list(&list, logo_asset, n);
    uint32_t start = TimeEdges();
    Cons32DeviceStatus status = g2_submit(&list, CONS32_G2_FLIP | flags, &fence);
    uint32_t middle = TimeEdges();
    status = status == CONS32_DEVICE_OK ? demo2_wobble(n) : status;
    submit_edges += middle - start;
    copper_edges += TimeEdges() - middle;
    return status;
}

static uint32_t number(const char *text)
{
    uint32_t value = 0;

    while (text != NULL && *text >= '0' && *text <= '9') {
        value = value * 10u + (uint32_t)(*text++ - '0');
    }
    return value;
}

static int32_t test(uint32_t frames)
{
    Cons32G2Frame status;
    uint32_t published = *(volatile uint32_t *)0xF005C324u;
    uint32_t blank = *CONS32_VIDEO_FRAME;
    uint32_t spent = 0;

    for (uint32_t n = 1; n <= frames; n++) {
        uint32_t start = TimeEdges();
        if (frame(n, 0) != CONS32_DEVICE_OK) {
            Print("COPBLIT2: frame %u refused\n", n);
            return 1;
        }
        spent += TimeEdges() - start;
    }
    g2_frame_status(&status);
    Print("COPBLIT2 frames %u blanks %u cost %u cpu %u\n",
          *(volatile uint32_t *)0xF005C324u - published, *CONS32_VIDEO_FRAME - blank,
          status.cost, spent / frames);
    Print("COPBLIT2 submit %u region %u\n", submit_edges / frames, copper_edges / frames);
    return 0;
}

static int32_t bench(void)
{
    uint32_t edges[3];
    static const uint32_t flags[3] = {0, 0, CONS32_G2_REBUILD};

    for (uint32_t i = 0; i < 3u; i++) {
        uint32_t fence = 0;
        demo2_frame_list(&list, logo_asset, 7);
        for (uint32_t blank = 0; blank < 4u; blank++) {
            WaitFrame(); /* the frame before is published: the submit does not wait for its slot */
        }
        uint32_t start = TimeEdges();
        g2_submit(&list, CONS32_G2_FLIP | flags[i], &fence);
        edges[i] = TimeEdges() - start;
        g2_frame_wait(fence, CONS32_G2_PUBLISHED, 0xffffffffu);
    }
    Print("COPBLIT2 submit moved %u unchanged %u rebuilt %u\n", edges[0], edges[1], edges[2]);
    return 0;
}

int main(int argc, char **argv)
{
    if (g2_open(CONS32_G2_640, 0) != CONS32_DEVICE_OK) {
        Print("COPBLIT2: graphics device busy\n");
        return 1;
    }
    if (g2_list_init(&list) != CONS32_DEVICE_OK || content() != CONS32_DEVICE_OK) {
        Print("COPBLIT2: content refused\n");
        return 1;
    }
    if (argc > 1 && strcmp(argv[1], "bench") == 0) {
        frame(6, 0);
        return bench();
    }
    if (argc > 2 && strcmp(argv[1], "test") == 0) {
        int32_t result = test(number(argv[2]));
        for (;;) {
            WaitFrame();
        }
        return result;
    }
    Print("COPBLIT2. Q or Ctrl-C returns to the shell.\n");
    for (uint32_t n = 1; !quit_requested(); n++) {
        Cons32DeviceStatus status = frame(n, 0);
        if (status == CONS32_DEVICE_LOST && g2_restore() == CONS32_DEVICE_OK) {
            status = content();
        }
        if (status == CONS32_DEVICE_CONFLICT) {
            WaitFrame(); /* lent away: the lender's events say when the screen is back */
        } else if (status != CONS32_DEVICE_OK) {
            Print("COPBLIT2: frame refused %d\n", status);
            return 1;
        }
    }
    return g2_close() == CONS32_DEVICE_OK ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
