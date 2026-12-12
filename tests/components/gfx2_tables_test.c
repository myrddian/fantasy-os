/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/gfx2_pp.h"

#include <string.h>

/* ROWTAB and RTAB (§Commands, State; rulings D5 and D6). Slot 4 is an input-TRAM surface of
 * 4 bytes by 4 rows, slot 5 one in map RAM. */

#define COMMIT_COST 0x318
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)

enum { ENCODING = 1, DESCRIPTOR = 5, STATE = 9 };

static uint8_t *table_machine(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_slot(state, 4, 0, 0x00000100);
    gfx2_put_slot(state, 4, 1, 0x00040004);
    gfx2_put_slot(state, 4, 2, 4);
    gfx2_put_slot(state, 4, 3, 0x80000013);
    gfx2_put_slot(state, 5, 0, 0x00000100);
    gfx2_put_slot(state, 5, 1, 0x00040004);
    gfx2_put_slot(state, 5, 2, 4);
    gfx2_put_slot(state, 5, 3, 0x80000023);
    return state;
}

/* Commits the list on the table machine; *cost receives COMMIT_COST when given. */
static uint32_t commit_list(const uint32_t *list, uint32_t words, uint32_t *cost)
{
    uint8_t *state = table_machine();
    for (uint32_t i = 0; i < words; i++) {
        gfx2_put_list(state, i, list[i]);
    }
    uint32_t result = gfx2_commit(state);
    if (cost != NULL) {
        *cost = gfx2_reg(state, COMMIT_COST);
    }
    gfx2_free(state);
    return result;
}

/* Walks the list on a set with the two surfaces, leaving the CP in *cp. */
static uint32_t walk_list(const uint32_t *list, uint32_t words, Gfx2Cp *cp)
{
    static uint8_t set[CONS32_V2_SET_BYTES];
    memset(set, 0, sizeof set);
    for (uint32_t i = 0; i < words; i++) {
        gfx2_le_put(set + 4 * i, list[i]);
    }
    for (uint32_t slot = 4; slot <= 5; slot++) {
        uint8_t *words = set + CONS32_V2_LIST_BYTES + 64 * slot;
        gfx2_le_put(words + 4, 0x00040004);
        gfx2_le_put(words + 8, 4);
        gfx2_le_put(words + 12, slot == 4 ? 0x80000013 : 0x80000023);
    }
    gfx2_cp_reset(cp, set);
    uint8_t *state = gfx2_machine();
    uint32_t index;
    uint32_t code = gfx2_walk(cp, state, &index);
    gfx2_free(state);
    return code;
}

static void rowtab_bind(void)
{
    const uint32_t list[] = {0x10000402, 0x14010102, 0x00000000, 0};
    uint32_t cost = 0;
    assert(commit_list(list, 4, &cost) == 0);
    assert(cost == 4167);

    Gfx2Cp cp;
    assert(walk_list(list, 4, &cp) == 0);
    assert(cp.rowtab.slot == 4 && cp.rowtab.first == 0 && cp.rowtab.count == 1);
    assert(cp.rowtab.enabled);

    const uint32_t moved[] = {0x10000402, 0x14010102, 0x00000000, 0x10000502, 0};
    assert(walk_list(moved, 5, &cp) == 0);
    assert(cp.rowtab.slot == 4);

    const uint32_t wide[] = {0x10000402, 0x14010102, 0x0000001a, 0}; /* U26, k 1 */
    assert(walk_list(wide, 4, &cp) == 0 && cp.rowtab.first == 26);
}

static void rowtab_disable(void)
{
    const uint32_t list[] = {0x14010002, 0x00000000, 0};
    uint32_t cost = 0;
    assert(commit_list(list, 3, &cost) == 0);
    assert(cost == 4163);

    Gfx2Cp cp;
    const uint32_t after[] = {0x10000402, 0x14010102, 0, 0x14010002, 0x00000015, 0};
    assert(walk_list(after, 6, &cp) == 0);
    assert(!cp.rowtab.enabled && cp.rowtab.slot == 0 && cp.rowtab.first == 0 &&
           cp.rowtab.count == 0);
}

static void rowtab_codes(void)
{
    const uint32_t encodings[][2] = {
        {0x14010108, 0}, {0x14010302, 0}, {0x14010102, 0x20}, {0x14010102, 0x800},
        {0x14010102, 0x715}, {0x14010002, 0x20}, {0x14018002, 0},
    };
    for (uint32_t i = 0; i < sizeof encodings / sizeof encodings[0]; i++) {
        const uint32_t list[] = {0x10000402, encodings[i][0], encodings[i][1], 0};
        assert(commit_list(list, 4, NULL) == RESULT(ENCODING, 1));
    }
    const uint32_t eight[] = {0x14010102, 0x0000071b, 0}; /* U27, k 8: past U27 */
    assert(commit_list(eight, 3, NULL) == RESULT(ENCODING, 0));
    const uint32_t edge[] = {0x10000402, 0x14010102, 0x0000031a, 0}; /* U26, k 4: 30 > 28 */
    assert(commit_list(edge, 4, NULL) == RESULT(ENCODING, 1));
    const uint32_t fits[] = {0x10000402, 0x14010102, 0x0000011a, 0}; /* U26, k 2 */
    assert(commit_list(fits, 4, NULL) == RESULT(STATE, 1));

    const uint32_t unbound[] = {0x14010102, 0, 0};
    assert(commit_list(unbound, 3, NULL) == RESULT(STATE, 0));
    const uint32_t map[] = {0x10000502, 0x14010102, 0, 0};
    assert(commit_list(map, 4, NULL) == RESULT(STATE, 1));
    const uint32_t two[] = {0x10000402, 0x14010102, 0x00000100, 0};
    assert(commit_list(two, 4, NULL) == RESULT(STATE, 1));
}

static void rtab_bind(void)
{
    const uint32_t list[] = {0x15000128, 0};
    uint32_t cost = 0;
    assert(commit_list(list, 2, &cost) == 0);
    assert(cost == 4163);

    Gfx2Cp cp;
    assert(walk_list(list, 2, &cp) == 0);
    assert(cp.remap[1] == 40 && cp.remap[0] == 0 && cp.remap[2] == 0 && cp.remap[3] == 0);

    const uint32_t last[] = {0x150000FC, 0};
    assert(commit_list(last, 2, NULL) == 0);
    const uint32_t over[] = {0x150000FD, 0};
    assert(commit_list(over, 2, NULL) == RESULT(DESCRIPTOR, 0));
    const uint32_t low[] = {0x1500001F, 0};
    assert(commit_list(low, 2, NULL) == RESULT(DESCRIPTOR, 0));
    const uint32_t reserved[] = {0x15000428, 0};
    assert(commit_list(reserved, 2, NULL) == RESULT(ENCODING, 0));
    const uint32_t len[] = {0x15010028, 0, 0};
    assert(commit_list(len, 3, NULL) == RESULT(ENCODING, 0));
}

/* A program holding REMAP R0, R0, T1 passes the draw's binding check only once T1 is bound. */
static void remap_needs_table(void)
{
    static uint8_t set[CONS32_V2_SET_BYTES];
    memset(set, 0, sizeof set);
    gfx2_le_put(set + CONS32_V2_LIST_BYTES + 64 * 32 + 4, GFX2_ALUI(GFX2_AOP_REMAP, 0, 0, 1));
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    cp.program = (Gfx2Program){32, 1, 1};
    assert(gfx2_program_bound(&cp) == STATE);
    cp.remap[0] = 40;
    assert(gfx2_program_bound(&cp) == STATE);
    cp.remap[1] = 40;
    assert(gfx2_program_bound(&cp) == 0);
}

void test_gfx2_tables(void)
{
    rowtab_bind();
    rowtab_disable();
    rowtab_codes();
    rtab_bind();
    remap_needs_table();
}
