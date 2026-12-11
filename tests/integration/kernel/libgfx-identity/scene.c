/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scene_assets.h"

/* identity_scene (Graphics V2 Stage 7, Task 8), seventeen checkpoints in a buffered 640 session
 * whose raster shows the scene through a key colour: the backdrop alone; BG0 with scroll; BG1
 * affine with wrap; both layers in four priority orders with sprites of every priority; 128
 * sprites with flips, of which the budget drops 32; affine sprites; a 320 x 240 scene in a
 * window; a scene and a present recorded in that order; gfx_sprites_disable; map uploads that
 * start and end on odd entries; a scene whose loads and staged entries are more than a frame's
 * transfers, with a sprite whose tiles wrap past tile 8,191; an odd entry left staged at a
 * close; and a scene shown again after a batch of more than 63 transfers and after its sprites'
 * tiles have moved in TRAM. The V1 scene engine renders the registers; the V2 driver builds a
 * list from its scene record. */

#define BG_ON(priority, width, block) CONS32_BG_CTRL(1, priority, width, 0, block, 0, 0)
#define BG_AFFINE 0x1000u
#define BG_WRAP 0x2000u

static const Cons32GfxMatrix turned = {0xC000, 0x5000, -0x5000, 0xC000};
static const Cons32GfxMatrix shrunk = {0x28000, 0x4000, -0x4000, 0x28000};

/* The raster, on both pages: the key colour with bars of other colours over it, which cover the
 * scene where they lie. */
static int32_t raster(void)
{
    for (uint32_t page = 0; page < 2u; page++) {
        OK(gfx_fill(0, 0, 640, 480, KEY));
        for (int32_t i = 0; i < 8; i++) {
            OK(gfx_fill(80 * i + 10, 0, 12, 480, 0x20u + 9u * (uint32_t)i));
            OK(gfx_fill(0, 60 * i + 20, 640, 3, 0x90u + 5u * (uint32_t)i));
        }
        OK(gfx_present(NULL));
    }
    return 0;
}

static int32_t whole_screen(void)
{
    Cons32GfxComposition whole = {1, 0, 0, {0, 0, 640, 480}, KEY};

    OK(gfx_scene_compose(&whole));
    return 0;
}

/* Checkpoints 1 to 3. */
static int32_t layers(void)
{
    OK(gfx_scene_size(640, 480, 0x53));
    PART(whole_screen());
    PART(scene_show(1));
    PART(layer_set(0, BG_ON(2, 0, 0), 13, 7, NULL));
    PART(scene_show(2));
    PART(layer_set(0, 0, 0, 0, NULL));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE | BG_WRAP, 0, 0, &turned));
    return scene_show(3);
}

/* Checkpoints 4 to 7: BG0 scrolled and BG1 affine without wrap, so the backdrop shows around it,
 * with BG0 above BG1, below it, and at one priority with it twice, eight sprites of every
 * priority across both, and one that shares tiles with BG1. */
static int32_t priorities(void)
{
    static const uint8_t order[4][2] = {{3, 0}, {0, 3}, {1, 1}, {2, 1}};

    Cons32GfxSprite shared = {420, 60, 0, 0, 1020, 4, 4, CONS32_GFX_SPRITE_ENABLE, 3, 2,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    for (uint32_t i = 0; i < 8u; i++) {
        PART(sprite_set(i, 150 + 45 * (int32_t)i, 170 + 12 * (int32_t)i, 6, (i & 3u) << 2, i & 3u));
    }
    /* A sprite whose run begins four tiles before BG1's block and ends inside it. */
    OK(gfx_scene_sprite(8, &shared));
    for (uint32_t n = 0; n < 4u; n++) {
        PART(layer_set(0, BG_ON(order[n][0], 0, 0), 500 + 9 * n, 250, NULL));
        PART(layer_set(1, BG_ON(order[n][1], 1, 1) | BG_AFFINE, 0, 0, &shrunk));
        PART(scene_show(4u + n));
    }
    return 0;
}

/* Checkpoint 8: 128 sprites of 64 x 64 with every flip, some cut by the viewport. The budget
 * accepts the first of them in index order and drops the rest. Checkpoint 9: six affine
 * sprites, turned by a sixteenth of a turn each, in boxes that gfx_sprite_box gives. */
static int32_t sprites(void)
{
    for (uint32_t i = 0; i < 128u; i++) {
        int32_t x = -20 + 41 * (int32_t)(i % 16u);
        int32_t y = -10 + 58 * (int32_t)(i / 16u);
        PART(sprite_set(i, x, y, 8, (i & 3u) << 2, (i / 3u) & 3u));
    }
    PART(scene_show(8));

    OK(gfx_sprites_disable(0, 128));
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t turn = 4096 * (int32_t)(i + 1u);
        Cons32GfxSprite sprite = {90 + 95 * (int32_t)i, 200, 20, 20, SPRITE_TILE + i, 5, 5,
                                  CONS32_GFX_SPRITE_ENABLE | CONS32_GFX_SPRITE_AFFINE, i & 3u,
                                  i + 2u, {0, 0, 0, 0}, {0, 0, 0, 0}};
        sprite.matrix.pa = gfx_cos(turn) / 2;
        sprite.matrix.pb = -gfx_sin(turn) / 2;
        sprite.matrix.pc = gfx_sin(turn) / 2;
        sprite.matrix.pd = gfx_cos(turn) / 2;
        OK(gfx_sprite_box(&sprite.matrix, 40, 40, 20, 20, &sprite.box));
        OK(gfx_scene_sprite(i, &sprite));
    }
    return scene_show(9);
}

/* Checkpoint 10: a scene of 320 x 240 that gfx_scene_compose places in a window, cut by its
 * clip. Checkpoint 11: the whole screen again, with a scene and then a present, neither waited
 * for before the other. Checkpoint 12: the first 64 of 128 sprites disabled. */
static int32_t placed(void)
{
    Cons32GfxComposition window = {1, 100, 60, {120, 80, 200, 150}, KEY};
    uint32_t fence = 0;

    OK(gfx_scene_size(320, 240, 0x2E));
    OK(gfx_scene_compose(&window));
    PART(scene_show(10));

    OK(gfx_scene_size(640, 480, 0x61));
    PART(whole_screen());
    PART(layer_set(0, BG_ON(2, 0, 0), 77, 300, NULL));
    OK(gfx_fill(200, 100, 240, 40, 0xC3));
    OK(gfx_fill(220, 110, 200, 20, KEY));
    OK(gfx_scene_submit(&fence));
    OK(gfx_present(NULL));
    OK(gfx_scene_wait(fence));
    (void)gfx_checkpoint(11);

    for (uint32_t i = 0; i < 128u; i++) {
        PART(sprite_set(i, 5 * (int32_t)i, 3 * (int32_t)i + 20, 3, (i & 3u) << 2, i & 3u));
    }
    OK(gfx_sprites_disable(0, 64));
    return scene_show(12);
}

/* Checkpoint 13: map entries 1 to 4, an odd start and an even end, then twenty single entries
 * at odd places, which is more than the V2 driver stages at once. One of them is written twice,
 * and whole words are then written over the last two, which the driver still has staged. */
static int32_t odd_entries(void)
{
    static const uint16_t four[4] = {0x1003, 0x2407, 0x3809, 0x4C0B};
    uint16_t entry;

    OK(gfx_sprites_disable(0, 128));
    PART(layer_set(1, 0, 0, 0, NULL));
    PART(layer_set(0, BG_ON(2, 0, 0), 0, 0, NULL));
    OK(gfx_map_upload(0, 1, four, sizeof(four)));
    for (uint32_t i = 0; i < 20u; i++) {
        entry = (uint16_t)(0x5001u + 3u * i);
        OK(gfx_map_upload(0, 33u + 2u * i, &entry, 2));
    }
    entry = 0x7002;
    OK(gfx_map_upload(0, 35, &entry, 2));
    OK(gfx_map_upload(0, 68, four, sizeof(four)));
    return scene_show(13);
}

/* Checkpoint 14: both blocks and both maps written anew, seven sprites on runs that were never
 * loaded and an eighth whose 2 x 2 tiles run from 8,190 to 8,193 modulo 8,192, with sixteen odd
 * map entries staged: more transfers than the V2 driver's scene part has, so it places the
 * entries by a frame of their own first. */
static int32_t crowded(void)
{
    Cons32GfxSprite sprite = {0, 300, 0, 0, 0, 2, 2, CONS32_GFX_SPRITE_ENABLE, 3, 0,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    uint16_t entry;

    OK(gfx_tile_upload(7, (const uint8_t *)art[3], 32));
    OK(gfx_tile_upload(1030, (const uint8_t *)art[4], 32));
    OK(gfx_tile_upload(8190, (const uint8_t *)art[5], 64));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE, 0, 0, &shrunk));
    OK(gfx_map_upload(1, 6, cells, 8));
    for (uint32_t i = 0; i < 8u; i++) {
        sprite.x = 40 + 70 * (int32_t)i;
        sprite.tile = i == 7u ? 8190u : 4000u + 100u * i;
        sprite.bank = i + 1u;
        if (i != 7u) {
            OK(gfx_tile_upload(sprite.tile, (const uint8_t *)art[10u + 4u * i], 4u * 32u));
        }
        OK(gfx_scene_sprite(i, &sprite));
    }
    for (uint32_t i = 0; i < 16u; i++) {
        entry = (uint16_t)(0x3004u + 5u * i);
        OK(gfx_map_upload(0, 101u + 2u * i, &entry, 2));
    }
    return scene_show(14);
}

/* Checkpoint 15: an odd entry uploaded and the session closed with no scene after it. The next
 * session's scene has it: the map store keeps its contents, as V1's maps do. The new session
 * sets every scene value it uses, since only V1's registers outlive a session. */
static int32_t kept_at_close(void)
{
    uint16_t entry = 0x9005;

    OK(gfx_map_upload(0, 3, &entry, 2));
    OK(gfx_close());
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    PART(raster());
    OK(gfx_scene_size(640, 480, 0x44));
    PART(whole_screen());
    OK(gfx_sprites_disable(0, 128));
    PART(layer_set(1, 0, 0, 0, NULL));
    PART(layer_set(0, BG_ON(2, 0, 0), 0, 0, NULL));
    return scene_show(15);
}

/* Checkpoint 16: four sprites shown, then 70 fills that repaint a bar in its own colour, and the
 * same scene again. The V2 batch takes the sprites' descriptor slots for its transfers past the
 * 63rd, so the driver must write the sprites again though no call has changed them. The driver
 * writes a sprite's slot only when it must, and these are the two cases beside a changed sprite. */
static int32_t slots_reused(void)
{
    uint32_t fence = 0;

    for (uint32_t i = 0; i < 4u; i++) {
        PART(sprite_set(i, 100 + 90 * (int32_t)i, 150, 5, (i & 3u) << 2, 1));
    }
    OK(gfx_scene_submit(&fence));
    OK(gfx_scene_wait(fence));
    for (int32_t i = 0; i < 70; i++) {
        OK(gfx_fill(10, 6 * i, 12, 6, 0x20));
    }
    OK(gfx_flush(0, &fence));
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    PART(scene_show(16));

    /* Checkpoint 17: the four sprites' tiles are written again, so the V2 driver loads them
     * anew, and a sprite that it places before them takes their place in TRAM. Their tile bases
     * change though no call has changed the sprites. */
    Cons32GfxSprite first = {500, 300, 0, 0, 5000, 2, 2, CONS32_GFX_SPRITE_ENABLE, 3, 4,
                             {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    OK(gfx_tile_upload(SPRITE_TILE, (const uint8_t *)art, sizeof(art)));
    OK(gfx_tile_upload(5000, (const uint8_t *)art[20], 4u * 32u));
    OK(gfx_scene_sprite(9, &first));
    return scene_show(17);
}

static int32_t session(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(identity_palette());
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_scene_palette_set(i, ((i * 0x070B0Du) ^ 0x503010u) & 0xFFFFFFu));
    }
    PART(raster());
    PART(stores_fill());
    PART(layers());
    PART(priorities());
    PART(sprites());
    PART(placed());
    PART(odd_entries());
    PART(crowded());
    PART(kept_at_close());
    PART(slots_reused());
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[1])(void) = {session};

    return identity_run("scene", tests, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
