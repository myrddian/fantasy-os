/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>

/* Dead suffixes at calls in multiblock returning tails. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

/* Lift two word arguments into two stack positions. */
static int lift(SsaFunc *f, Image *im)
{
    static const int32_t offsets[] = {-4, -8};

    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = 2;
    f->result_words = 1;
    f->slots = offsets;
    f->nslots = 2;
    if (ssa_lift(f) != SSA_OK) {
        return -1;
    }
    ssa_live_compute(f);
    return ssa_alloc(f);
}

static void load_global(Image *im, int sym)
{
    emit_ref(im, OP_LIT, sym, 0);
    im->code[emit_op(im, OP_LOAD)].access = ACCESS_TRACKED;
}

/* Count drops between a block's label and its first use of op. */
static int drops_before(const Image *im, int label, Op op)
{
    int found = 0;
    int dropped = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        found |= im->code[i].op == OP_LABEL && im->code[i].ref == label;
        if (found && im->code[i].op == op) {
            return dropped;
        }
        dropped += found && im->code[i].op == OP_DROP;
    }
    return -1;
}

static void emit_call(Image *im)
{
    int call = emit_ref(im, OP_CALL, image_new_id(im), 0);

    im->code[call].effect = 1;
}

enum {
    TAIL_DIRECT,
    TAIL_BYPASS,
    TAIL_COPY,
    TAIL_TABLE,
    TAIL_INDIRECT,
};

static void emit_tail_call(Image *im, int shape)
{
    int call;

    if (shape != TAIL_INDIRECT) {
        emit_call(im);
        return;
    }
    load_global(im, image_new_id(im));
    emit_imm(im, OP_LIT, 3);
    emit_op(im, OP_ADD);
    emit_ref(im, OP_LIT, image_new_id(im), 0);
    call = emit_op(im, OP_CALLI);
    im->code[call].effect = 1;
    im->code[call].pop = 2;
}

static void emit_tail_branch(Image *im, int done, int shape)
{
    load_global(im, image_new_id(im));
    if (shape == TAIL_TABLE) {
        int table = image_new_id(im);
        int other = image_new_id(im);

        emit_ref(im, OP_LIT, table, 0);
        emit_op(im, OP_ADD);
        emit_op(im, OP_LOAD);
        emit_op(im, OP_JMPI);
        emit_label(im, table);
        emit_ref(im, OP_WORD, done, 0);
        emit_ref(im, OP_WORD, other, 0);
        emit_label(im, other);
    } else {
        emit_ref(im, OP_JZ, done, 0);
    }
    emit_call(im);
    if (shape == TAIL_COPY) {
        emit_imm(im, OP_LIT, 91);
        emit_imm(im, OP_STL, (uint32_t)-4);
    }
}

/* A common tail can close dead slots before its first call. Its return may use a lower slot.
 * A foreign entry, a value copy, a jump table or a use of the top slot requires the old depth. */
static void close_return_tail(int keep, int shape, int dropped)
{
    Image im;
    SsaFunc f;
    int root;
    int done;
    int slots;

    image_init(&im);
    root = image_new_id(&im);
    done = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 8);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_ref(&im, OP_JZ, root, 0);
    load_global(&im, image_new_id(&im));
    if (shape == TAIL_BYPASS) {
        emit_ref(&im, OP_JZ, done, 0);
    } else {
        emit_op(&im, OP_DROP);
    }
    emit_label(&im, root);
    emit_tail_call(&im, shape);
    emit_tail_branch(&im, done, shape);
    emit_label(&im, done);
    if (keep > 0) {
        emit_imm(&im, OP_LDL, (uint32_t)(-4 * keep));
    } else {
        emit_imm(&im, OP_LIT, 7);
    }
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);

    slots = lift(&f, &im);
    CHECK(slots >= 2);
    CHECK(ssa_lower(&f, &im) == slots);
    if (shape == TAIL_INDIRECT) {
        CHECK(drops_before(&im, root, OP_LOAD) == dropped);
        CHECK(drops_before(&im, root, OP_CALLI) == dropped);
    } else {
        CHECK(drops_before(&im, root, OP_CALL) == dropped);
    }
    ssa_func_free(&f);
    image_free(&im);
}

int close_test(void)
{
    close_return_tail(0, TAIL_DIRECT, 2);
    close_return_tail(1, TAIL_DIRECT, 1);
    close_return_tail(2, TAIL_DIRECT, 0);
    close_return_tail(0, TAIL_BYPASS, 0);
    close_return_tail(1, TAIL_COPY, 0);
    close_return_tail(0, TAIL_TABLE, 0);
    close_return_tail(0, TAIL_INDIRECT, 2);
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
