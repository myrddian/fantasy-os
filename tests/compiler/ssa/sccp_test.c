/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>

/* Constant propagation, folding and dead code (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md, step 3): folds follow CONS-32 arithmetic, a constant reaches through a join, a branch
 * on a constant loses its dead arm, and only pure unused values go. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static SsaRefusal lift(SsaFunc *f, Image *im, int args, int results)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = results;
    return ssa_lift(f);
}

static uint32_t fold(int code, uint32_t a, uint32_t b)
{
    uint32_t r = 0xdeadbeefu;

    CHECK(ssa_fold(code, a, b, &r) == 1);
    return r;
}

/* spec/isa/native-v2.md: shifts take bits 4:0 of n, DIV and MOD truncate toward zero, INT_MIN DIV
 * -1 is INT_MIN, compares give 0 or 1. */
static void folds(void)
{
    uint32_t r;

    CHECK(fold(OP_ADD, 0xffffffffu, 2) == 1);
    CHECK(fold(OP_SUB, 0, 1) == 0xffffffffu);
    CHECK(fold(OP_MUL, 0x10000u, 0x10000u) == 0);
    CHECK(fold(OP_SHL, 1, 33) == 2);
    CHECK(fold(OP_SHR, 0x80000000u, 31) == 1);
    CHECK(fold(OP_SHR, 0x80000000u, 0xffffffffu) == 1);
    CHECK(fold(OP_SAR, 0x80000000u, 4) == 0xf8000000u);
    CHECK(fold(OP_SAR, 0x40000000u, 36) == 0x04000000u);
    CHECK(fold(OP_DIV, (uint32_t)-7, 2) == (uint32_t)-3);
    CHECK(fold(OP_MOD, (uint32_t)-7, 2) == (uint32_t)-1);
    CHECK(fold(OP_MOD, 7, (uint32_t)-2) == 1);
    CHECK(fold(OP_DIV, 0x80000000u, 0xffffffffu) == 0x80000000u);
    CHECK(fold(OP_MOD, 0x80000000u, 0xffffffffu) == 0);
    CHECK(fold(OP_DIVU, 0xfffffffeu, 2) == 0x7fffffffu);
    CHECK(fold(OP_MODU, 0xffffffffu, 10) == 5);
    CHECK(fold(OP_EQ, 3, 3) == 1 && fold(OP_EQ, 3, 4) == 0);
    CHECK(fold(OP_ULT, 1, 0xffffffffu) == 1 && fold(OP_LT, 1, 0xffffffffu) == 0);
    CHECK(fold(OP_GT, 1, 0xffffffffu) == 1 && fold(OP_LE, 5, 5) == 1 && fold(OP_LE, 6, 5) == 0);
    CHECK(fold(OP_AND, 0xf0u, 0x3cu) == 0x30u && fold(OP_OR, 1, 2) == 3 && fold(OP_XOR, 3, 1) == 2);
    CHECK(fold(OP_NEG, 1, 0) == 0xffffffffu && fold(OP_NOT, 0, 0) == 0xffffffffu);
    CHECK(ssa_fold(OP_DIV, 7, 0, &r) == 0 && ssa_fold(OP_MOD, 7, 0, &r) == 0);
    CHECK(ssa_fold(OP_DIVU, 7, 0, &r) == 0 && ssa_fold(OP_MODU, 7, 0, &r) == 0);
    CHECK(ssa_fold(OP_LOAD, 7, 0, &r) == 0 && ssa_fold(OP_CALL, 7, 1, &r) == 0);
}

/* The code of block b's last operation, or -1. */
static int find_last(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];

    return block->nops > 0 ? f->ops[block->ops[block->nops - 1]].code : -1;
}

/* The return's operand, after the passes. */
static const SsaOp *returned(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaOp *ret = &f->ops[block->ops[block->nops - 1]];

    return ret->code == OP_RET && ret->nargs == 1 ? &f->ops[ret->args[0]] : NULL;
}

/*   JZ else; LIT 4; JMP join; else: LIT 4; join: LIT 1; SHL; RET   (c ? 4 : 4) * 2 */
static void join_constant(void)
{
    Image im;
    SsaFunc f;
    const SsaOp *r;
    int other = 0;
    int join = 0;

    image_init(&im);
    other = image_new_id(&im);
    join = image_new_id(&im);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 4);
    emit_ref(&im, OP_JMP, join, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 4);
    emit_label(&im, join);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_SHL);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1, 1) == SSA_OK);
    CHECK(f.blocks[3].nparams == 1);
    CHECK(ssa_sccp(&f) >= 2);
    CHECK(f.folded == 2 && f.branches == 0);
    r = returned(&f, 3);
    CHECK(r != NULL && r->code == OP_LIT && r->nargs == 0 && r->kind == OPND_IMM && r->imm == 8);
    CHECK(ssa_dce(&f) >= 3);
    CHECK(f.blocks[3].nparams == 0 && f.blocks[3].nops == 2);
    CHECK(f.blocks[1].nops == 1 && f.ops[f.blocks[1].ops[0]].code == OP_JMP);
    CHECK(f.blocks[2].nops == 0);
    CHECK(f.blocks[0].nops == 1 && f.ops[f.blocks[0].ops[0]].code == OP_JZ);
    ssa_func_free(&f);
    image_free(&im);
}

/*   LIT cond; JZ taken; LIT 10; RET; taken: LIT 20; RET */
static void constant_branch(uint32_t cond)
{
    Image im;
    SsaFunc f;
    const SsaOp *r;
    int taken = 0;
    int live = cond == 0 ? 2 : 1;

    image_init(&im);
    taken = image_new_id(&im);
    emit_imm(&im, OP_LIT, cond);
    emit_ref(&im, OP_JZ, taken, 0);
    emit_imm(&im, OP_LIT, 10);
    emit_op(&im, OP_RET);
    emit_label(&im, taken);
    emit_imm(&im, OP_LIT, 20);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(ssa_sccp(&f) == 1 && f.branches == 1);
    CHECK(f.nrpo == 2 && f.rpo_index[3 - live] < 0 && f.rpo_index[live] == 1);
    CHECK(f.blocks[0].nsuccs == 1 && f.blocks[0].succs[0] == live);
    CHECK(f.blocks[live].npreds == 1 && f.blocks[live].idom == 0);
    CHECK(f.blocks[3 - live].npreds == 0 && f.blocks[3 - live].nsuccs == 0);
    if (cond == 0) {
        CHECK(f.blocks[0].nops == 2 && f.ops[f.blocks[0].ops[1]].code == OP_JMP);
        CHECK(f.ops[f.blocks[0].ops[1]].nargs == 0 && f.ops[f.blocks[0].ops[1]].insn < 0);
    } else {
        CHECK(f.blocks[0].nops == 1);
    }
    CHECK(ssa_dce(&f) == 1);
    CHECK(f.blocks[0].nops == (cond == 0 ? 1 : 0));
    r = returned(&f, live);
    CHECK(r != NULL && r->imm == (cond == 0 ? 20u : 10u));
    ssa_func_free(&f);
    image_free(&im);
}

/*   LIT cond; JZ next; next: LIT 5; RET: the target is the next block too, its one successor. */
static void jump_to_next(uint32_t cond)
{
    Image im;
    SsaFunc f;
    const SsaOp *r;
    int next;

    image_init(&im);
    next = image_new_id(&im);
    emit_imm(&im, OP_LIT, cond);
    emit_ref(&im, OP_JZ, next, 0);
    emit_label(&im, next);
    emit_imm(&im, OP_LIT, 5);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(f.blocks[0].nsuccs == 1);
    CHECK(ssa_sccp(&f) == 1 && f.branches == 1);
    CHECK(f.nrpo == 2 && f.rpo_index[1] == 1 && f.blocks[1].npreds == 1);
    CHECK(f.blocks[0].nsuccs == 1 && f.blocks[0].succs[0] == 1);
    r = returned(&f, 1);
    CHECK(r != NULL && r->imm == 5);
    ssa_func_free(&f);
    image_free(&im);
}

/*   JMP last; back: LIT 9; RET; last: LIT cond; JZ back   (the JZ ends the function)
 * A nonzero constant would fall out of the function, so that JZ stays as it is. */
static void jump_at_end(uint32_t cond)
{
    Image im;
    SsaFunc f;
    int back;
    int last;

    image_init(&im);
    back = image_new_id(&im);
    last = image_new_id(&im);
    emit_ref(&im, OP_JMP, last, 0);
    emit_label(&im, back);
    emit_imm(&im, OP_LIT, 9);
    emit_op(&im, OP_RET);
    emit_label(&im, last);
    emit_imm(&im, OP_LIT, cond);
    emit_ref(&im, OP_JZ, back, 0);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    ssa_sccp(&f);
    CHECK(f.branches == (cond == 0 ? 1 : 0));
    CHECK(f.rpo_index[1] >= 0 && f.blocks[1].npreds == 1);
    CHECK(find_last(&f, 2) == (cond == 0 ? OP_JMP : OP_JZ));
    ssa_func_free(&f);
    image_free(&im);
}

/* The op of code in block b, or NULL. */
static const SsaOp *find(const SsaFunc *f, int b, int code)
{
    int i;

    for (i = 0; i < f->blocks[b].nops; i++) {
        if (f->ops[f->blocks[b].ops[i]].code == code) {
            return &f->ops[f->blocks[b].ops[i]];
        }
    }
    return NULL;
}

/*   LIT 7; LIT z; DIV; [DROP]; LIT 1; RET: a zero divisor keeps its trap, used or not. */
static void division(uint32_t z, int used)
{
    Image im;
    SsaFunc f;
    const SsaOp *r;

    image_init(&im);
    emit_imm(&im, OP_LIT, 7);
    emit_imm(&im, OP_LIT, z);
    emit_op(&im, OP_DIV);
    if (!used) {
        emit_op(&im, OP_DROP);
        emit_imm(&im, OP_LIT, 1);
    }
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    ssa_sccp(&f);
    ssa_dce(&f);
    r = returned(&f, 0);
    if (z == 0) {
        CHECK(find(&f, 0, OP_DIV) != NULL && find(&f, 0, OP_DIV)->nargs == 2);
        CHECK(f.folded == 0);
    } else if (used) {
        CHECK(find(&f, 0, OP_DIV) == NULL && r != NULL && r->code == OP_LIT && r->imm == 7 / z);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* OVER; OVER; ADD; DROP; DROP; RET drops the unused ADD; LIT v; LOAD.fresh; DROP keeps the load. */
static void unused_values(void)
{
    Image im;
    SsaFunc f;
    int v;

    image_init(&im);
    emit_op(&im, OP_OVER);
    emit_op(&im, OP_OVER);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_DROP);
    v = image_new_id(&im);
    emit_ref(&im, OP_LIT, v, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_FRESH;
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 2, 1) == SSA_OK);
    CHECK(ssa_sccp(&f) == 0);
    CHECK(ssa_dce(&f) == 1 && f.removed == 1);
    CHECK(find(&f, 0, OP_ADD) == NULL);
    CHECK(find(&f, 0, OP_LOAD) != NULL && find(&f, 0, OP_LIT) != NULL);
    ssa_func_free(&f);
    image_free(&im);
}

/*   LIT 0; head: PICK 0; PICK 2; LT; JZ exit; LIT 1; ADD; JMP head; exit: SWAP; DROP; RET
 * The counter of a loop is no constant, though it starts as one. */
static void loop_counter(void)
{
    Image im;
    SsaFunc f;
    int head;
    int out;

    image_init(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 0);
    emit_label(&im, head);
    emit_imm(&im, OP_PICK, 0);
    emit_imm(&im, OP_PICK, 2);
    emit_op(&im, OP_LT);
    emit_ref(&im, OP_JZ, out, 0);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1, 1) == SSA_OK);
    CHECK(ssa_sccp(&f) == 0);
    CHECK(find(&f, 1, OP_LT) != NULL && find(&f, 2, OP_ADD) != NULL);
    CHECK(f.blocks[1].npreds == 2 && f.blocks[1].loop_depth == 1);
    CHECK(ssa_dce(&f) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

int sccp_test(void)
{
    folds();
    join_constant();
    constant_branch(0);
    constant_branch(1);
    jump_to_next(0);
    jump_to_next(1);
    jump_at_end(0);
    jump_at_end(1);
    division(0, 1);
    division(0, 0);
    division(2, 1);
    unused_values();
    loop_counter();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
