/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* The release build of LIBG2 (spec/abi/libg2-v1.md#release-and-debug-builds), run as the boot
 * session against build/libg2-core.o: it trusts the program's commands, so a malformed one goes
 * to the device, which refuses the commit; g2_submit returns REFUSED and g2_frame_status gives
 * COMMIT_RESULT's code and the command's index in the list. The screen keeps its picture and the
 * next good submit writes every word of its part. A cycle still ends at the node bound. */

#define FOREVER 0xffffffffu
#define FRONT_INDEX() ((*GFX_STATUS >> 12) & 1u)
#define CODE_ENCODING 1u
#define CODE_DESCRIPTOR 5u
#define COMMANDS 6u

static Cons32G2Cmd cmds[COMMANDS];
static Cons32G2List list;

static void fills(void)
{
    for (uint32_t i = 0; i < COMMANDS; i++) {
        memset(&cmds[i], 0, sizeof(cmds[i]));
        cmds[i].op = CONS32_G2_OP_FILL;
        cmds[i].x = (int16_t)(20u * i);
        cmds[i].y = 100;
        cmds[i].w = 16;
        cmds[i].h = 16;
        cmds[i].color = 2u + i;
        cmds[i].next = i + 1u < COMMANDS ? &cmds[i + 1u] : NULL;
    }
    list.first = &cmds[0];
}

/* A submit the device refuses at command `index` with a code in `codes` (a bit a code), then the
 * same list mended draws and writes every word. */
static int32_t refused(uint32_t index, uint32_t codes)
{
    Cons32G2Frame frame;
    uint32_t fence = 0;

    OK(g2_frame_status(&frame));
    OK(g2_frame_wait(frame.issued, CONS32_G2_PUBLISHED, FOREVER));
    uint32_t front = FRONT_INDEX();
    CHECK(g2_submit(&list, CONS32_G2_FLIP, &fence) == CONS32_DEVICE_REFUSED && fence == 0);
    OK(g2_frame_status(&frame));
    uint32_t code = frame.refusal & 0xFFu;
    if ((frame.refusal >> 16) != index || code > 31u || (codes & (1u << code)) == 0) {
        Print("release: refusal %x, expected command %u\n", frame.refusal, index);
        return __LINE__;
    }
    CHECK(frame.passes == 0 && FRONT_INDEX() == front);
    fills();
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_status(&frame));
    CHECK(frame.refusal == 0 && frame.bank_words == COMMANDS * 16u + COMMANDS + 1u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    CHECK(FRONT_INDEX() != front);
    return 0;
}

/* release_refusal: a FILL colour above 255, an unknown op, a COPY from no asset; a hidden command
 * and a CLIP before the bad one count in its index. Fields the device never sees are trusted. */
static int32_t release_refusal(void)
{
    uint32_t fence;

    fills();
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    cmds[3].color = 256u;
    CHECK(refused(3u, 1u << CODE_ENCODING | 1u << CODE_DESCRIPTOR) == 0);
    cmds[2].op = 9u;
    CHECK(refused(2u, 1u << CODE_ENCODING) == 0);
    cmds[4].op = CONS32_G2_OP_COPY;
    cmds[4].source = 12345u;
    CHECK(refused(4u, 1u << CODE_DESCRIPTOR) == 0);
    cmds[0].mode = CONS32_G2_HIDE;
    cmds[0].color = 999u;
    cmds[1].op = CONS32_G2_OP_CLIP;
    cmds[1].w = 1024;
    cmds[1].h = 768;
    cmds[5].color = 300u;
    CHECK(refused(5u, 1u << CODE_ENCODING | 1u << CODE_DESCRIPTOR) == 0);
    cmds[2].reserved = 7u;
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* release_cycle: with no node pre-walk a cyclic list still ends, INVALID at the node bound,
 * with nothing committed, within a few blanks. */
static int32_t release_cycle(void)
{
    uint32_t fence = 0;

    fills();
    cmds[COMMANDS - 1u].next = &cmds[0];
    uint32_t sequence = *COMMIT_SEQ;
    uint32_t blank = *CONS32_VIDEO_FRAME;
    CHECK(g2_submit(&list, CONS32_G2_FLIP, &fence) == CONS32_DEVICE_INVALID);
    CHECK(*COMMIT_SEQ == sequence && fence == 0 && *CONS32_VIDEO_FRAME - blank < 60u);
    return 0;
}

int32_t main(void)
{
    int32_t result = -1;

    if (g2_open(CONS32_G2_1024, 0) == CONS32_DEVICE_OK && g2_list_init(&list) == CONS32_DEVICE_OK) {
        result = release_refusal();
    }
    if (result == 0) {
        result = release_cycle();
    }
    if (result != 0) {
        Print("LIBG2 release check %d\n", result);
    } else {
        Print("LIBG2 release checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
