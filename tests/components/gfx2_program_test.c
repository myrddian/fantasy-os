/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/gfx2_pp.h"

#include <string.h>

/* PROG and the program checks of pixel-processor ISA v1 (§Program words, §Validation). Each list
 * is PROG, END with the program in slot 32 unless a test says otherwise. */

#define COMMIT_COST 0x318
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)
#define PROG_AT_32(words) (0x11000020u | ((uint32_t)(words) - 1) << 8)

enum { ENCODING = 1, DESCRIPTOR = 5, STATE = 9 };

/* The V1 tile program: TILE R0, S1, S0 with LIN / KEY R0, 0, then NOP / OUT R0. */
static const uint32_t tile_program[4] = {0x20100000, 0x40080000, 0x00000000, 0x5C000000};

/* Puts program word j, two descriptor words, at slot first + j / 8. */
static void put_program(uint8_t *state, uint32_t first, const uint32_t *words, uint32_t count)
{
    for (uint32_t j = 0; j < count; j++) {
        gfx2_put_slot(state, first + j / 8, 2 * (j % 8), words[2 * j]);
        gfx2_put_slot(state, first + j / 8, 2 * (j % 8) + 1, words[2 * j + 1]);
    }
}

/* Commits PROG prog, END with the program at slot 32 and returns COMMIT_RESULT. *cost, when
 * given, receives COMMIT_COST. */
static uint32_t prog_commit(uint32_t prog, const uint32_t *words, uint32_t count, uint32_t *cost)
{
    uint8_t *state = gfx2_machine();
    put_program(state, 32, words, count);
    gfx2_put_list(state, 0, prog);
    gfx2_put_list(state, 1, 0);
    uint32_t result = gfx2_commit(state);
    if (cost != NULL) {
        *cost = gfx2_reg(state, COMMIT_COST);
    }
    gfx2_free(state);
    return result;
}

/* A two-word program whose word 0 is fetch / alu and whose word 1 is the tile program's. */
static uint32_t word0_result(uint32_t fetch, uint32_t alu)
{
    const uint32_t words[4] = {fetch, alu, tile_program[2], tile_program[3]};
    return prog_commit(PROG_AT_32(2), words, 2, NULL);
}

static void set_slot(uint8_t *set, uint32_t slot, uint32_t word, uint32_t value)
{
    gfx2_le_put(set + CONS32_V2_LIST_BYTES + 4 * (GFX2_SLOT_WORDS * slot + word), value);
}

static void set_program(uint8_t *set, const uint32_t *words, uint32_t count)
{
    for (uint32_t j = 0; j < count; j++) {
        set_slot(set, 32 + j / 8, 2 * (j % 8), words[2 * j]);
        set_slot(set, 32 + j / 8, 2 * (j % 8) + 1, words[2 * j + 1]);
    }
}

static void prog_select(void)
{
    uint32_t cost = 0;
    assert(prog_commit(PROG_AT_32(2), tile_program, 2, &cost) == 0);
    assert(cost == 4162);

    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    gfx2_le_put(set, PROG_AT_32(2));
    set_program(set, tile_program, 2);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    uint32_t index;
    uint8_t *state = gfx2_machine();
    assert(gfx2_walk(&cp, state, &index) == 0);
    assert(cp.program.first == 32 && cp.program.count == 2 && cp.program.charge == 1);

    set_slot(set, 32, 0, 0x20900000); /* AFF */
    gfx2_cp_reset(&cp, set);
    assert(gfx2_walk(&cp, state, &index) == 0);
    assert(cp.program.charge == 2);
    gfx2_free(state);
    free(set);
}

static void prog_spans_slots(void)
{
    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    for (uint32_t w = 0; w < 16; w++) {
        set_slot(set, 32, w, 0x100 + w);
        set_slot(set, 33, w, 0x200 + w);
    }
    for (uint32_t j = 0; j < 16; j++) {
        Gfx2PpWord word = gfx2_program_word(set, 32, j);
        uint32_t base = j < 8 ? 0x100 : 0x200;
        assert(word.fetch == base + 2 * (j % 8) && word.alu == base + 2 * (j % 8) + 1);
    }
    free(set);

    const uint32_t none[2] = {0, 0};
    assert(prog_commit(0x11000FFF, none, 0, NULL) == RESULT(DESCRIPTOR, 0));
    assert(prog_commit(0x110008FF, none, 0, NULL) == RESULT(DESCRIPTOR, 0));
    assert(prog_commit(0x110007FF, none, 0, NULL) == 0);
}

static void prog_encoding(void)
{
    assert(prog_commit(0x11010120, tile_program, 2, NULL) == RESULT(ENCODING, 0));
    assert(prog_commit(0x11001120, tile_program, 2, NULL) == RESULT(ENCODING, 0));
    assert(prog_commit(0x1100011F, tile_program, 2, NULL) == RESULT(DESCRIPTOR, 0));
}

static void prog_fetch_codes(void)
{
    static const uint32_t refused[] = {
        0x50000000, 0x02000000, 0x11800000, 0x21000000, 0x31000000,
        0x10020000, 0x10004000, 0x42100000, 0x10000001,
    };
    for (uint32_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        assert(word0_result(refused[i], tile_program[1]) == 0x00000005);
    }
    assert(word0_result(0x11205000, tile_program[1]) == 0);
}

static void prog_alu_codes(void)
{
    static const uint32_t refused[] = {
        0x60000000, 0x4C000007, 0x5008001C, 0x48080004, 0x5C800000,
        0x40800000, 0x54010000, 0x04090000, 0x04000001,
    };
    for (uint32_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        assert(word0_result(tile_program[0], refused[i]) == RESULT(DESCRIPTOR, 0));
    }
    assert(word0_result(tile_program[0], 0x5008001B) == 0);
    assert(word0_result(tile_program[0], 0x48080003) == 0);
    assert(word0_result(tile_program[0], 0x4C08FFFF) == 0);
}

static uint32_t charge_of(const uint32_t *words, uint32_t count)
{
    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    set_program(set, words, count);
    assert(gfx2_program_check(set, 32, count) == 0);
    uint32_t charge = gfx2_program_charge(set, 32, count);
    free(set);
    return charge;
}

/* The charge table of §Fetch charges: tile and sprite backgrounds with LIN, then with AFF, then
 * an affine sprite whose second word remaps through table 0. */
static void prog_charges(void)
{
    const uint32_t tile[4] = {0x20100000, 0x40080000, 0, 0x5C000000};
    const uint32_t sprite[4] = {0x30100000, 0x40080000, 0, 0x5C000000};
    const uint32_t affine_tile[4] = {0x20900000, 0x40080000, 0, 0x5C000000};
    const uint32_t affine_sprite[4] = {0x30900000, 0x40080000, 0, 0x5C000000};
    const uint32_t remapped[6] = {0x30900000, 0x40080000, 0, 0x48080000, 0, 0x5C000000};
    assert(charge_of(tile, 2) == 1);
    assert(charge_of(sprite, 2) == 1);
    assert(charge_of(affine_tile, 2) == 2);
    assert(charge_of(affine_sprite, 2) == 2);
    assert(charge_of(remapped, 3) == 2);
    const uint32_t last_reg[6] = {0x10100000, 0, 0x40000000, 0, 0x11205000, 0x5C000000};
    assert(charge_of(last_reg, 3) == 2);
    const uint32_t dst_only[2] = {0x42000000, 0x5C200000};
    assert(charge_of(dst_only, 1) == 1);
}

static void prog_resets_per_frame(void)
{
    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    cp.program = (Gfx2Program){32, 2, 1};
    gfx2_cp_reset(&cp, set);
    assert(cp.program.count == 0 && cp.program.first == 0 && cp.program.charge == 0);
    free(set);
}

/* A surface descriptor: 16 x 16, the given format and space, VALID. */
static void set_surface(uint8_t *set, uint32_t slot, uint32_t format, uint32_t space)
{
    set_slot(set, slot, 1, 0x00100010);
    set_slot(set, slot, 2, 16);
    set_slot(set, slot, 3, GFX2_SURFACE_VALID | space << 4 | format);
}

/* The binding check a draw makes, from Task 4: TILE needs a 4 bpp input surface and a map, TEX
 * 4 or 8 bpp input, SPR 4 bpp input. */
static void prog_bound(void)
{
    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    set_surface(set, 1, 2, GFX2_SPACE_INPUT);
    set_surface(set, 2, 3, GFX2_SPACE_INPUT);
    set_surface(set, 3, 2, GFX2_SPACE_MAP);
    set_surface(set, 4, 2, GFX2_SPACE_VRAM);
    set_program(set, tile_program, 2);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    assert(gfx2_program_bound(&cp) == STATE);

    cp.program = (Gfx2Program){32, 2, 1};
    assert(gfx2_program_bound(&cp) == STATE);
    cp.surface[1] = 1;
    assert(gfx2_program_bound(&cp) == STATE);
    cp.surface[0] = 3;
    assert(gfx2_program_bound(&cp) == 0);
    cp.surface[1] = 2;
    assert(gfx2_program_bound(&cp) == STATE);
    cp.surface[1] = 4;
    assert(gfx2_program_bound(&cp) == STATE);
    cp.surface[1] = 1;
    cp.surface[0] = 1;
    assert(gfx2_program_bound(&cp) == STATE);

    set_slot(set, 32, 0, 0x10100000); /* TEX R0, S1 */
    cp.surface[1] = 2;
    cp.surface[0] = 0;
    assert(gfx2_program_bound(&cp) == 0);
    set_slot(set, 32, 0, 0x30100000); /* SPR R0, S1 */
    assert(gfx2_program_bound(&cp) == STATE);
    cp.surface[1] = 1;
    assert(gfx2_program_bound(&cp) == 0);
    free(set);
}

void test_gfx2_program(void)
{
    prog_select();
    prog_spans_slots();
    prog_encoding();
    prog_fetch_codes();
    prog_alu_codes();
    prog_charges();
    prog_resets_per_frame();
    prog_bound();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
