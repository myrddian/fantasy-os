/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "residency.h"

/* What the minimum machine refuses (Graphics V2 Stage 7, Task 9), and two paths that Task 8
 * left untested: a commit of both parts that the device refuses, and a map upload's placement
 * frame with interrupts off. */

/* Scene surface slot 16, the scene's target: word 3 holds VALID. The list bank's two gates. */
#define TARGET_WORD3 ((volatile uint32_t *)(0xF0260000u + 64u * 16u + 12u))
#define LIST_WORD(n) ((volatile uint32_t *)(0xF0264000u + 4u * (n)))
#define IS_JUMP(word) (((word) >> 24) == 0x01u)

static int32_t refused(void)
{
    uint32_t fence = 0x12345678u, seq = *COMMIT_SEQ;

    CHECK(gfx_scene_submit(&fence) == CONS32_DEVICE_NO_SPACE);
    CHECK(fence == 0x12345678u && *COMMIT_SEQ == seq);
    return 0;
}

/* `count` sprites, each on a row of the tile store that touches no other's. */
static int32_t rows_apart(uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        PART(residency_sprite(i, 4096u + 16u * i, 2, 2));
    }
    return 0;
}

/* no_space, and the other refusals of the plan: a map that map RAM cannot hold, a sprite whose
 * run is larger than input TRAM, and a streamed scene of 27 loads in its band body, where 26
 * are drawn. The number of separate runs refuses no scene: the driver lists 48 needs, so of 60
 * runs it joins the nearest ones, and it draws them by two frames. */
static int32_t plans_refused(void)
{
    Cons32GfxBackground wide = {CONS32_BG_CTRL(1, 1, 2, 2, 0, 0, 0), 0, 0,
                                {65536, 0, 0, 65536}, 0, 0};
    Cons32GfxFrame frame;
    uint32_t started;

    OK(gfx_scene_background(0, &wide));
    PART(refused());
    PART(residency_ground(0, 0, 0));
    PART(residency_sprite(0, 0, 64, 64));
    PART(refused());

    /* Two blocks and two maps in one group, and the sprites' rows in the next. */
    PART(residency_ground(0, 0, 1));
    PART(residency_ground(1, 1, 1));
    PART(rows_apart(22));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 1 && frame.sprites_drawn == 22);
    PART(rows_apart(23));
    PART(refused());

    PART(residency_ground(0, 0, 0));
    PART(residency_ground(1, 0, 0));
    PART(rows_apart(60));
    started = *FRAME_STARTED;
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 60 && *FRAME_STARTED == started + 2u);
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* A commit of the owner part and the scene part that the device refuses, which only a fault of
 * the library brings about: here the probe clears VALID in the scene's target behind the
 * driver's back. The submit reports CONS32_DEVICE_IO with both gates disarmed, so neither part
 * is carried by a later commit, and the session draws on. */
static int32_t both_parts_refused(void)
{
    Cons32GfxFrame frame;
    uint32_t fence = 0, refusals = *COMMIT_REFUSALS, valid;

    PART(residency_ground(0, 0, 1));
    PART(residency_shown(&frame));
    valid = *TARGET_WORD3;
    CHECK((valid & 0x80000000u) != 0);
    *TARGET_WORD3 = 0;
    OK(gfx_fill(1, 1, 2, 2, 3));
    CHECK(gfx_scene_submit(&fence) == CONS32_DEVICE_IO);
    CHECK(*COMMIT_REFUSALS == refusals + 1u);
    CHECK(IS_JUMP(*LIST_WORD(0)) && IS_JUMP(*LIST_WORD(512)));
    *TARGET_WORD3 = valid;

    OK(gfx_fill(1, 1, 2, 2, 3));
    PART(residency_shown(&frame));
    CHECK(*COMMIT_REFUSALS == refusals + 1u);
    return 0;
}

/* Sixteen odd map entries wait. With interrupts off the upload of one more commits the frame
 * that places them and is busy, since it cannot wait for the frame. The same upload then has
 * its place, once that frame has left scene staging free. */
static int32_t placement_without_interrupts(void)
{
    static uint16_t entries[17];
    Cons32GfxFrame frame;
    uint32_t seq;
    Cons32DeviceStatus status;

    for (uint32_t i = 0; i < 16u; i++) {
        entries[i] = (uint16_t)(i & 3u);
        OK(gfx_map_upload(0, 1u + 2u * i, entries + i, 2));
    }
    seq = *COMMIT_SEQ;
    __builtin_di();
    status = gfx_map_upload(0, 33, entries + 16, 2);
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 1u);
    OK(gfx_map_upload(0, 33, entries + 16, 2));
    CHECK(*COMMIT_SEQ == seq + 1u);
    PART(residency_shown(&frame));
    CHECK(*COMMIT_SEQ == seq + 2u);
    return 0;
}

int32_t residency_refusals(void)
{
    PART(plans_refused());
    PART(both_parts_refused());
    PART(placement_without_interrupts());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
