/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"
#include "value_guides.h"

#include <stdio.h>

/* The cost model (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 4): a constant
 * is re-made at each use, an expression-shaped value stays a temporary, a value used again sits
 * in a stack slot, and only one whose slot would push the stack well past the 64-entry buffer,
 * itself or under the calls it is live across, goes to the frame, or is re-made when it is the
 * address of a frame word. */

/* The function's own words that fill the buffer above the callers' expected words. */
#define FULL (VALUE_STACK_ENTRIES - VALUE_SSA_ENTRY_DEPTH)

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t slot_n[1] = { -4 };

/* Analyses and lifts the whole image, then computes liveness. */
static SsaRefusal lift(SsaFunc *f, Image *im, int args, int results)
{
    SsaRefusal r;

    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = results;
    f->slots = slot_n;
    f->nslots = 1;
    r = ssa_lift(f);
    if (r == SSA_OK) {
        ssa_live_compute(f);
    }
    return r;
}

/* The first operation of code in block b, or -1. */
static int find_in(const SsaFunc *f, int b, int code)
{
    int i;

    for (i = 0; i < f->blocks[b].nops; i++) {
        if (f->ops[f->blocks[b].ops[i]].code == code) {
            return f->blocks[b].ops[i];
        }
    }
    return -1;
}

/* LIT 5; LIT g; ADD; RET: a number and a symbol's address are both re-made. */
static void constants(void)
{
    Image im;
    SsaFunc f;
    int g;
    int i;

    image_init(&im);
    g = image_new_id(&im);
    emit_imm(&im, OP_LIT, 5);
    emit_ref(&im, OP_LIT, g, 0);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    for (i = 0; i < 2; i++) {
        CHECK(f.ops[f.blocks[0].ops[i]].code == OP_LIT);
        CHECK(ssa_cost_choose(&f, f.blocks[0].ops[i], 0, 0, 0, 0, 0) == SSA_HOME_REMAKE);
        CHECK(ssa_cost_choose(&f, f.blocks[0].ops[i], 63, 63, 0, 0, 0) == SSA_HOME_REMAKE);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT g; LOAD; LIT 1; ADD; RET: the load is used once, next in stack order. */
static void expression(void)
{
    Image im;
    SsaFunc f;
    int g;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    load = find_in(&f, 0, OP_LOAD);
    CHECK(load >= 0 && ssa_cost_choose(&f, load, 0, 0, 0, 0, 0) == SSA_HOME_TEMP);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT g; LOAD; DUP; ADD; RET: the load is used twice in straight code, which the frame would
 * cost 8 clocks more than a slot. Its slot costs nothing while the stack fits over the callers'
 * VALUE_SSA_ENTRY_DEPTH words, then 6 clocks for its one word past the buffer; past PICK's reach it goes to
 * the frame, however shallow the stack. */
static void twice(void)
{
    Image im;
    SsaFunc f;
    int g;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    load = find_in(&f, 0, OP_LOAD);
    CHECK(load >= 0 && f.live->uses[load] == 2);
    CHECK(ssa_cost_choose(&f, load, 0, 0, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 10, 10, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 20, 20, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 62, 62, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 63, 63, 0, 0, 0) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, load, 63, 0, 0, 0, 0) == SSA_HOME_FRAME);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  do { h = 3 * g; } while (n);
 *   STL -4; head: LIT g; LOAD; DUP; DUP; ADD; ADD; LIT h; STORE; LDL -4; JZ head; RET
 * The load is used three times in the loop: a slot, whose word past the buffer costs less than
 * the frame, unless no PICK reaches it. The argument n is used once, by the loop's JZ, and held
 * across the loop: past the buffer there, its spills at the loop's weight outweigh the frame, and
 * so do the spills of a deep callee in the loop, 6 clocks at weight 8 a call. The
 * reach of its PICK decides only near or far; the stack's total depth decides the spills. The
 * function has no frame of its own, so a frame word would also cost ENTER and LEAVE, 22 clocks,
 * which keeps n in its slot against a charge of 30. */
static void loop_uses(void)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int head;
    int load;
    int n;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_LIT, h, 0);
    im.code[emit_op(&im, OP_STORE)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_ref(&im, OP_JZ, head, 0);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1, 0) == SSA_OK);
    CHECK(f.nblocks == 3 && f.blocks[1].loop_depth == 1);
    load = find_in(&f, 1, OP_LOAD);
    CHECK(load >= 0 && f.live->uses[load] == 3 && f.live->weight[load] == 24);
    CHECK(ssa_cost_choose(&f, load, 2, 2, 1, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 40, 40, 1, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 63, 63, 1, 0, 0) == SSA_HOME_FRAME);
    n = f.blocks[0].params[0];
    CHECK(f.live->uses[n] == 1 && f.live->weight[n] == 8 && !f.live->temp[n]);
    CHECK(ssa_cost_choose(&f, n, 10, FULL - 2, 1, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, n, 20, FULL, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, n, 20, FULL, 1, 0, 0) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, n, 2, FULL, 1, 0, 0) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, n, 40, 2, 1, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, n, 2, 2, 1, 6 * 8, 0) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, n, 2, 2, 1, 6, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_frame_fixed(&f) == 22);
    CHECK(ssa_cost_choose(&f, n, 2, 2, 1, 30, 0) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, n, 2, 2, 1, 30, ssa_cost_frame_fixed(&f)) == SSA_HOME_SLOT);
    ssa_func_free(&f);
    image_free(&im);
}

/* LEAL -8; DUP; LOAD; SWAP; LIT 4; ADD; LOAD; ADD; RET: the address of a frame word, used twice.
 * It keeps a slot where one fits; where the frame would be its home it is made again at each use,
 * a 2-clock LEAL against an STL and a 4-clock LDL. The function keeps its frame for the address,
 * so a value sent to the frame adds no ENTER and LEAVE. */
static void address(void)
{
    Image im;
    SsaFunc f;
    int leal;

    image_init(&im);
    emit_imm(&im, OP_LEAL, (uint32_t)-8);
    emit_op(&im, OP_DUP);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_SWAP);
    emit_imm(&im, OP_LIT, 4);
    emit_op(&im, OP_ADD);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    leal = find_in(&f, 0, OP_LEAL);
    CHECK(leal >= 0 && f.live->uses[leal] == 2 && !f.live->temp[leal]);
    CHECK(ssa_cost_choose(&f, leal, 0, 0, 0, 0, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, leal, 63, 0, 0, 0, 0) == SSA_HOME_REMAKE);
    CHECK(ssa_cost_choose(&f, leal, 2, 2, 0, 1000, 0) == SSA_HOME_REMAKE);
    CHECK(ssa_cost_frame_fixed(&f) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

int cost_test(void)
{
    constants();
    expression();
    twice();
    loop_uses();
    address();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
