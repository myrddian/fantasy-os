/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

/* The command processor's walker: FENCE, the opcode table, SKIPZ counts and the frame run. */

#define ZERO_COST UINT32_C(4161)
#define COMMIT_COST 0x318
#define FRAME_COST 0x328
#define FRAME_STARTED 0x320
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)

enum { ENCODING = 1, TARGET, NESTING, CAP };

/* Writes a list from index 0 and commits it. Returns COMMIT_RESULT. */
static uint32_t commit_list(uint8_t *state, const uint32_t *list, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        gfx2_put_list(state, i, list[i]);
    }
    return gfx2_commit(state);
}

static uint32_t list_result(const uint32_t *list, uint32_t words)
{
    uint8_t *state = gfx2_machine();
    uint32_t result = commit_list(state, list, words);
    free(state);
    return result;
}

static uint32_t list_cost(const uint32_t *list, uint32_t words)
{
    uint8_t *state = gfx2_machine();
    assert(commit_list(state, list, words) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);
    free(state);
    return cost;
}

static void walk_fence(void)
{
    const uint32_t fence[] = {0x40000000, 0};
    assert(list_result(fence, 2) == 0);
    assert(list_cost(fence, 2) == 4162);
    const uint32_t imm[] = {0x40000001, 0};
    assert(list_result(imm, 2) == RESULT(ENCODING, 0));
    const uint32_t len[] = {0x40010000, 0, 0};
    assert(list_result(len, 3) == RESULT(ENCODING, 0));
}

/* Opcodes that stay invalid in stage 3. Stage 4 removes its opcodes from this table as it
 * implements them. */
static const uint32_t reserved_opcodes[] = {0x11, 0x14, 0x15, 0x20, 0x21,
                                           0x22, 0x23, 0x38, 0x42, 0xff};

static void walk_reserved_opcodes(void)
{
    const uint32_t signal[] = {0x41000000, 0};
    assert(list_result(signal, 2) == RESULT(ENCODING, 0));
    const uint32_t fenced[] = {0x40000000, 0x41000000, 0};
    assert(list_result(fenced, 3) == RESULT(ENCODING, 1));
    for (uint32_t i = 0; i < sizeof reserved_opcodes / sizeof reserved_opcodes[0]; i++) {
        const uint32_t list[] = {reserved_opcodes[i] << 24, 0};
        assert((list_result(list, 2) & 0xffu) == ENCODING);
    }
}

static void walk_skip_counts(void)
{
    /* SKIPZ 2, the skipped FENCE nothing, END 1. Run, the FENCE adds 1. */
    const uint32_t list[] = {0x06000020, 0x40000000, 0};
    uint8_t *state = gfx2_machine();
    assert(commit_list(state, list, 3) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4163);
    gfx2_put_slot(state, 32, 3, 1);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 4164);
    free(state);
}

static void walk_stage1_unchanged(void)
{
    const uint32_t zero[] = {0};
    assert(list_cost(zero, 1) == ZERO_COST);
    const uint32_t backward[] = {0x01000002, 0, 0x01000001};
    assert(list_result(backward, 3) == RESULT(TARGET, 2));
    const uint32_t nested[] = {0x040000ff, 0x040000ff, 0x05000000, 0x05000000, 0};
    assert(list_result(nested, 5) == RESULT(CAP, 2));
    const uint32_t end_in_loop[] = {0x04000002, 0};
    assert(list_result(end_in_loop, 2) == RESULT(NESTING, 1));
}

static void execute_cost_matches(void)
{
    /* LOOP 3 { FENCE }, CALL 5, END, then the routine FENCE, RET: 1 + 3 × 2 + 2 + 1 + 2 + 1. */
    const uint32_t list[] = {0x04000003, 0x40000000, 0x05000000, 0x02000005,
                             0,          0x40000000, 0x03000000};
    uint8_t *state = gfx2_machine();
    assert(commit_list(state, list, 7) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);
    assert(cost == ZERO_COST + 12);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_frame_state(state) == 1);
    assert(gfx2_reg(state, FRAME_COST) == cost);

    /* The frame completes, and the next vertical blank restarts the same list. */
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_STARTED) == 2 && gfx2_frame_state(state) == 1);
    assert(gfx2_reg(state, FRAME_COST) == cost);
    assert(cons32_devices_valid(state) == 1);
    free(state);
}

void test_gfx2_walk(void)
{
    walk_fence();
    walk_reserved_opcodes();
    walk_skip_counts();
    walk_stage1_unchanged();
    execute_cost_matches();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
