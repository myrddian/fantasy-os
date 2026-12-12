/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp_tiles_test.h"

/* SPR (pixel-processor ISA v1, §SPR, §Residency). S0 is the tile set and slot 40 the sprite,
 * drawn by DRAWD: X 4, Y 2, pivot 0, tile 1, one tile by one, bank 2, unless a case says
 * otherwise. */

#define SPRITE 40
#define DRAWD40 UINT32_C(0x21000028)
#define SPR_LIN UINT32_C(0x30000000)
#define SPR_AFF UINT32_C(0x30800000)
#define ONE UINT32_C(0x00010000)
#define HALF UINT32_C(0x00008000)

static DrawSet set;

static void sprite_set(uint32_t fetch, uint32_t w0, uint32_t w2, uint32_t w3)
{
    draw_set_reset(&set);
    tiles_set_surface(&set);
    tiles_set_program(&set, fetch);
    const uint32_t words[10] = {w0, 0, w2, w3, ONE, 0, 0, ONE, 0, 0x00070007};
    memcpy(set.slot[SPRITE], words, sizeof words);
    const uint32_t list[] = {SURF(0, TILES), PROG_BACKDROP, BANDS1, 8, DRAW, 0, FULL,
                             PROG36, DRAWD40, ENDB, 0};
    draw_set_list(&set, list, 11);
}

/* Runs the set and expects value at the points and 7 elsewhere. */
static void sprite_expect(const uint32_t *points, uint32_t count, uint32_t value)
{
    uint8_t *state = tiles_machine(&set);
    tiles_run(state);
    tiles_expect(state, points, count, value);
    gfx2_free(state);
}

static void spr_plain(void)
{
    const uint32_t at[] = {XY(6, 2)};
    sprite_set(SPR_LIN, 0x00020004, 0x00000001, 0x00000201);
    sprite_expect(at, 1, 37);
    set.slot[SPRITE][3] = 0x00000A01;
    sprite_expect(at, 1, 0xA5);
    /* A pivot moves the box, not the picture's origin in the sprite: PX 1, PY 1. */
    set.slot[SPRITE][1] = 0x00010001;
    const uint32_t moved[] = {XY(5, 1)};
    sprite_expect(moved, 1, 0xA5);
}

static void spr_flip_size(void)
{
    const uint32_t flipped[] = {XY(9, 2)}, turned[] = {XY(6, 7)};
    sprite_set(SPR_LIN, 0x00020004, 0x00000001, 0x00000205);
    sprite_expect(flipped, 1, 37);
    sprite_set(SPR_LIN, 0x00000004, 0x00000001, 0x00000209);
    sprite_expect(turned, 1, 37);

    /* Two tiles wide from tile 8,191: the first is outside the set and the second is tile 0,
     * whose pixel (1, 0) is nibble 9 here. It is column 4 + 8 + 1. */
    sprite_set(SPR_LIN, 0x00020004, 0x00011FFF, 0x00000201);
    uint8_t *state = tiles_machine(&set);
    *tile_byte(state, 0, 0) = 0x90;
    tiles_run(state);
    const uint32_t second[] = {XY(13, 2)};
    tiles_expect(state, second, 1, 0x29);
    gfx2_free(state);

    /* Two tiles high from tile 0: the second row's tile is tile 1, at rows 8 to 15 of the
     * sprite. With Y -6 its row 0 is target row 2. A flip of the whole sprite turns both. */
    sprite_set(SPR_LIN, 0xFFFA0004, 0x01000000, 0x00000201);
    const uint32_t lower[] = {XY(6, 2)};
    sprite_expect(lower, 1, 37);
    sprite_set(SPR_LIN, 0xFFFA0004, 0x01000000, 0x00000209);
    const uint32_t upper[] = {XY(6, 1)};
    sprite_expect(upper, 1, 37);
}

static void spr_affine(void)
{
    /* The identity inside the box of w8 and w9: [5, 9) x [2, 6) holds the pixel, and a box
     * that starts at column 7 does not. */
    const uint32_t at[] = {XY(6, 2)};
    sprite_set(SPR_AFF, 0x00020004, 0x00000001, 0x00000203);
    sprite_expect(at, 1, 37);
    set.slot[SPRITE][8] = 0x00000001;
    set.slot[SPRITE][9] = 0x00030003;
    sprite_expect(at, 1, 37);
    set.slot[SPRITE][8] = 0x00000003;
    sprite_expect(at, 0, 0);

    /* PA and PD 0.5 at X 0, Y 0 in a 16 x 8 box: the pixel is doubled each way. */
    sprite_set(SPR_AFF, 0, 0x00000001, 0x00000203);
    set.slot[SPRITE][4] = HALF;
    set.slot[SPRITE][7] = HALF;
    set.slot[SPRITE][9] = 0x0007000F;
    const uint32_t doubled[] = {XY(4, 0), XY(5, 0), XY(4, 1), XY(5, 1)};
    sprite_expect(doubled, 4, 37);

    /* A box over the whole target, from (-4, -2): samples left of, above, right of and below
     * the sprite's 8 x 8 are transparent, though tiles 0 and 2 are solid here. */
    sprite_set(SPR_AFF, 0x00020004, 0x00000001, 0x00000203);
    set.slot[SPRITE][8] = 0xFFFEFFFC;
    set.slot[SPRITE][9] = 0x0007000F;
    uint8_t *state = tiles_machine(&set);
    memset(tile_byte(state, 0, 0), 0x11, 32);
    memset(tile_byte(state, 2, 0), 0x11, 32);
    tiles_run(state);
    tiles_expect(state, at, 1, 37);
    gfx2_free(state);
}

static void spr_outside_set(void)
{
    /* Tile 16 is the 32 bytes after the set, which hold nibble 5. */
    sprite_set(SPR_LIN, 0x00020004, 0x00000010, 0x00000201);
    sprite_expect(NULL, 0, 0);
    sprite_set(SPR_AFF, 0x00020004, 0x00000010, 0x00000203);
    sprite_expect(NULL, 0, 0);

    /* Tile 15 is resident: its last nibble is the high nibble of the last byte of TRAM. */
    sprite_set(SPR_LIN, 0x00000004, 0x0000000F, 0x00000201);
    uint8_t *state = tiles_machine(&set);
    *tile_byte(state, 15, 31) = 0x90;
    tiles_run(state);
    const uint32_t last[] = {XY(11, 7)};
    tiles_expect(state, last, 1, 0x29);
    gfx2_free(state);
}

/* The guards a draw cannot reach, driven directly. */
static void spr_guards(void)
{
    sprite_set(SPR_LIN, 0, 0x00000001, 0x00000201);
    uint8_t *state = tiles_machine(&set);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, draw_set_bytes(&set));
    cp.memory = state;
    Gfx2PpRow row;
    gfx2_pp_row_uniforms(&cp, 0, &row);
    row.uniform[GFX2_U_SPRITE_SOURCE] = 0x00000001;
    row.uniform[GFX2_U_SPRITE_CONTROL] = 0xFFFFF3F3; /* Bank 3; no flip; other bits ignored. */
    Gfx2Surface tiles;
    assert(gfx2_surface_read(cp.set, TILES, &tiles));

    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0x35);
    assert(gfx2_sample_spr(&row, &tiles, 3, 0) == 0);
    assert(gfx2_sample_spr(&row, &tiles, -1, 0) == 0 && gfx2_sample_spr(&row, &tiles, 2, -1) == 0);
    assert(gfx2_sample_spr(&row, &tiles, 8, 0) == 0 && gfx2_sample_spr(&row, &tiles, 2, 8) == 0);
    assert(gfx2_sample_spr(&row, &tiles, INT64_MIN, INT64_MAX) == 0);
    assert(gfx2_sample_spr(&row, &tiles, INT64_MAX, INT64_MIN) == 0);
    /* The largest sprite, 64 x 64 tiles from tile 8,191: its last tile is 8,191 + 4,095. */
    row.uniform[GFX2_U_SPRITE_SOURCE] = 0xFFFFFFFF;
    assert(gfx2_sample_spr(&row, &tiles, 511, 511) == 0);
    assert(gfx2_sample_spr(&row, &tiles, 8 + 2, 0) == 0);
    assert(gfx2_sample_spr(&row, &tiles, 16 + 2, 0) == 0x35);
    assert(gfx2_sample_spr(&row, &tiles, 512, 0) == 0);
    /* Two tiles by two from tile 8,191: the second row starts W tiles on, at tile 1. */
    row.uniform[GFX2_U_SPRITE_SOURCE] = 0x01011FFF;
    assert(gfx2_sample_spr(&row, &tiles, 2, 8) == 0x35);
    assert(gfx2_sample_spr(&row, &tiles, 8 + 2, 8) == 0 && gfx2_sample_spr(&row, &tiles, 2, 0) == 0);

    /* A set that claims more than TRAM, a wrong space or format, and no memory. */
    row.uniform[GFX2_U_SPRITE_SOURCE] = 0x00000010;
    tiles.height = 32;
    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0);
    row.uniform[GFX2_U_SPRITE_SOURCE] = 0x00000001;
    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0x35);
    tiles.format = 3;
    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0);
    tiles.format = 2;
    tiles.space = GFX2_SPACE_MAP;
    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0);
    tiles.space = GFX2_SPACE_INPUT;
    cp.memory = NULL;
    assert(gfx2_sample_spr(&row, &tiles, 2, 0) == 0);
    gfx2_free(state);
}

void test_gfx2_pp_sprite(void)
{
    spr_plain();
    spr_flip_size();
    spr_affine();
    spr_outside_set();
    spr_guards();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
