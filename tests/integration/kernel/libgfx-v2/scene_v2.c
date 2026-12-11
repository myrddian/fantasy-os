/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scene.h"

/* What only the V2 driver has (Graphics V2 Stage 7, Task 8): residency, the frames a scene
 * shares with the batch, the odd map entries, and the prepared tile upload, which a machine
 * without a tile endpoint does not have. */

static uint32_t tiles[8u * 8u];
static uint16_t entries[64];

static int32_t scene_inputs(void)
{
    Cons32GfxBackground ground = {CONS32_BG_CTRL(1, 1, 0, 0, 0, 0, 0), 3, 5,
                                  {65536, 0, 0, 65536}, 0, 0};
    Cons32GfxSprite sprite = {40, 40, 0, 0, 2000, 2, 2, CONS32_GFX_SPRITE_ENABLE, 0, 1,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    for (uint32_t i = 0; i < 64u; i++) {
        tiles[i] = 0x10325476u * (i + 1u);
        entries[i] = (uint16_t)(i & 7u);
    }
    OK(gfx_scene_size(320, 240, 7));
    OK(gfx_tile_upload(0, (const uint8_t *)tiles, sizeof(tiles)));
    OK(gfx_tile_upload(2000, (const uint8_t *)tiles, 4u * 32u));
    OK(gfx_map_upload(0, 0, entries, sizeof(entries)));
    OK(gfx_scene_background(0, &ground));
    OK(gfx_scene_sprite(0, &sprite));
    return 0;
}

static int32_t cost_of_scene(uint32_t *cost)
{
    Cons32GfxFrame frame;

    PART(scene_shown());
    OK(gfx_frame_status(&frame));
    CHECK(frame.streamed == 0 && frame.cost == *FRAME_COST);
    *cost = frame.cost;
    return 0;
}

/* resident_reuse: the first frame of a scene loads a tile block, a map and a sprite's tiles,
 * and the second loads nothing, so it costs less by more than the 4,096 edges that the block's
 * 32,768 bytes alone add to the memory term. A tile upload makes the block's frame load it
 * again, and an odd map entry the map's. */
static int32_t resident_reuse(void)
{
    uint32_t first, second, third, block, map;

    PART(scene_inputs());
    PART(cost_of_scene(&first));
    PART(cost_of_scene(&second));
    PART(cost_of_scene(&third));
    CHECK(second + 4096u < first && third == second);

    OK(gfx_tile_upload(5, (const uint8_t *)tiles, 32));
    PART(cost_of_scene(&block));
    CHECK(block > second + 4096u && block < first);
    OK(gfx_map_upload(0, 1, entries, 2));
    PART(cost_of_scene(&map));
    CHECK(map > second && map < block);
    PART(cost_of_scene(&third));
    CHECK(third == second);
    return 0;
}

/* A scene joins the batch's frame: one commit and one frame for a fill and the scene. A batch
 * of more than 63 transfers lies in the scene's slots, so the submit commits it and is busy
 * until its frame is published. */
static int32_t shared_frames(void)
{
    uint32_t fence = 0, seq = *COMMIT_SEQ, started = *FRAME_STARTED;
    Cons32DeviceStatus status = CONS32_DEVICE_BUSY;

    OK(gfx_fill(10, 10, 20, 20, 4));
    OK(gfx_scene_submit(&fence));
    CHECK(*COMMIT_SEQ == seq + 1u);
    OK(gfx_scene_wait(fence));
    CHECK(*FRAME_STARTED == started + 1u);

    for (int32_t i = 0; i < 100; i++) {
        OK(gfx_fill(i, 0, 1, 1, 3));
    }
    CHECK(gfx_scene_submit(&fence) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 2u);
    for (uint32_t i = 0; i < 600u && status == CONS32_DEVICE_BUSY; i++) {
        WaitFrame();
        status = gfx_scene_submit(&fence);
    }
    CHECK(status == CONS32_DEVICE_OK && *COMMIT_SEQ == seq + 3u);
    OK(gfx_scene_wait(fence));
    return 0;
}

/* Sixteen odd map entries wait in scene staging for the next scene. The seventeenth has no
 * place there, so the driver commits a frame that only places them. */
static int32_t odd_entries(void)
{
    uint32_t seq = *COMMIT_SEQ, sent = *UPLOAD_DEST;

    /* An empty upload sends and stages nothing, at an odd entry as at an even one. */
    OK(gfx_map_upload(0, 1, entries, 0));
    OK(gfx_map_upload(0, 2, entries, 0));
    OK(gfx_tile_upload(3, (const uint8_t *)tiles, 0));
    CHECK(*UPLOAD_DEST == sent);

    for (uint32_t i = 0; i < 16u; i++) {
        OK(gfx_map_upload(0, 1u + 2u * i, entries + i, 2));
    }
    CHECK(*COMMIT_SEQ == seq);
    OK(gfx_map_upload(0, 9, entries, 2));
    CHECK(*COMMIT_SEQ == seq);
    OK(gfx_map_upload(0, 33, entries, 2));
    CHECK(*COMMIT_SEQ == seq + 1u);
    PART(scene_shown());
    CHECK(*COMMIT_SEQ == seq + 2u);
    return 0;
}

/* Sixteen staged entries and a scene of eleven loads, a tile block, a map and nine sprite runs
 * that were never loaded: 27 transfers, one more than the scene part has. The submit places the
 * entries by a frame of their own, with the loads that fit beside them, and then commits the
 * scene. With interrupts off it cannot wait for that frame: it commits it and is busy, and the
 * submit after the frame's publication commits the scene. */
static int32_t crowded_part(void)
{
    Cons32GfxSprite sprite = {0, 60, 0, 0, 0, 2, 2, CONS32_GFX_SPRITE_ENABLE, 0, 1,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    uint32_t fence = 0, seq;

    OK(gfx_tile_upload(6, (const uint8_t *)tiles, 32));
    for (uint32_t i = 0; i < 9u; i++) {
        sprite.x = 30 * (int32_t)i;
        sprite.tile = 4000u + 100u * i;
        OK(gfx_tile_upload(sprite.tile, (const uint8_t *)tiles, 4u * 32u));
        OK(gfx_scene_sprite(i, &sprite));
    }
    for (uint32_t i = 0; i < 16u; i++) {
        OK(gfx_map_upload(0, 1u + 2u * i, entries + i, 2));
    }
    seq = *COMMIT_SEQ;
    __builtin_di();
    Cons32DeviceStatus status = gfx_scene_submit(&fence);
    __builtin_ei();
    CHECK(status == CONS32_DEVICE_BUSY && *COMMIT_SEQ == seq + 1u);
    for (uint32_t i = 0; i < 600u && status == CONS32_DEVICE_BUSY; i++) {
        WaitFrame();
        status = gfx_scene_submit(&fence);
    }
    CHECK(status == CONS32_DEVICE_OK && *COMMIT_SEQ == seq + 2u);
    OK(gfx_scene_wait(fence));
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* tile_upload_prepare_v2: the sequencer has no tile endpoint, so the prepared upload is
 * unavailable, and it takes no job and commits nothing. */
static int32_t no_tile_endpoint(void)
{
    uint32_t job = 0x12345678u, seq = *COMMIT_SEQ;

    CHECK(gfx_tile_upload_prepare(0, (const uint8_t *)tiles, 32, &job) ==
          CONS32_DEVICE_FAULT_UNAVAILABLE);
    CHECK(job == 0x12345678u && *COMMIT_SEQ == seq);
    return 0;
}

int32_t scene_v2(void)
{
    uint32_t refusals = *COMMIT_REFUSALS;

    PART(resident_reuse());
    PART(shared_frames());
    PART(odd_entries());
    PART(crowded_part());
    PART(no_tile_endpoint());
    CHECK(*COMMIT_REFUSALS == refusals);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
