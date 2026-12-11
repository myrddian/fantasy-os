/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scene_assets.h"

/* Scenes for the minimum machine (Graphics V2 Stage 7, Task 9), twenty checkpoints in a
 * buffered 640 session, compared on the oracle sizes and on the minimum ones, 65,536 bytes of
 * input TRAM and 16,384 of map RAM, where residency is under pressure: the backdrop, BG0
 * scrolled, BG1 affine with wrap and odd map entries, as the larger program has them; two scenes
 * that alternate and cannot both stay resident; four scenes that the minimum machine streams,
 * after one with the same sprites that it keeps resident; a scene that it refuses, with a fill
 * that is still presented; thirty runs of sprite tiles that were never loaded, more than one
 * frame's transfers; a run that wraps past tile 8,191; a scene that fits the minimum machine
 * only once its input TRAM is laid out anew; and sixty separate runs, more than the driver
 * lists. */

static Cons32GfxCaps caps;

static int32_t v2(void)
{
    return caps.driver == CONS32_GFX_DRIVER_V2;
}

/* What gfx_frame_status tells of the scene just shown: only the minimum machine streams. */
static int32_t streamed_is(uint32_t streams)
{
    Cons32GfxFrame frame;

    OK(gfx_frame_status(&frame));
    CHECK(frame.streamed == (v2() && caps.tram_input == 65536u ? streams : 0u));
    return 0;
}

/* Checkpoints 5 to 8 (evict_lru): BG1 on block 1 with BG0 on block 0 and on block 2 in turn.
 * Two blocks fill the minimum machine's input TRAM, so each scene loads BG0's block in the place
 * of the other's, and BG1's stays. */
static int32_t alternating(void)
{
    OK(gfx_tile_upload(2048, (const uint8_t *)art[17], sizeof(art) - 17u * 32u));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE, 0, 0, &shrunk));
    for (uint32_t n = 0; n < 4u; n++) {
        PART(layer_set(0, BG_ON(2, 0, 2u * (n & 1u)), 5 + 40 * n, 9, NULL));
        PART(scene_show(5u + n));
        PART(streamed_is(0));
    }
    return 0;
}

/* Checkpoint 9: sixteen sprites of every priority on block 2 and a seventeenth whose run begins
 * in block 0 and ends in block 1, over BG0 alone, which every machine keeps resident.
 * Checkpoints 10 to 12 (identity_streamed): the same sprites, which no call sets again, with BG0
 * on block 0 and BG1 on block 1. The minimum machine draws them in two groups, cut at a
 * different place for each order of the layers, and each sprite's tiles lie where its own group
 * has them. Checkpoint 13: two sprites of 26 x 40 tiles between the layers, each a group of its
 * own there, so one cut falls between two sprites. */
static int32_t streamed(void)
{
    static const uint8_t order[3][2] = {{2, 3}, {3, 0}, {1, 1}};

    Cons32GfxSprite shared = {420, 60, 0, 0, 1020, 4, 4, CONS32_GFX_SPRITE_ENABLE, 0, 2,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    Cons32GfxSprite big = {300, 100, 0, 0, 2990, 26, 40, CONS32_GFX_SPRITE_ENABLE, 3, 6,
                           {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    for (uint32_t i = 0; i < 16u; i++) {
        PART(sprite_set(i, 40 + 36 * (int32_t)i, 150 + 14 * (int32_t)i, 3, (i & 3u) << 2, i & 3u));
    }
    OK(gfx_scene_sprite(16, &shared));
    PART(layer_set(0, BG_ON(2, 0, 0), 500, 250, NULL));
    PART(layer_set(1, 0, 0, 0, NULL));
    PART(scene_show(9));
    PART(streamed_is(0));
    for (uint32_t n = 0; n < 3u; n++) {
        PART(layer_set(0, BG_ON(order[n][0], 0, 0), 500 + 9 * n, 250, NULL));
        PART(layer_set(1, BG_ON(order[n][1], 1, 1) | BG_AFFINE, 0, 0, &shrunk));
        PART(scene_show(10u + n));
        PART(streamed_is(1));
    }
    PART(layer_set(0, BG_ON(2, 0, 0), 500, 250, NULL));
    PART(layer_set(1, BG_ON(3, 1, 1) | BG_AFFINE, 0, 0, &shrunk));
    OK(gfx_tile_upload(4100, (const uint8_t *)art, sizeof(art)));
    OK(gfx_scene_sprite(17, &big));
    big.x = 60;
    big.tile = 4100;
    OK(gfx_scene_sprite(18, &big));
    PART(scene_show(13));
    return streamed_is(1);
}

/* Checkpoint 14 (no_space): a map of 128 x 128 entries is 32,768 bytes, which 16,384 bytes of
 * map RAM cannot hold, so the submit is refused and nothing of the scene is drawn. The fill
 * recorded before it is presented. Every other machine draws the fill alone. */
static int32_t no_space(void)
{
    uint32_t fence = 0;

    OK(gfx_fill(250, 180, 140, 90, 0xA7));
    if (v2() && caps.tram_map < 32768u) {
        PART(layer_set(0, CONS32_BG_CTRL(1, 2, 2, 2, 0, 0, 0), 0, 0, NULL));
        IS(gfx_scene_submit(&fence), CONS32_DEVICE_NO_SPACE);
        PART(layer_set(0, BG_ON(2, 0, 0), 500, 250, NULL));
    }
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(14);
    return 0;
}

/* Checkpoint 15 (load_only_frames): thirty sprites on thirty runs of tiles that were never
 * loaded, over BG0. A scene part has 26 transfers, so the V2 driver commits a frame that only
 * loads and then the scene's frame. */
static int32_t many_loads(void)
{
    Cons32GfxSprite sprite = {0, 0, 0, 0, 0, 2, 2, CONS32_GFX_SPRITE_ENABLE, 1, 0,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    uint32_t fence = 0, started = 0;

    OK(gfx_sprites_disable(0, 128));
    PART(layer_set(1, 0, 0, 0, NULL));
    for (uint32_t i = 0; i < 30u; i++) {
        sprite.x = 20 + 60 * (int32_t)(i % 10u);
        sprite.y = 100 + 90 * (int32_t)(i / 10u);
        sprite.tile = 4200u + 24u * i;
        sprite.bank = i & 15u;
        OK(gfx_tile_upload(sprite.tile, (const uint8_t *)art[2u + i], 4u * 32u));
        OK(gfx_scene_sprite(i, &sprite));
    }
    if (v2()) {
        started = *V2_FRAME_STARTED;
    }
    OK(gfx_scene_submit(&fence));
    OK(gfx_scene_wait(fence));
    CHECK(!v2() || *V2_FRAME_STARTED == started + 2u);
    (void)gfx_checkpoint(15);
    return streamed_is(0);
}

/* Checkpoint 16 (sprite_run_wraps): four sprites of 2 x 2 tiles from tile 8,190, whose run ends
 * on tiles 0 and 1, with every flip. */
static int32_t wrapped(void)
{
    Cons32GfxSprite sprite = {0, 300, 0, 0, 8190, 2, 2, CONS32_GFX_SPRITE_ENABLE, 1, 3,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_sprites_disable(0, 128));
    OK(gfx_tile_upload(8190, (const uint8_t *)art[5], 64));
    for (uint32_t i = 0; i < 4u; i++) {
        sprite.x = 100 + 110 * (int32_t)i;
        sprite.flags = CONS32_GFX_SPRITE_ENABLE | i << 2;
        OK(gfx_scene_sprite(i, &sprite));
    }
    PART(scene_show(16));
    return streamed_is(0);
}

/* Checkpoints 17 to 19: both blocks, which fill the minimum machine's input TRAM; then two
 * sprites alone, on a row of tiles each; then the second of them with BG0 on block 2 and a
 * sprite of 22 x 46 tiles, whose run is 127 rows. The three are 65,536 bytes together, but the
 * kept row lies where neither of the others has room beside it: the driver lays TRAM out anew. */
static int32_t relaid(void)
{
    Cons32GfxSprite small = {60, 60, 0, 0, 5000, 2, 2, CONS32_GFX_SPRITE_ENABLE, 0, 4,
                             {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    Cons32GfxSprite large = {200, 40, 0, 0, 6000, 22, 46, CONS32_GFX_SPRITE_ENABLE, 1, 9,
                             {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_sprites_disable(0, 128));
    OK(gfx_tile_upload(5000, (const uint8_t *)art[20], 4u * 32u));
    OK(gfx_tile_upload(5016, (const uint8_t *)art[24], 4u * 32u));
    OK(gfx_tile_upload(6000, (const uint8_t *)art, sizeof(art)));
    PART(layer_set(0, BG_ON(2, 0, 0), 31, 17, NULL));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE, 0, 0, &shrunk));
    PART(scene_show(17));

    PART(layer_set(0, 0, 0, 0, NULL));
    PART(layer_set(1, 0, 0, 0, NULL));
    OK(gfx_scene_sprite(0, &small));
    small.x = 120;
    small.tile = 5016;
    OK(gfx_scene_sprite(1, &small));
    PART(scene_show(18));

    OK(gfx_sprites_disable(0, 1));
    PART(layer_set(0, BG_ON(2, 0, 2), 3, 40, NULL));
    OK(gfx_scene_sprite(2, &large));
    PART(scene_show(19));
    return streamed_is(0);
}

/* Checkpoint 20: sixty sprites on sixty rows of tiles, none next to another, over BG0. The V2
 * driver lists 48 needs: it joins the nearest rows into longer runs, and loads them by two
 * frames. */
static int32_t many_runs(void)
{
    Cons32GfxSprite sprite = {0, 0, 0, 0, 0, 2, 2, CONS32_GFX_SPRITE_ENABLE, 1, 0,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_sprites_disable(0, 128));
    for (uint32_t i = 0; i < 60u; i++) {
        sprite.x = 15 + 50 * (int32_t)(i % 12u);
        sprite.y = 60 + 80 * (int32_t)(i / 12u);
        sprite.tile = 6800u + 16u * i;
        sprite.bank = i & 15u;
        sprite.flags = CONS32_GFX_SPRITE_ENABLE | (i & 3u) << 2;
        OK(gfx_tile_upload(sprite.tile, (const uint8_t *)art[i], 4u * 32u));
        OK(gfx_scene_sprite(i, &sprite));
    }
    PART(scene_show(20));
    return streamed_is(0);
}

static int32_t session(void)
{
    PART(scene_session());
    OK(gfx_caps(&caps));
    PART(layers());
    PART(odd_entries(4));
    PART(alternating());
    PART(streamed());
    PART(no_space());
    PART(many_loads());
    PART(wrapped());
    PART(relaid());
    PART(many_runs());
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[1])(void) = {session};

    return identity_run("scene_small", tests, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
