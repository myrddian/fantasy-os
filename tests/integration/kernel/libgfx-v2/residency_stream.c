/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "residency.h"

/* Streamed scenes on the minimum machine (Graphics V2 Stage 7, Tasks 9 and 9P), by what their
 * frames cost: a scene whose needs do not fit TRAM together is drawn in groups, and a band
 * loads again only the rows that another group wrote over. The rest is loaded once, before the
 * bands, and stays resident for the frames that follow. With them, the caps of a scene part. */

/* A tile block's LOAD is 67,105 edges and 4,096 of the memory term. */
#define BLOCK_LOAD 60000u
#define PART_COST 8000000u

static int32_t scene_640(void)
{
    OK(gfx_scene_size(640, 480, 7));
    return 0;
}

static int32_t scene_320(void)
{
    OK(gfx_sprites_disable(0, 128));
    PART(residency_ground(0, 0, 0));
    PART(residency_ground(1, 0, 0));
    OK(gfx_scene_size(320, 240, 7));
    return 0;
}

/* identity_streamed, the driver's side, on a scene of ten bands. Two layers on two blocks are
 * resident, and sixteen sprites on a third block make the scene one of two groups. The sprites'
 * three rows lie where BG0's block begins, so each band loads those rows of each group again,
 * and nothing else: the first streamed frame loads the rest once, which is far less than a
 * load of both blocks in each band, and the frames after it load less than one block in all. */
static int32_t reloads_overwritten_rows(Cons32GfxFrame *resident, Cons32GfxFrame *steady)
{
    Cons32GfxFrame first, repeat;

    PART(residency_ground(0, 0, 1));
    PART(residency_ground(1, 1, 1));
    PART(residency_shown(resident));
    PART(residency_shown(resident));
    CHECK(resident->streamed == 0);
    for (uint32_t i = 0; i < 16u; i++) {
        PART(residency_sprite(i, 2100u + 4u * (i & 3u), 2, 2));
    }
    PART(residency_shown(&first));
    CHECK(first.streamed == 1 && first.sprites_drawn == 16);
    CHECK(first.cost > resident->cost + 2u * BLOCK_LOAD);
    CHECK(first.cost < resident->cost + 4u * BLOCK_LOAD);
    PART(residency_shown(steady));
    CHECK(steady->streamed == 1 && steady->cost > resident->cost);
    CHECK(steady->cost < resident->cost + BLOCK_LOAD);
    PART(residency_shown(&repeat));
    CHECK(repeat.streamed == 1 && repeat.cost == steady->cost);
    return 0;
}

/* What a streamed frame loaded once is resident, and is forgotten as anything resident is: an
 * upload to BG1's block makes the next frame load that block, once, and no other. The scene
 * without the sprites is resident again after a frame that loads BG0's block alone, whose
 * first rows the sprites' group wrote over: BG1's block and both maps were kept. */
static int32_t keeps_what_it_loaded_once(const Cons32GfxFrame *resident,
                                         const Cons32GfxFrame *steady)
{
    Cons32GfxFrame touched, repeat, back;

    OK(gfx_tile_upload(1029, (const uint8_t *)residency_tiles, 32));
    PART(residency_shown(&touched));
    CHECK(touched.streamed == 1 && touched.cost > steady->cost + BLOCK_LOAD);
    CHECK(touched.cost < steady->cost + 2u * BLOCK_LOAD);
    PART(residency_shown(&repeat));
    CHECK(repeat.cost == steady->cost);

    OK(gfx_sprites_disable(0, 128));
    PART(residency_shown(&back));
    CHECK(back.streamed == 0 && back.cost > resident->cost + BLOCK_LOAD);
    CHECK(back.cost < resident->cost + 2u * BLOCK_LOAD);
    PART(residency_shown(&back));
    CHECK(back.streamed == 0 && back.cost == resident->cost);
    return 0;
}

int32_t residency_streamed(void)
{
    Cons32GfxFrame resident, steady;

    PART(scene_640());
    PART(reloads_overwritten_rows(&resident, &steady));
    PART(keeps_what_it_loaded_once(&resident, &steady));
    return scene_320();
}

/* `count` sprites of 64 x 32 tiles, each on a run of 65,536 bytes that begins a row after the
 * one before: every one is a group of its own that fills input TRAM, so every band loads every
 * run again. All but twelve columns of each lie left of the scene, which keeps them inside the
 * sprite budget. */
static int32_t whole_tram_runs(uint32_t count)
{
    Cons32GfxSprite sprite = {-500, 20, 0, 0, 0, 64, 32, CONS32_GFX_SPRITE_ENABLE, 0, 1,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};

    OK(gfx_sprites_disable(0, 128));
    PART(residency_ground(0, 0, 0));
    PART(residency_ground(1, 0, 0));
    for (uint32_t i = 0; i < count; i++) {
        sprite.tile = 8u * i;
        OK(gfx_scene_sprite(i, &sprite));
    }
    return 0;
}

/* The cost cap of a scene part, 8,000,000 edges. Five groups that each load all of input TRAM
 * in each of ten bands cost a little over seven million and are drawn. Six would cost eight
 * and a half: the scene is refused, nothing is committed, and the next scene is drawn. */
static int32_t cost_cap(void)
{
    Cons32GfxFrame frame;

    PART(whole_tram_runs(5));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 1 && frame.sprites_drawn == 5);
    CHECK(frame.cost > PART_COST - PART_COST / 8u && frame.cost < PART_COST);
    PART(whole_tram_runs(6));
    PART(residency_refused());
    PART(whole_tram_runs(1));
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 1);
    return 0;
}

/* The decoded commands of a scene part, 2,048: the band body is decoded in each of ten bands.
 * 128 sprites on one tile whose kind changes from each to the next are a DRAWD and a PROG each,
 * 2,560 commands, and are refused. The same sprites, all plain, are 1,280 and are drawn. */
static int32_t commands_cap(void)
{
    Cons32GfxSprite sprite = {0, 20, 0, 0, 4096, 1, 1, CONS32_GFX_SPRITE_ENABLE, 0, 1,
                              {65536, 0, 0, 65536}, {0, 0, 8, 8}};
    Cons32GfxFrame frame;

    for (uint32_t pass = 0; pass < 2u; pass++) {
        for (uint32_t i = 0; i < 128u; i++) {
            sprite.x = 4 * (int32_t)i;
            sprite.flags = CONS32_GFX_SPRITE_ENABLE |
                           (pass == 0 && (i & 1u) != 0 ? CONS32_GFX_SPRITE_AFFINE : 0u);
            OK(gfx_scene_sprite(i, &sprite));
        }
        if (pass == 0) {
            PART(residency_refused());
        }
    }
    PART(residency_shown(&frame));
    CHECK(frame.streamed == 0 && frame.sprites_drawn == 128);
    return 0;
}

/* A scene part has 510 list words, which no scene of two layers and 128 sprites reaches: its
 * part is at most some 320 words. */
int32_t residency_caps(void)
{
    PART(scene_640());
    PART(cost_cap());
    PART(commands_cap());
    return scene_320();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
