/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_v1_scene.h"

#include "../../hardware/devices/gfx2_pp.h"
#include "../../hardware/devices/video_internal.h"

#include <string.h>

/* The memories and descriptors of a V1 scene's V2 set: TRAM contents, surfaces, programs,
 * uniform blocks, sprites and row tables. gfx2_v1_list.c writes the list. */

#define TILE_BYTES UINT32_C(262144) /* V1 tile RAM: 8,192 tiles of 32 bytes. */
#define MAP_BYTES UINT32_C(32768)   /* One V1 map: 128 x 128 entries at most. */
#define SCENE_PALETTE UINT32_C(0xf0252000)
#define PRESENT_CONTROL UINT32_C(0xf005c080)
#define PRESENT_WORDS 5
#define VIDEO_SUBMIT UINT32_C(0xf005c004)
#define VIDEO_PUBLISHED_REG UINT32_C(0xf005c00c)
#define FRAME_PUBLISHED 0x324
#define PUBLISH_BLANKS 8 /* More vertical blanks than any accepted frame cost spans. */

/* Surface word 3: VALID, the space in 6:4, the scene-back role in 14:12 and the format. */
#define SURFACE_TARGET UINT32_C(0x80002003)
#define SURFACE_TILES UINT32_C(0x80000012)
#define SURFACE_MAP UINT32_C(0x80000023)
#define SURFACE_ROWS UINT32_C(0x80000013)
#define FRAME_FLAGS UINT32_C(0x22) /* Scene pair valid, flip scene. */

/* The row tables follow the tiles in input TRAM, each sized for 480 rows. */
#define ROW_WORD 4
#define ROWS_BACKDROP_BASE TILE_BYTES
#define ROWS_BG0_BASE (ROWS_BACKDROP_BASE + ROW_WORD * CONS32_SCREEN_HEIGHT)
#define ROWS_BG1_BASE (ROWS_BG0_BASE + ROW_WORD * CONS32_SCREEN_HEIGHT)
#define ROWS_BG1_WORDS 8

#define KEY0 GFX2_ALUI(GFX2_AOP_KEY, 0, 0, 0)
#define OUT0 GFX2_ALU(GFX2_AOP_OUT, 0, 0, 0)
#define TILE(mode) GFX2_FETCH(GFX2_FOP_TILE, 0, mode, GFX2_V1_S_TILES, GFX2_V1_S_MAP, 0, 0)
#define SPR(mode) GFX2_FETCH(GFX2_FOP_SPR, 0, mode, GFX2_V1_S_TILES, 0, 0, 0)

/* The equivalence table's programs, two words each, in slots 32 to 36. The backdrop reads U0,
 * which a row table can override, where the table's own program loads an immediate. */
static const uint32_t programs[5][4] = {
    {0, GFX2_ALUI(GFX2_AOP_LDU, 0, 0, 0), 0, OUT0},
    {TILE(GFX2_CM_LIN), KEY0, 0, OUT0},
    {TILE(GFX2_CM_AFF), KEY0, 0, OUT0},
    {SPR(GFX2_CM_LIN), KEY0, 0, OUT0},
    {SPR(GFX2_CM_AFF), KEY0, 0, OUT0},
};

static void put_words(uint8_t *v2, uint32_t slot, const uint32_t *words, uint32_t count)
{
    for (uint32_t word = 0; word < count; word++) {
        gfx2_put_slot(v2, slot, word, words[word]);
    }
}

static void put_surface(uint8_t *v2, uint32_t slot, uint32_t base, uint32_t size, uint32_t stride,
                        uint32_t word3)
{
    const uint32_t words[4] = {base, size, stride, word3};
    put_words(v2, slot, words, 4);
}

static void copy_memories(const uint8_t *v1, uint8_t *v2)
{
    memcpy(v2 + gfx2_offset_tram_input(v2), v1 + CONS32_TILE_OFFSET, TILE_BYTES);
    memcpy(v2 + gfx2_offset_tram_map(v2), v1 + CONS32_MAP_OFFSET, 2 * MAP_BYTES);
    for (uint32_t i = 0; i < VIDEO_PALETTE_BYTES / 4; i++) {
        gfx2_bank_put(v2, SCENE_PALETTE + 4 * i, gfx2_le(v1 + CONS32_SCENE_PALETTE_OFFSET + 4 * i));
    }
    for (uint32_t word = 0; word < PRESENT_WORDS; word++) {
        uint32_t value = video_read(v1, (enum video_word)(VIDEO_PRESENT_CONTROL + word));
        assert(gfx2_write(v2, PRESENT_CONTROL + 4 * word, value) == CONS32_BUS_READY);
    }
}

/* The frame descriptor at the reset pages, and the surfaces. The tile set is 8,192 tiles as
 * 4,096 rows of two; each map is the 32,768 bytes of a 128 x 128 map. */
static void put_surfaces(uint8_t *v2, uint32_t size, bool row_tables)
{
    const uint32_t frame[6] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000, size, FRAME_FLAGS};
    uint32_t height = size >> 16;
    put_words(v2, 0, frame, 6);
    put_surface(v2, GFX2_V1_TARGET, 0, size, CONS32_SCENE_STRIDE, SURFACE_TARGET);
    put_surface(v2, GFX2_V1_MAP0, 0, 128 << 16 | 256, 256, SURFACE_MAP);
    put_surface(v2, GFX2_V1_MAP1, MAP_BYTES, 128 << 16 | 256, 256, SURFACE_MAP);
    put_surface(v2, GFX2_V1_TILES, 0, 4096 << 16 | 128, 64, SURFACE_TILES);
    if (!row_tables) {
        return;
    }
    put_surface(v2, GFX2_V1_ROWS_BACKDROP, ROWS_BACKDROP_BASE, height << 16 | ROW_WORD, ROW_WORD,
                SURFACE_ROWS);
    put_surface(v2, GFX2_V1_ROWS_BG0, ROWS_BG0_BASE, height << 16 | ROW_WORD, ROW_WORD,
                SURFACE_ROWS);
    put_surface(v2, GFX2_V1_ROWS_BG1, ROWS_BG1_BASE, height << 16 | ROW_WORD * ROWS_BG1_WORDS,
                ROW_WORD * ROWS_BG1_WORDS, SURFACE_ROWS);
}

/* The two uniform blocks: each layer's registers in the order of U16 on. */
static void put_uniforms(const uint8_t *v1, uint8_t *v2)
{
    const uint32_t bg0[2] = {video_read(v1, VIDEO_BG0_SCROLL), video_read(v1, VIDEO_BG0_CONTROL)};
    uint32_t bg1[ROWS_BG1_WORDS] = {video_read(v1, VIDEO_BG1_SCROLL),
                                    video_read(v1, VIDEO_BG1_CONTROL)};
    for (uint32_t i = 0; i < 6; i++) {
        bg1[2 + i] = video_read(v1, (enum video_word)(VIDEO_BG1_PA + i));
    }
    put_words(v2, GFX2_V1_UNIFORMS_BG0, bg0, 2);
    put_words(v2, GFX2_V1_UNIFORMS_BG1, bg1, ROWS_BG1_WORDS);
}

/* Sprite i's sixteen V1 words, unchanged, in slot 40 + i. */
static void put_sprites(const uint8_t *v1, uint8_t *v2)
{
    for (uint32_t i = 0; i < VIDEO_SPRITE_COUNT; i++) {
        const uint8_t *descriptor = v1 + CONS32_SPRITE_OFFSET + VIDEO_SPRITE_BYTES * i;
        for (uint32_t word = 0; word < GFX2_SLOT_WORDS; word++) {
            uint32_t value = gfx2_le(descriptor + 4 * word);
            if (value != 0) {
                gfx2_put_slot(v2, GFX2_V1_SPRITES + i, word, value);
            }
        }
    }
}

/* The scene Copper compiled by V1's own row walk (ruling D14): row y of each table holds the
 * values V1 drew row y with. BG1's LAYER is its control word, which no Copper move changes. */
static void put_row_tables(const uint8_t *v1, uint8_t *v2, uint32_t height)
{
    VideoSceneRow rows[CONS32_SCREEN_HEIGHT];
    video_copper_scene_rows(v1, rows, height);
    uint8_t *input = v2 + gfx2_offset_tram_input(v2);
    uint32_t layer = video_read(v1, VIDEO_BG1_CONTROL);
    for (uint32_t y = 0; y < height; y++) {
        const uint32_t *values = rows[y].values;
        uint8_t *bg1 = input + ROWS_BG1_BASE + ROW_WORD * ROWS_BG1_WORDS * y;
        gfx2_le_put(input + ROWS_BACKDROP_BASE + ROW_WORD * y, values[COPPER_BACKDROP]);
        gfx2_le_put(input + ROWS_BG0_BASE + ROW_WORD * y, values[COPPER_BG0_SCROLL]);
        gfx2_le_put(bg1, values[COPPER_BG1_SCROLL]);
        gfx2_le_put(bg1 + ROW_WORD, layer);
        for (uint32_t i = 0; i < 6; i++) {
            gfx2_le_put(bg1 + ROW_WORD * (2 + i), values[COPPER_BG1_PA + i]);
        }
    }
}

void gfx2_v1_build(const uint8_t *v1, uint8_t *v2, const Gfx2V1Options *options)
{
    uint32_t size = video_read(v1, VIDEO_SCENE_SIZE);
    copy_memories(v1, v2);
    put_surfaces(v2, size, options->row_tables);
    for (uint32_t i = 0; i < 5; i++) {
        put_words(v2, GFX2_V1_PROG_BACKDROP + i, programs[i], 4);
    }
    put_uniforms(v1, v2);
    put_sprites(v1, v2);
    if (options->row_tables) {
        put_row_tables(v1, v2, size >> 16);
    }
    gfx2_v1_list(v1, v2, options);
    assert(gfx2_commit(v2) == 0);
}

const uint8_t *gfx2_v1_reference(uint8_t *v1)
{
    uint64_t published = cons32_devices_bus(v1, CONS32_BUS_READ, VIDEO_PUBLISHED_REG, 0, 15);
    uint64_t reply = cons32_devices_bus(v1, CONS32_BUS_WRITE, VIDEO_SUBMIT, 1, 15);
    assert(reply == CONS32_BUS_READY);
    while (cons32_devices_bus(v1, CONS32_BUS_READ, VIDEO_PUBLISHED_REG, 0, 15) == published) {
        cons32_devices_tick(v1);
    }
    return v1 + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES * video_read(v1, VIDEO_FRONT);
}

/* The frame starts at the next vertical blank and is published by the first one at or after
 * its completion edge. */
void gfx2_v1_publish(uint8_t *v2)
{
    uint32_t published = gfx2_reg(v2, FRAME_PUBLISHED);
    gfx2_run_frame(v2);
    assert(gfx2_frame_state(v2) == 1);
    for (uint32_t blank = 0; blank < PUBLISH_BLANKS; blank++) {
        if (gfx2_reg(v2, FRAME_PUBLISHED) != published) {
            break;
        }
        gfx2_ticks(v2, gfx2_edges_to_vblank(v2));
    }
    assert(gfx2_reg(v2, FRAME_PUBLISHED) == published + 1);
}

bool gfx2_v1_equal(const uint8_t *reference, const uint8_t *v2, uint32_t scene_size)
{
    const uint8_t *front = gfx2_front_scene(v2);
    if (front == NULL || gfx2_word(v2, GFX2_SCENE_SIZE) != scene_size) {
        return false;
    }
    uint32_t width = scene_size & 0xffffu;
    for (uint32_t y = 0; y < scene_size >> 16; y++) {
        uint32_t row = CONS32_SCENE_STRIDE * y;
        if (memcmp(reference + row, front + row, width) != 0) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
