/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>
#include <string.h>

/* Tree order in step 4's schedule (compiler/ssa_settle.c, compiler/ssa_sched.c): a leaf (a slot
 * value or a constant) before a temporary is pushed early, where that temporary's tree starts, so
 * the operation takes both in place and the temporary needs no slot. Leaves nest outermost first,
 * a call made inside the tree runs with the leaf under its arguments, and a leaf made inside the
 * tree is not moved: the operation falls back to the reversed order and a SWAP. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t offsets[2] = { -4, -8 };

/* The prologue of every case: a in -4 and b in -8, both arguments. */
static void begin(Image *im)
{
    image_init(im);
    emit_imm(im, OP_ENTER, 8);
    emit_imm(im, OP_STL, (uint32_t)-8);
    emit_imm(im, OP_STL, (uint32_t)-4);
}

static void finish(Image *im)
{
    emit_op(im, OP_LEAVE);
    emit_op(im, OP_RET);
}

static int lift(SsaFunc *f, Image *im, int results)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = 2;
    f->result_words = results;
    f->slots = offsets;
    f->nslots = 2;
    if (ssa_lift(f) != SSA_OK) {
        return -1;
    }
    ssa_live_compute(f);
    return ssa_alloc(f);
}

/* The step of the first operation with code in block 0, or NULL. */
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

static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* The index in im of the first op with imm, from i on, or -1. */
static int find(const Image *im, int i, Op op, uint32_t imm)
{
    for (; i < im->count; i++) {
        if (im->code[i].op == op && im->code[i].imm == imm) {
            return i;
        }
    }
    return -1;
}

/* return 7 - (b - (a + 3)): both leaves go where a + 3 starts, the outer one first, and neither
 * SUB needs a SWAP or a slot. */
static void nested(void)
{
    Image im;
    SsaFunc f;
    const SsaStep *add;
    int lit7;

    begin(&im);
    emit_imm(&im, OP_LIT, 7);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 3);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_SUB);
    emit_op(&im, OP_SUB);
    finish(&im);
    CHECK(lift(&f, &im, 1) >= 0);
    add = step_of(&f, OP_ADD);
    CHECK(add != NULL && add->npre == 2);
    if (add != NULL && add->npre == 2) {
        CHECK(add->pre[0].src == SSA_SRC_REMAKE && f.ops[add->pre[0].value].imm == 7);
        CHECK(add->pre[1].src == SSA_SRC_SLOT && f.ops[add->pre[1].value].code == SSA_PARAM);
        CHECK(add->uses[0].src == SSA_SRC_SLOT && add->uses[1].src == SSA_SRC_REMAKE);
        CHECK(f.alloc->temps[add->op] == 0 && ssa_sched_under(f.alloc, add) == 2);
    }
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_SWAP) == 0 && count_op(&im, OP_PUT) == 1 && count_op(&im, OP_SUB) == 2);
    lit7 = find(&im, 0, OP_LIT, 7);
    CHECK(lit7 >= 0 && find(&im, lit7, OP_LIT, 3) > lit7 + 2);
    ssa_func_free(&f);
    image_free(&im);
}

/* return 5 - f(a): the 5 is pushed before the call's argument, so the call runs over it. */
static void across_call(void)
{
    Image im;
    SsaFunc f;
    const SsaStep *call;
    int at;
    int lit5;

    begin(&im);
    emit_imm(&im, OP_LIT, 5);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    at = emit_ref(&im, OP_CALL, image_new_id(&im), 0);
    im.code[at].effect = 1;
    im.code[at].pop = 1;
    im.code[at].push = 1;
    emit_op(&im, OP_SUB);
    finish(&im);
    CHECK(lift(&f, &im, 1) >= 0);
    call = step_of(&f, OP_CALL);
    CHECK(call != NULL && call->npre == 1);
    if (call != NULL && call->npre == 1) {
        CHECK(call->pre[0].src == SSA_SRC_REMAKE && ssa_sched_under(f.alloc, call) == 1);
    }
    CHECK(ssa_lower(&f, &im) >= 0);
    lit5 = find(&im, 0, OP_LIT, 5);
    CHECK(lit5 >= 0 && lit5 < find(&im, 0, OP_CALL, 0));
    CHECK(count_op(&im, OP_SWAP) == 0 && count_op(&im, OP_PUT) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* g(1, b, a << 2), a call with three words: both leaves go before the shift. */
static void three_words(void)
{
    Image im;
    SsaFunc f;
    const SsaStep *shl;
    const SsaStep *call;
    int at;

    begin(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 2);
    emit_op(&im, OP_SHL);
    at = emit_ref(&im, OP_CALL, image_new_id(&im), 0);
    im.code[at].effect = 1;
    im.code[at].pop = 3;
    im.code[at].push = 0;
    finish(&im);
    CHECK(lift(&f, &im, 0) >= 0);
    shl = step_of(&f, OP_SHL);
    call = step_of(&f, OP_CALL);
    CHECK(shl != NULL && shl->npre == 2 && call != NULL);
    if (call != NULL) {
        CHECK(call->nuses == 3 && ssa_sched_stacked(call) == 3 && ssa_sched_under(f.alloc, call) == 0);
    }
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_PUT) == 0 && count_op(&im, OP_SWAP) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* v - (*a + v) with v = *b made after *a: v cannot be pushed before *a, so the SUB takes the sum
 * in place, pushes v after it and swaps the two. */
static void made_inside(void)
{
    Image im;
    SsaFunc f;
    const SsaStep *sub;
    int k;

    begin(&im);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LOAD);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_LOAD);
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ROT);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_SUB);
    finish(&im);
    CHECK(lift(&f, &im, 1) >= 0);
    sub = step_of(&f, OP_SUB);
    CHECK(sub != NULL && sub->order == SSA_ORDER_SWAP && sub->uses[0].src == SSA_SRC_STACK);
    for (k = 0; k < f.alloc->sched[0].n; k++) {
        CHECK(f.alloc->sched[0].steps[k].npre == 0);
    }
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_SWAP) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

int tree_test(void)
{
    nested();
    across_call();
    three_words();
    made_inside();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
