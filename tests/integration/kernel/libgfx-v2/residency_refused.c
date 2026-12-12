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

int32_t residency_refused(void)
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
    PART(residency_refused());
    PART(residency_ground(0, 0, 0));
    PART(residency_sprite(0, 0, 64, 64));
    PART(residency_refused());

    /* Two blocks and two maps in one group, and the sprites' rows in the next. */
    PART(residency_ground(0, 0, 1));
    PART(residency_ground(1, 1, 1));
    PART(rows_apart(22));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 1 && frame.sprites_drawn == 22);
    PART(rows_apart(23));
    PART(residency_refused());

    PART(residency_ground(0, 0, 0));
    PART(residency_ground(1, 0, 0));
    PART(rows_apart(60));
    started = *FRAME_STARTED;
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 60 && *FRAME_STARTED == started + 2u);
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* The list of needs is full when the forty-seventh sprite is listed: BG0's block and map, and
 * forty-six rows. The row listed last lies two rows after the block, and the row nearest to it
 * three rows before the block, so the two are joined across the block, which then is part of
 * their run and is loaded with it, once. Listed beside the run, the block would be loaded twice,
 * and the scene, 78,592 bytes then, would not fit input TRAM. */
static int32_t joined_over_a_block(void)
{
    Cons32GfxFrame frame;

    PART(residency_ground(0, 2, 1));
    PART(residency_sprite(0, 8u * 253u, 1, 1));
    for (uint32_t i = 1; i < 45u; i++) {
        PART(residency_sprite(i, 8u * (528u + 2u * i), 1, 1));
    }
    PART(residency_sprite(45, 8u * 386u, 1, 1));
    PART(residency_sprite(46, 8u * 700u, 1, 1));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 47);
    PART(residency_ground(0, 0, 0));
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
 * its place, once that frame has left scene staging free. A call that is busy for want of
 * places has staged no entry of its own (spec/abi/libgfx-v3.md, item 9). */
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
    uint32_t sixteen = *FRAME_COST;
    PART(residency_shown(&frame));
    CHECK(*COMMIT_SEQ == seq + 2u);

    /* Fifteen wait, and an upload of entries 101 to 104 has an odd entry at each end: it needs
     * two places and finds one. It stages neither, so the frame it commits places the fifteen
     * and nothing of the call's own range, and costs less than the frame of sixteen. */
    for (uint32_t i = 0; i < 15u; i++) {
        OK(gfx_map_upload(0, 1u + 2u * i, entries + i, 2));
    }
    __builtin_di();
    status = gfx_map_upload(0, 101, entries, 8);
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 3u);
    OK(gfx_map_upload(0, 101, entries, 8));
    CHECK(*COMMIT_SEQ == seq + 3u && *FRAME_COST < sixteen);
    PART(residency_shown(&frame));
    CHECK(*COMMIT_SEQ == seq + 4u);
    return 0;
}

int32_t residency_refusals(void)
{
    PART(plans_refused());
    PART(joined_over_a_block());
    PART(both_parts_refused());
    PART(placement_without_interrupts());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
