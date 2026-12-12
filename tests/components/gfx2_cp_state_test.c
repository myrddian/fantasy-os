/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/gfx2_cp.h"

#include <string.h>

/* The state commands SURF, UNI and UNIL, through COMMIT and through a direct walk. */

#define COMMIT_COST 0x318
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)

enum { ENCODING = 1, DESCRIPTOR = 5, TRANSFER = 7 };

/* A machine whose slot 1 is a valid 16 x 16 format-3 surface, slot 2 an invalid one. */
static uint8_t *surface_machine(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_slot(state, 1, 1, 0x00100010);
    gfx2_put_slot(state, 1, 2, 16);
    gfx2_put_slot(state, 1, 3, 0x80000003);
    gfx2_put_slot(state, 2, 1, 0x00100010);
    gfx2_put_slot(state, 2, 2, 16);
    return state;
}

static uint32_t commit_words(uint8_t *state, const uint32_t *list, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        gfx2_put_list(state, i, list[i]);
    }
    return gfx2_commit(state);
}

static uint32_t result_of(uint8_t *state, const uint32_t *list, uint32_t words)
{
    uint32_t result = commit_words(state, list, words);
    gfx2_free(state);
    return result;
}

/* Walks a list on the committed machine's set, with no memory, and returns the code. */
static uint32_t walk_set(uint8_t *set, const uint32_t *list, uint32_t words, Gfx2Cp *cp,
                         uint32_t *index)
{
    memset(set, 0, CONS32_V2_SET_BYTES);
    for (uint32_t i = 0; i < words; i++) {
        gfx2_le_put(set + 4 * i, list[i]);
    }
    gfx2_cp_reset(cp, set);
    uint8_t *state = gfx2_machine();
    uint32_t code = gfx2_walk(cp, state, index);
    gfx2_free(state);
    return code;
}

static void set_slot(uint8_t *set, uint32_t slot, uint32_t word, uint32_t value)
{
    gfx2_le_put(set + CONS32_V2_LIST_BYTES + 4 * (GFX2_SLOT_WORDS * slot + word), value);
}

static void surf_bind(void)
{
    const uint32_t list[] = {0x10000101, 0};
    uint8_t *state = surface_machine();
    assert(commit_words(state, list, 2) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4165);
    gfx2_free(state);

    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    uint32_t index;
    memset(set, 0, CONS32_V2_SET_BYTES);
    gfx2_le_put(set, 0x10000101);
    set_slot(set, 1, 1, 0x00100010);
    set_slot(set, 1, 2, 16);
    set_slot(set, 1, 3, 0x80000003);
    gfx2_cp_reset(&cp, set);
    uint8_t *machine = gfx2_machine();
    assert(gfx2_walk(&cp, machine, &index) == 0);
    free(machine);
    for (uint32_t binding = 0; binding < GFX2_SURFACE_BINDINGS; binding++) {
        assert(cp.surface[binding] == (binding == 1 ? 1u : 0u));
    }
    free(set);
}

static void surf_refusals(void)
{
    const uint32_t slot0[] = {0x10000001, 0};
    assert(result_of(surface_machine(), slot0, 2) == RESULT(DESCRIPTOR, 0));
    const uint32_t invalid[] = {0x10000201, 0};
    assert(result_of(surface_machine(), invalid, 2) == RESULT(DESCRIPTOR, 0));
    const uint32_t bit3[] = {0x10000109, 0};
    assert(result_of(surface_machine(), bit3, 2) == RESULT(ENCODING, 0));
    const uint32_t bit13[] = {0x10002101, 0};
    assert(result_of(surface_machine(), bit13, 2) == RESULT(ENCODING, 0));
    const uint32_t len[] = {0x10010101, 0, 0};
    assert(result_of(surface_machine(), len, 3) == RESULT(ENCODING, 0));

    /* A front role is TRANSFER. Slot 3 is the raster front, slot 4 the scene front. */
    for (uint32_t role = 3; role <= 4; role++) {
        uint8_t *state = surface_machine();
        static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
        for (uint32_t word = 0; word < 4; word++) {
            gfx2_put_slot(state, 0, word, pages[word]);
        }
        gfx2_put_slot(state, 0, 4, (UINT32_C(480) << 16) | 640);
        gfx2_put_slot(state, 0, 5, 3);
        gfx2_put_slot(state, 1, 3, 0); /* Slot 1 would hit the display pages. */
        gfx2_put_slot(state, 3, 1, 0x00100010);
        gfx2_put_slot(state, 3, 2, 16);
        gfx2_put_slot(state, 3, 3, 0x80000003 | role << 12);
        const uint32_t front[] = {0x10000301, 0};
        assert(result_of(state, front, 2) == RESULT(TRANSFER, 0));
    }

    /* An error at word index 3 reports 0003. */
    const uint32_t late[] = {0x40000000, 0x40000000, 0x40000000, 0x10000001, 0};
    assert(result_of(surface_machine(), late, 5) == RESULT(DESCRIPTOR, 3));
}

static void uni_set(void)
{
    const uint32_t list[] = {0x12010005, 0xCAFEF00D, 0};
    uint8_t *state = gfx2_machine();
    assert(commit_words(state, list, 3) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4162);
    gfx2_free(state);

    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    uint32_t index;
    assert(walk_set(set, list, 3, &cp, &index) == 0);
    for (uint32_t u = 0; u < GFX2_UNIFORMS; u++) {
        uint32_t want = u == 5 ? 0xCAFEF00D : (u == 18 || u == 21) ? 0x00010000 : 0;
        assert(cp.uniform[u] == want);
    }
    free(set);

    const uint32_t high[] = {0x1201001C, 0, 0};
    assert(result_of(gfx2_machine(), high, 3) == RESULT(ENCODING, 0));
    const uint32_t bit5[] = {0x12010025, 0, 0};
    assert(result_of(gfx2_machine(), bit5, 3) == RESULT(ENCODING, 0));
    const uint32_t len0[] = {0x12000005, 0, 0};
    assert(result_of(gfx2_machine(), len0, 3) == RESULT(ENCODING, 0));
}

static uint32_t unil_result(uint32_t header, uint32_t argument)
{
    uint8_t *state = gfx2_machine();
    const uint32_t list[] = {header, argument, 0};
    return result_of(state, list, 3);
}

static void unil_load(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_slot(state, 40, 2, 11);
    gfx2_put_slot(state, 40, 3, 22);
    gfx2_put_slot(state, 40, 4, 33);
    const uint32_t list[] = {0x13010028, 0x00020206, 0};
    assert(commit_words(state, list, 3) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4165);
    gfx2_free(state);

    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    uint32_t index;
    memset(set, 0, CONS32_V2_SET_BYTES);
    set_slot(set, 40, 2, 11);
    set_slot(set, 40, 3, 22);
    set_slot(set, 40, 4, 33);
    for (uint32_t i = 0; i < 3; i++) {
        gfx2_le_put(set + 4 * i, list[i]);
    }
    gfx2_cp_reset(&cp, set);
    uint8_t *machine = gfx2_machine();
    assert(gfx2_walk(&cp, machine, &index) == 0);
    free(machine);
    assert(cp.uniform[5] == 0 && cp.uniform[6] == 11 && cp.uniform[7] == 22 &&
           cp.uniform[8] == 33 && cp.uniform[9] == 0);
    free(set);

    assert(unil_result(0x1301001F, 0) == RESULT(DESCRIPTOR, 0));
    assert(unil_result(0x13010028, 0x0000021A) == RESULT(ENCODING, 0));
    assert(unil_result(0x13010028, 0x000E0200) == RESULT(ENCODING, 0));
    assert(unil_result(0x13010028, 0x00000020) == RESULT(ENCODING, 0));
    assert(unil_result(0x13010128, 0) == RESULT(ENCODING, 0));
    assert(unil_result(0x13010028, 0x000F0000) == 0);
    assert(unil_result(0x13010028, 0x000F0F00) == RESULT(ENCODING, 0)); /* word 15 + 16 > 16. */
    assert(unil_result(0x13010028, 0x1B) == 0);
    assert(unil_result(0x13010028, 0x1C) == RESULT(ENCODING, 0));
}

static void skipz_skips_arguments(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_slot(state, 32, 3, 0);
    const uint32_t list[] = {0x06000020, 0x12010000, 0xDEADBEEF, 0};
    assert(commit_words(state, list, 4) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4163);
    gfx2_free(state);

    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    uint32_t index;
    assert(walk_set(set, list, 4, &cp, &index) == 0);
    assert(cp.uniform[0] == 0);
    free(set);
}

static void state_resets_per_frame(void)
{
    uint8_t *set = calloc(CONS32_V2_SET_BYTES, 1);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    memset(cp.surface, 0xff, sizeof cp.surface);
    memset(cp.uniform, 0xff, sizeof cp.uniform);
    cp.cost = 99;
    gfx2_cp_reset(&cp, set);
    for (uint32_t i = 0; i < GFX2_SURFACE_BINDINGS; i++) {
        assert(cp.surface[i] == 0);
    }
    for (uint32_t u = 0; u < GFX2_UNIFORMS; u++) {
        assert(cp.uniform[u] == (u == 18 || u == 21 ? GFX2_UNIFORM_ONE : 0));
    }
    assert(cp.cost == 0);
    free(set);
}

void test_gfx2_cp_state(void)
{
    surf_bind();
    surf_refusals();
    uni_set();
    unil_load();
    skipz_skips_arguments();
    state_resets_per_frame();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
