/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>
#include <string.h>

/* Operand order in step 4's schedule (compiler/ssa_sched.c): an operation whose first operand is
 * a leaf (a slot value or a constant) and whose second is a temporary on top takes the temporary
 * in place. A commutative operation pushes the leaf after it and needs nothing more, and LT and GT
 * do the same and become each other. Any other operation takes the leaf in place too, pushed
 * before the temporary's tree (tree order), and needs no SWAP. The temporary then needs no slot,
 * so the lowering writes no PUT and PICK for it. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t offsets[2] = { -4, -8 };

static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* From a and b, with the leaf first:  return LEAF op (a + 3);
 *   ENTER 8; STL -8; STL -4; LEAF; LDL -4; LIT 3; ADD; op; LEAVE; RET
 * where LEAF is LDL -8 (b) when constant is 0, else LIT constant. */
static void build(Image *im, Op op, int constant)
{
    image_init(im);
    emit_imm(im, OP_ENTER, 8);
    emit_imm(im, OP_STL, (uint32_t)-8);
    emit_imm(im, OP_STL, (uint32_t)-4);
    if (constant != 0) {
        emit_imm(im, OP_LIT, (uint32_t)constant);
    } else {
        emit_imm(im, OP_LDL, (uint32_t)-8);
    }
    emit_imm(im, OP_LDL, (uint32_t)-4);
    emit_imm(im, OP_LIT, 3);
    emit_op(im, OP_ADD);
    emit_op(im, op);
    emit_op(im, OP_LEAVE);
    emit_op(im, OP_RET);
}

/* The step of the operation with code in block 0, or NULL. */
static const SsaStep *step_of(const SsaFunc *f, int code)
{
    const SsaSched *s = &f->alloc->sched[0];
    int j;

    for (j = 0; j < s->n; j++) {
        if (f->ops[s->steps[j].op].code == code) {
            return &s->steps[j];
        }
    }
    return NULL;
}

/* Lifts, allocates and lowers LEAF op (a + 3), and checks that a + 3 stays in place with the leaf
 * pushed after it as order says, or with early set before a + 3, and that the lowered code has no
 * SWAP, no op when it is emitted as written, and one PUT (the return's). */
static void reversed(Op op, int constant, int order, Op written, int early)
{
    Image im;
    SsaFunc f;
    const SsaStep *s;
    const SsaStep *add;

    build(&im, op, constant);
    ssa_cfg_build(&f, &im, 0, im.count);
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    f.arg_words = 2;
    f.result_words = 1;
    f.slots = offsets;
    f.nslots = 2;
    CHECK(ssa_lift(&f) == SSA_OK);
    ssa_live_compute(&f);
    CHECK(ssa_alloc(&f) >= 0);
    s = step_of(&f, op);
    add = step_of(&f, OP_ADD);
    CHECK(s != NULL && add != NULL);
    if (s != NULL && add != NULL && !early) {
        CHECK(f.live->temp[add->op] && add->result == SSA_RES_STACK && add->npre == 0);
        CHECK(s->nuses == 2 && s->uses[0].value == add->op && s->uses[0].src == SSA_SRC_STACK);
        CHECK(s->uses[1].src == (constant != 0 ? SSA_SRC_REMAKE : SSA_SRC_SLOT));
        CHECK(s->order == order && ssa_sched_stacked(s) == 1);
    } else if (s != NULL && add != NULL) {
        CHECK(f.live->temp[add->op] && add->result == SSA_RES_STACK && add->npre == 1);
        CHECK(s->nuses == 2 && s->uses[1].value == add->op && ssa_sched_stacked(s) == 2);
        CHECK(add->npre == 1 && add->pre[0].value == s->uses[0].value);
        CHECK(add->npre == 1 && add->pre[0].src == (constant != 0 ? SSA_SRC_REMAKE : SSA_SRC_SLOT));
        CHECK(s->order == order);
    }
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_SWAP) == 0);
    CHECK(count_op(&im, written) == 1);
    CHECK(written == op || count_op(&im, op) == 0);
    CHECK(count_op(&im, OP_PUT) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

int order_test(void)
{
    reversed(OP_MUL, 0, SSA_ORDER_SAME, OP_MUL, 0);
    reversed(OP_AND, 5, SSA_ORDER_SAME, OP_AND, 0);
    reversed(OP_EQ, 5, SSA_ORDER_SAME, OP_EQ, 0);
    reversed(OP_SUB, 0, SSA_ORDER_SAME, OP_SUB, 1);
    reversed(OP_ULT, 5, SSA_ORDER_SAME, OP_ULT, 1);
    reversed(OP_LE, 0, SSA_ORDER_SAME, OP_LE, 1);
    reversed(OP_LT, 5, SSA_ORDER_FLIP, OP_GT, 0);
    reversed(OP_GT, 0, SSA_ORDER_FLIP, OP_LT, 0);
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
