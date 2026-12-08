/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>

int guides_test(void);
int lift_test(void);
int vars_test(void);
int memory_test(void);
int sccp_test(void);
int gvn_test(void);
int licm_test(void);
int live_test(void);
int cost_test(void);
int alloc_test(void);
int budget_test(void);
int align_test(void);
int parity_test(void);
int edges_test(void);
int sched_test(void);
int order_test(void);
int tree_test(void);
int sink_test(void);

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

/* Builds the CFG, dominators and loops of the whole image. Returns ssa_cfg_build's result. */
static int analyse(SsaFunc *f, Image *im)
{
    int ok = ssa_cfg_build(f, im, 0, im->count);

    ssa_dom_compute(f);
    ssa_loops_find(f);
    return ok;
}

/* The block that holds entry i. */
static int block_at(const SsaFunc *f, int i)
{
    int b;

    for (b = 0; b < f->nblocks; b++) {
        if (i >= f->blocks[b].first && i < f->blocks[b].end) {
            return b;
        }
    }
    return -1;
}

static void straight_line(void)
{
    Image im;
    SsaFunc f;

    image_init(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_imm(&im, OP_LIT, 2);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    CHECK(f.nblocks == 1);
    CHECK(f.blocks[0].nsuccs == 0 && f.blocks[0].npreds == 0);
    CHECK(f.blocks[0].loop_depth == 0 && f.blocks[0].loop_header == -1);
    CHECK(f.blocks[0].idom == -1 && ssa_dominates(&f, 0, 0));
    ssa_func_free(&f);
    image_free(&im);
}

static void if_else_join(void)
{
    Image im;
    SsaFunc f;
    int other;
    int join;
    int j;

    image_init(&im);
    other = image_new_id(&im);
    join = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_ref(&im, OP_JMP, join, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 3);
    emit_label(&im, join);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    CHECK(f.nblocks == 4);
    j = block_at(&f, 6);
    CHECK(f.blocks[j].npreds == 2);
    CHECK(ssa_dominates(&f, 0, j) == 1);
    CHECK(f.blocks[j].idom == 0);
    CHECK(ssa_dominates(&f, 1, j) == 0 && ssa_dominates(&f, 2, j) == 0);
    CHECK(f.blocks[0].nsuccs == 2);
    CHECK(f.nrpo == 4 && f.rpo[0] == 0 && f.rpo[3] == j);
    ssa_func_free(&f);
    image_free(&im);
}

static void while_loop(void)
{
    Image im;
    SsaFunc f;
    int head;
    int out;
    int h;
    int body;
    int exit;

    image_init(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    emit_label(&im, head);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, out, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    CHECK(f.nblocks == 3);
    h = block_at(&f, 1);
    body = block_at(&f, 3);
    exit = block_at(&f, 5);
    CHECK(f.blocks[h].loop_depth == 1 && f.blocks[body].loop_depth == 1);
    CHECK(f.blocks[exit].loop_depth == 0 && f.blocks[exit].loop_header == -1);
    CHECK(f.blocks[body].loop_header == h && f.blocks[h].loop_header == h);
    CHECK(f.blocks[h].irreducible == 0);
    ssa_func_free(&f);
    image_free(&im);
}

static void nested_loops(void)
{
    Image im;
    SsaFunc f;
    int outer;
    int inner;
    int done;
    int inner_done;
    int inner_body;
    int outer_body;

    image_init(&im);
    outer = image_new_id(&im);
    inner = image_new_id(&im);
    done = image_new_id(&im);
    inner_done = image_new_id(&im);
    emit_label(&im, outer);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, done, 0);
    emit_label(&im, inner);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, inner_done, 0);
    emit_imm(&im, OP_LIT, 7);
    emit_ref(&im, OP_JMP, inner, 0);
    emit_label(&im, inner_done);
    emit_imm(&im, OP_LIT, 8);
    emit_ref(&im, OP_JMP, outer, 0);
    emit_label(&im, done);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    inner_body = block_at(&f, 6);
    outer_body = block_at(&f, 9);
    CHECK(f.blocks[inner_body].loop_depth == 2);
    CHECK(f.blocks[inner_body].loop_header == block_at(&f, 3));
    CHECK(f.blocks[outer_body].loop_depth == 1);
    CHECK(f.blocks[outer_body].loop_header == block_at(&f, 1));
    CHECK(f.blocks[block_at(&f, 3)].loop_depth == 2);
    CHECK(f.blocks[block_at(&f, 1)].loop_depth == 1);
    CHECK(f.blocks[block_at(&f, 11)].loop_depth == 0);
    ssa_func_free(&f);
    image_free(&im);
}

static void goto_irreducible(void)
{
    Image im;
    SsaFunc f;
    int a;
    int b;
    int ba;
    int bb;

    image_init(&im);
    a = image_new_id(&im);
    b = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, b, 0);
    emit_label(&im, a);
    emit_imm(&im, OP_LIT, 2);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, b, 0);
    emit_op(&im, OP_RET);
    emit_label(&im, b);
    emit_imm(&im, OP_LIT, 3);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, a, 0);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    ba = block_at(&f, 2);
    bb = block_at(&f, 8);
    CHECK(f.blocks[ba].irreducible == 1 && f.blocks[bb].irreducible == 1);
    CHECK(f.blocks[ba].loop_depth == 0 && f.blocks[bb].loop_depth == 0);
    CHECK(f.blocks[0].irreducible == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* A goto cycle inside a while loop: head: JZ out; JZ b; a: JZ b; JMP head; b: JZ a; JMP head.
 * a and b are irreducible; they still count in the loop of head (a pass that moves code out of
 * a loop must test irreducible itself). */
static void irreducible_in_loop(void)
{
    Image im;
    SsaFunc f;
    int ids[4];
    int i;

    image_init(&im);
    for (i = 0; i < 4; i++) {
        ids[i] = image_new_id(&im);
    }
    emit_imm(&im, OP_LIT, 1);
    emit_label(&im, ids[0]);
    emit_imm(&im, OP_LIT, 0);
    emit_ref(&im, OP_JZ, ids[3], 0);
    emit_imm(&im, OP_LIT, 0);
    emit_ref(&im, OP_JZ, ids[2], 0);
    for (i = 1; i < 3; i++) {
        emit_label(&im, ids[i]);
        emit_imm(&im, OP_LIT, 0);
        emit_ref(&im, OP_JZ, ids[3 - i], 0);
        emit_ref(&im, OP_JMP, ids[0], 0);
    }
    emit_label(&im, ids[3]);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 1);
    CHECK(f.blocks[block_at(&f, 6)].irreducible == 1);
    CHECK(f.blocks[block_at(&f, 10)].irreducible == 1);
    CHECK(f.blocks[block_at(&f, 6)].loop_header == block_at(&f, 1));
    CHECK(f.blocks[block_at(&f, 10)].loop_depth == 1);
    CHECK(f.blocks[0].irreducible == 0 && f.blocks[block_at(&f, 14)].irreducible == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* The code generator's table shape: LIT table; ADD; LOAD; JMPI, then the table's words. */
static void emit_switch(Image *im, int table, const int *targets, int count)
{
    int i;

    emit_imm(im, OP_LIT, 1);
    emit_ref(im, OP_LIT, table, 0);
    emit_op(im, OP_ADD);
    emit_op(im, OP_LOAD);
    emit_op(im, OP_JMPI);
    emit_label(im, table);
    for (i = 0; i < count; i++) {
        emit_ref(im, OP_WORD, targets[i], 0);
    }
}

static void switch_table(void)
{
    Image im;
    SsaFunc f;
    int ids[4];
    int targets[4];
    int i;

    image_init(&im);
    for (i = 0; i < 4; i++) {
        ids[i] = image_new_id(&im);
    }
    targets[0] = ids[0];
    targets[1] = ids[1];
    targets[2] = ids[3];
    targets[3] = ids[1];
    emit_switch(&im, image_new_id(&im), targets, 4);
    for (i = 0; i < 4; i++) {
        emit_label(&im, ids[i]);
        emit_imm(&im, OP_LIT, i);
        emit_op(&im, OP_RET);
    }
    CHECK(analyse(&f, &im) == 1);
    CHECK(f.nblocks == 6);
    CHECK(f.blocks[0].nsuccs == 3);
    CHECK(f.blocks[block_at(&f, 10)].npreds == 1);
    CHECK(f.blocks[block_at(&f, 13)].npreds == 1);
    CHECK(f.blocks[block_at(&f, 16)].npreds == 0);
    CHECK(f.blocks[block_at(&f, 19)].npreds == 1);
    CHECK(f.blocks[block_at(&f, 5)].npreds == 0 && f.blocks[block_at(&f, 5)].nsuccs == 0);
    CHECK(f.nrpo == 4);
    ssa_func_free(&f);
    image_free(&im);

    image_init(&im);
    for (i = 0; i < 2; i++) {
        ids[i] = image_new_id(&im);
    }
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_JMPI);
    emit_label(&im, ids[0]);
    emit_op(&im, OP_RET);
    CHECK(analyse(&f, &im) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* A partial CFG would let the optimizer discard a real path. Refuse targets missing from
 * this function both for a direct transfer and for a table containing an unresolved word. */
static void missing_targets(void)
{
    SsaFunc f;
    Image im;
    int ids[2];

    image_init(&im);
    ids[0] = image_new_id(&im);
    ids[1] = image_new_id(&im);
    emit_ref(&im, OP_JMP, ids[1], 0);
    CHECK(!analyse(&f, &im) && f.bad_branch);
    ssa_func_free(&f);
    image_free(&im);

    image_init(&im);
    ids[0] = image_new_id(&im);
    ids[1] = image_new_id(&im);
    emit_switch(&im, image_new_id(&im), ids, 2);
    emit_label(&im, ids[0]);
    emit_op(&im, OP_RET);
    CHECK(!analyse(&f, &im) && !f.bad_branch);
    ssa_func_free(&f);
    image_free(&im);
}

int shuffle_test(void);

int main(void)
{
    straight_line();
    if_else_join();
    while_loop();
    nested_loops();
    goto_irreducible();
    irreducible_in_loop();
    switch_table();
    missing_targets();
    failures += guides_test();
    failures += lift_test();
    failures += vars_test();
    failures += memory_test();
    failures += sccp_test();
    failures += gvn_test();
    failures += licm_test();
    failures += live_test();
    failures += cost_test();
    failures += alloc_test();
    failures += budget_test();
    failures += align_test();
    failures += parity_test();
    failures += edges_test();
    failures += sched_test();
    failures += order_test();
    failures += tree_test();
    failures += sink_test();
    failures += shuffle_test();
    if (failures != 0) {
        fprintf(stderr, "compiler SSA: %d failures\n", failures);
        return 1;
    }
    printf("compiler SSA: all cases PASS\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
