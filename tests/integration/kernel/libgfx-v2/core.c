/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "core.h"

/* The V2 driver's core on a Graphics V2 machine, below any session: the working set's layout,
 * the commit span, the gates and their record (spec/abi/libgfx-v3-frames.md). The tests share
 * one device, so each later one measures from the counters it finds. */

static int32_t set_layout(void)
{
    gfx2_set_init();
    CHECK(LIST[0] == JUMP_512 && LIST[1] == JUMP_512);
    CHECK(LIST[512] == JUMP_1023 && LIST[513] == JUMP_1023 && LIST[1023] == 0);
    CHECK(SLOT(0)[0] == 0x00000000u && SLOT(0)[1] == 0x000C0000u);
    CHECK(SLOT(0)[2] == 0x00180000u && SLOT(0)[3] == 0x001CB000u);
    CHECK(SLOT(0)[4] == 0x01E00280u && SLOT(0)[5] == 3u);
    for (uint32_t i = 0; i < 16u; i++) {
        CHECK(SLOT(255)[i] == 0);
        CHECK(i < 6u || SLOT(0)[i] == 0);
    }
    CHECK(*COMMIT_SEQ == 0 && *GFX_CONTROL == 1u);
    return 0;
}

static int32_t commit_once(void)
{
    uint32_t stamp = 0;

    core_fill(GFX2_PART_OWNER, 0, 1, MODE_REPLACE);
    WaitFrame();
    OK(gfx2_commit_start(GFX2_PART_OWNER, 0, &stamp));
    CHECK(stamp == 1u && *COMMIT_SEQ == 1u && *GFX_CONTROL == 3u);
    CHECK(LIST[0] == FENCE && SLOT(255)[0] == 1u && SLOT(255)[1] == 1u);
    CHECK(gfx2_commit_settle() == CONS32_DEVICE_PENDING);
    OK(core_settle());
    CHECK(*GFX_CONTROL == 2u && !gfx2_started(stamp));
    OK(core_started(stamp));
    CHECK(*GFX_CONTROL == 3u && *FRAME_STARTED == 1u && *FRAME_COMMIT == 1u);
    core_frames(60);
    CHECK(*FRAME_STARTED == 1u && *FRAME_PUBLISHED == 1u && gfx2_published(stamp));
    return 0;
}

/* Either session's commit span disarms a part whose frame has started (ruling L14). */
static int32_t disarm_after_start(void)
{
    uint32_t stamp = 0, seq = *COMMIT_SEQ;

    CHECK(LIST[0] == FENCE && SLOT(255)[0] == 1u);
    core_empty(GFX2_PART_SCENE);
    OK(gfx2_commit(GFX2_PART_SCENE, 0, &stamp));
    CHECK(LIST[0] == JUMP_512 && SLOT(255)[0] == 0);
    CHECK(LIST[512] == FENCE && SLOT(255)[2] == 1u && SLOT(255)[3] == seq + 1u);
    CHECK(stamp == seq + 1u && *COMMIT_SEQ == seq + 1u);
    OK(core_started(stamp));

    seq = *COMMIT_SEQ;
    OK(gfx2_commit(GFX2_PART_OWNER, 0, &stamp));
    CHECK(LIST[512] == JUMP_1023 && SLOT(255)[2] == 0);
    CHECK(LIST[0] == FENCE && SLOT(255)[0] == 1u && SLOT(255)[1] == seq + 1u);
    CHECK(stamp == seq + 1u);
    return core_started(stamp);
}

/* An XOR drawn once is applied once: the frame does not start again in 60 blanks, and the page
 * it drew, shown by a second frame that only flips, holds FF at checkpoint 1. */
static int32_t xor_once(void)
{
    uint32_t stamp = 0, started = *FRAME_STARTED;

    core_fill(GFX2_PART_OWNER, 16, 0xFFu, MODE_XOR);
    OK(gfx2_commit(GFX2_PART_OWNER, 0, &stamp));
    OK(core_started(stamp));
    core_frames(60);
    CHECK(*FRAME_STARTED == started + 1u);

    core_empty(GFX2_PART_OWNER);
    OK(gfx2_commit(GFX2_PART_OWNER, 1, &stamp));
    CHECK((SLOT(0)[5] & 0x10u) != 0);
    OK(gfx2_wait(stamp, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    CHECK(*FRAME_STARTED == started + 2u);
    gfx_checkpoint(1);
    return 0;
}

/* Two commits inside one frame interval run as one frame that carries both parts. */
static int32_t merge_before_start(void)
{
    uint32_t owner = 0, scene = 0;

    core_fill(GFX2_PART_OWNER, 32, 2, MODE_REPLACE);
    core_fill(GFX2_PART_SCENE, 48, 3, MODE_REPLACE);
    WaitFrame();
    uint32_t seq = *COMMIT_SEQ, started = *FRAME_STARTED;
    OK(gfx2_commit(GFX2_PART_OWNER, 1, &owner));
    OK(gfx2_commit(GFX2_PART_SCENE, 0, &scene));
    CHECK(*COMMIT_SEQ == seq + 2u && *FRAME_STARTED == started);
    CHECK(owner == seq + 1u && scene == seq + 2u);
    CHECK(SLOT(255)[0] == 1u && SLOT(255)[1] == seq + 1u && SLOT(255)[3] == seq + 2u);
    CHECK(!gfx2_started(owner) && !gfx2_started(scene));
    OK(gfx2_wait(scene, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    CHECK(*FRAME_STARTED == started + 1u && *FRAME_COMMIT == seq + 2u);
    CHECK(gfx2_published(owner));
    gfx_checkpoint(2);
    return 0;
}

static int32_t refused_is_io(void)
{
    uint32_t stamp = 0, seq = *COMMIT_SEQ, started = *FRAME_STARTED;

    CHECK(*COMMIT_REFUSALS == 0);
    LIST[1] = 0x41000000u;
    CHECK(gfx2_commit(GFX2_PART_OWNER, 1, &stamp) == CONS32_DEVICE_IO);
    CHECK(*COMMIT_REFUSALS == 1u && *COMMIT_SEQ == seq + 1u && stamp == seq + 1u);
    CHECK(LIST[0] == JUMP_512 && SLOT(255)[0] == 0 && (SLOT(0)[5] & 0x10u) == 0);
    CHECK(gfx2_wait(stamp, CONS32_GFX_FRAME_STARTED, 0) == CONS32_DEVICE_CONFLICT);
    core_frames(2);
    CHECK(*FRAME_STARTED == started && (*GFX_CONTROL & 1u) != 0);
    core_empty(GFX2_PART_OWNER);
    return 0;
}

/* With interrupts off an open copy window is BUSY and changes nothing. With no window open the
 * commit is made and its window polled to the end. */
static int32_t busy_without_sleep(void)
{
    uint32_t first = 0, second = 0;

    WaitFrame();
    OK(gfx2_commit_start(GFX2_PART_OWNER, 0, &first));
    uint32_t seq = *COMMIT_SEQ;
    __builtin_di();
    int32_t status = gfx2_commit(GFX2_PART_OWNER, 0, &second);
    uint32_t after = *COMMIT_SEQ;
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_BUSY && after == seq && second == 0);
    OK(core_settle());
    OK(core_started(first));

    __builtin_di();
    status = gfx2_commit(GFX2_PART_SCENE, 0, &second);
    uint32_t control = *GFX_CONTROL;
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_OK && second == seq + 1u && control == 2u);
    return core_started(second);
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {set_layout, commit_once, disarm_after_start,
                                             xor_once, merge_before_start, refused_is_io,
                                             busy_without_sleep, core_frame_calls};

    int32_t result = core_begin();
    for (uint32_t i = 0; result == 0 && i < sizeof(tests) / sizeof(tests[0]); i++) {
        result = tests[i]();
        if (result) {
            Print("LIBGFX V2 core test %u check %d\n", i, result);
        }
    }
    if (result == 0) {
        Print("LIBGFX V2 core checks passed\n");
    }
    /* The task keeps the graphics claim and never ends: until Stage 8 the kernel's release
     * writes a V1 Blitter register, which a V2 machine does not have. */
    for (;;) {
        while ((*CONS32_MAILBOX_STATUS & 1u) != 0) {
            (void)*CONS32_MAILBOX_RECEIVE; /* a failed run still takes the checkpoint answers */
        }
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
