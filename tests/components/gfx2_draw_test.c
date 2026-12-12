/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_draw_test.h"

/* DRAW: validation, clipping and cost (command-list ISA v1, §Dispatch, §Validation, §Frame cost).
 * Without a draw, PROG, BANDS of h 8, ENDB and END on the 16 x 8 target cost 4,275. */

#define BASE_COST UINT32_C(4275)
#define FULL SIZE(16, 8)

/* The 16 x 8 target as in-memory surfaces: a 64 x 32 map (two bytes an entry) in map RAM, a
 * 4 bpp tileset and an 8 bpp surface in input TRAM, a 4 bpp VRAM surface and a 1 bpp input
 * surface. */
enum { MAP = 2, TILES4, TILES8, VRAM4, ONE_BPP, TABLE };

/* The V1 tile program: TILE R0, S1, S0 with LIN / KEY R0, 0, then NOP / OUT R0. */
static const uint32_t tile_program[4] = {0x20100000, 0x40080000, 0x00000000, 0x5C000000};

static DrawSet set;

static void draw_set_surfaces(DrawSet *draw)
{
    draw_set_surface(draw, MAP, 0, SIZE(128, 32), 128, SURFACE_MAP);
    draw_set_surface(draw, TILES4, 0x1000, SIZE(64, 64), 32, 0x80000012);
    draw_set_surface(draw, TILES8, 0x2000, SIZE(16, 16), 16, SURFACE_INPUT);
    draw_set_surface(draw, VRAM4, 0x00900000, SIZE(16, 16), 8, 0x80000002);
    draw_set_surface(draw, ONE_BPP, 0x3000, SIZE(16, 16), 2, 0x80000010);
    draw_set_surface(draw, TABLE, 0x100, SIZE(4, 4), 4, SURFACE_INPUT);
}

/* PROG, BANDS h, DRAW xy size, ENDB, END on the default set. */
static uint32_t draw_cost(uint32_t height, uint32_t xy, uint32_t size)
{
    draw_set_reset(&set);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, height, DRAW, xy, size, ENDB, 0};
    draw_set_list(&set, list, 8);
    return draw_set_cost(&set);
}

static void draw_cost_full(void)
{
    assert(draw_cost(8, 0, FULL) == BASE_COST + 4 + 16 + 16);
    /* The frame walks the same list and charges the same cost. */
    uint32_t cost = 0;
    assert(draw_set_commit(&set, &cost, true) == 0);
    assert(cost == 4311);

    Gfx2Cp cp;
    assert(draw_set_walk(&set, &cp) == 0);
    assert(cp.decoded == 5);
}

static void draw_cost_clipped(void)
{
    /* Columns 3-8 are groups 0-2, rows 1-2: 4 + 2 x 2 + ceil(2 x 3 x 2 / 4). */
    assert(draw_cost(8, XY(3, 1), SIZE(6, 2)) == 4286);
    /* X -5, 10 wide: columns 0-4, groups 0-1: 4 + 16 + 8. */
    assert(draw_cost(8, XY(0xfffb, 0), SIZE(10, 8)) == BASE_COST + 28);
    assert(draw_cost(8, XY(16, 0), FULL) == BASE_COST + 4);
    assert(draw_cost(8, XY(0, 8), FULL) == BASE_COST + 4);
    assert(draw_cost(8, XY(0xfff0, 0), FULL) == BASE_COST + 4);
    assert(draw_cost(8, XY(0, 0xfff8), FULL) == BASE_COST + 4);
    /* One pixel at x 15: one group. A 4,096-square draw clips to the target. */
    assert(draw_cost(8, XY(15, 7), SIZE(1, 1)) == BASE_COST + 4 + 2 + 1);
    assert(draw_cost(8, 0, SIZE(4096, 4096)) == 4311);
}

/* Bands of 3, 3 and 2 rows: 16, 16 and 12. */
static void draw_cost_bands(void)
{
    assert(draw_cost(3, 0, FULL) == 4385);
}

/* With a row table enabled each row costs one edge more: 4 + 8 x 3 + 16. */
static void draw_cost_rowtab(void)
{
    draw_set_reset(&set);
    draw_set_surfaces(&set);
    const uint32_t list[] = {SURF(2, TABLE), 0x14010102, 0, PROG_BACKDROP, BANDS1, 8,
                             DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 11);
    assert(draw_set_cost(&set) == BASE_COST + 4 + 2 + 44);
}

/* TEX with AFF / OUT R0, then fifteen NOP words: N 16 and r 2. */
static void put_affine_program(DrawSet *draw)
{
    uint32_t words[32] = {0x10900000, 0x5C000000};
    draw_set_program(draw, 40, words, 16);
}

static void draw_cost_affine(void)
{
    draw_set_reset(&set);
    draw_set_surfaces(&set);
    put_affine_program(&set);
    const uint32_t list[] = {SURF(1, TILES8), 0x11000F28, BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 9);
    assert(draw_set_cost(&set) == BASE_COST + 4 + 4 + 16 + 256);
}

/* The §Frame cost example: ten bands of 48 rows of a 640 x 480 scene back page. */
static uint32_t spec_cost(uint32_t fetch)
{
    draw_set_reset(&set);
    draw_set_surfaces(&set);
    set.slot[0][1] = UINT32_C(0x000C0000);
    set.slot[0][4] = SIZE(640, 480);
    set.slot[0][2] = UINT32_C(0x00180000);
    set.slot[0][3] = UINT32_C(0x001CB000);
    set.slot[0][5] = 2;
    draw_set_surface(&set, 1, 0, SIZE(640, 480), 640, SURFACE_ROLE(2));
    const uint32_t program[4] = {fetch, tile_program[1], tile_program[2], tile_program[3]};
    draw_set_program(&set, 36, program, 2);
    const uint32_t list[] = {SURF(0, MAP), SURF(1, TILES4), 0x11000124, BANDS1, 48,
                             DRAW, 0, SIZE(640, 480), ENDB, 0};
    draw_set_list(&set, list, 10);
    uint32_t cost = 0;
    assert(draw_set_commit(&set, &cost, true) == 0);
    return cost;
}

static void draw_spec_example(void)
{
    assert(spec_cost(tile_program[0]) == 86140);
    assert(spec_cost(0x20900000) == 124540);
}

/* SURF S0, SURF S1, PROG of the program at slot 36, BANDS, DRAW: the result. A slot of 0 binds
 * nothing (a FENCE keeps the indices), so the DRAW is at index 5. */
static uint32_t state_result(uint32_t s0, uint32_t s1, const uint32_t *program, uint32_t words)
{
    draw_set_reset(&set);
    draw_set_surfaces(&set);
    draw_set_program(&set, 36, program, words);
    const uint32_t list[] = {s0 != 0 ? SURF(0, s0) : FENCE, s1 != 0 ? SURF(1, s1) : FENCE,
                             0x11000024 | (words - 1) << 8, BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 10);
    return draw_set_commit(&set, NULL, false);
}

static void draw_state_codes(void)
{
    const uint32_t outside[] = {PROG_BACKDROP, DRAW, 0, FULL, BANDS1, 8, ENDB, 0};
    draw_set_reset(&set);
    draw_set_list(&set, outside, 8);
    assert(draw_set_commit(&set, NULL, false) == RESULT(STATE, 1));
    const uint32_t no_program[] = {BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, no_program, 7);
    assert(draw_set_commit(&set, NULL, false) == RESULT(STATE, 2));

    assert(state_result(MAP, TILES4, tile_program, 2) == 0);
    assert(state_result(MAP, 0, tile_program, 2) == RESULT(STATE, 5));
    assert(state_result(MAP, TILES8, tile_program, 2) == RESULT(STATE, 5));
    assert(state_result(MAP, VRAM4, tile_program, 2) == RESULT(STATE, 5));
    assert(state_result(TILES4, TILES4, tile_program, 2) == RESULT(STATE, 5));
    const uint32_t tex[2] = {0x10100000, 0x5C000000};
    assert(state_result(0, TILES8, tex, 1) == 0);
    assert(state_result(0, ONE_BPP, tex, 1) == RESULT(STATE, 5));
}

/* PROG, BANDS, then the draw at index 3. */
static uint32_t encoding_result(uint32_t header, uint32_t size)
{
    draw_set_reset(&set);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 8, header, 0, size, ENDB, 0};
    draw_set_list(&set, list, 8);
    return draw_set_commit(&set, NULL, false);
}

static void draw_encoding_codes(void)
{
    assert(encoding_result(0x20020001, FULL) == RESULT(ENCODING, 3));
    assert(encoding_result(DRAW, SIZE(0, 8)) == RESULT(ENCODING, 3));
    assert(encoding_result(DRAW, SIZE(16, 0)) == RESULT(ENCODING, 3));
    assert(encoding_result(DRAW, SIZE(16, 4097)) == RESULT(ENCODING, 3));
    assert(encoding_result(DRAW, SIZE(4097, 8)) == RESULT(ENCODING, 3));
    assert(encoding_result(0x20010000, FULL) == RESULT(ENCODING, 3));
    /* ENCODING comes before STATE: a zero width outside a band. */
    const uint32_t outside[] = {DRAW, 0, SIZE(0, 8), 0};
    draw_set_list(&set, outside, 4);
    assert(draw_set_commit(&set, NULL, false) == RESULT(ENCODING, 0));
}

/* A 1,024 x 4,096 target in 128 bands of 32 rows, with LOOP n around a full DRAW of the 16-word
 * affine program: each DRAW costs 4 + 64 + 65,536. */
static void cap_set(uint32_t loops)
{
    draw_set_reset(&set);
    draw_set_surfaces(&set);
    put_affine_program(&set);
    draw_set_surface(&set, 1, 0x00400000, SIZE(1024, 4096), 1024, SURFACE_VRAM);
    const uint32_t list[] = {SURF(1, TILES8), 0x11000F28, BANDS1, 32, 0x04000000 | loops,
                             DRAW, 0, SIZE(1024, 4096), 0x05000000, ENDB, 0};
    draw_set_list(&set, list, 11);
}

static void draw_cost_cap(void)
{
    uint8_t *state = gfx2_machine();
    cap_set(1);
    draw_set_put(&set, state);
    assert(gfx2_commit(state) == 0);
    uint32_t accepted = gfx2_reg(state, COMMIT_COST);
    assert(accepted == 64 + 4 + 1 + 128 + 128 * (1 + 65604 + 1 + 32 + 256) + 1 + 4096 + 524288);

    cap_set(30);
    draw_set_put(&set, state);
    assert(gfx2_commit(state) == RESULT(COST, 5));
    assert(gfx2_reg(state, COMMIT_COST) == accepted);
    gfx2_free(state);
}

void test_gfx2_draw(void)
{
    draw_cost_full();
    draw_cost_clipped();
    draw_cost_bands();
    draw_cost_rowtab();
    draw_cost_affine();
    draw_spec_example();
    draw_state_codes();
    draw_encoding_codes();
    draw_cost_cap();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
