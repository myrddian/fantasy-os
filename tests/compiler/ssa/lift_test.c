/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>
#include <string.h>

/* Lifting stack code into SSA (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2):
 * operations take their operands from the abstract stack, permutations make no operations, and a
 * join takes the words live across it as block parameters. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

/* Analyses and lifts the whole image, with the given argument and result words. */
static SsaRefusal lift(SsaFunc *f, Image *im, int args, int results)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = results;
    return ssa_lift(f);
}

static void expression(void)
{
    Image im;
    SsaFunc f;
    const SsaOp *add;
    Buffer out;

    image_init(&im);
    emit_imm(&im, OP_LIT, 2);
    emit_imm(&im, OP_LIT, 3);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(f.nops == 4 && f.blocks[0].nops == 4);
    add = &f.ops[2];
    CHECK(f.ops[0].code == OP_LIT && f.ops[0].imm == 2 && f.ops[0].nres == 1);
    CHECK(f.ops[1].code == OP_LIT && f.ops[1].imm == 3);
    CHECK(add->code == OP_ADD && add->nargs == 2 && add->args[0] == 0 && add->args[1] == 1);
    CHECK(f.ops[3].code == OP_RET && f.ops[3].nargs == 1 && f.ops[3].args[0] == 2);
    CHECK(f.blocks[0].exit_depth == 0);
    buf_init(&out);
    ssa_dump(&f, "sum", &out);
    CHECK(strstr(out.data, "function sum\n") != NULL);
    CHECK(strstr(out.data, "block B0 preds - succs - idom - depth 0 params -\n") != NULL);
    CHECK(strstr(out.data, "  v0 = LIT 2\n") != NULL);
    CHECK(strstr(out.data, "  v2 = ADD v0, v1\n") != NULL);
    CHECK(strstr(out.data, "  v3 = RET v2\n") != NULL);
    buf_free(&out);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT 1; JZ other; LIT 2; JMP join; other: LIT 3; join: RET */
static void diamond(void)
{
    Image im;
    SsaFunc f;
    const SsaBlock *join;
    int other;
    int label;
    int i;

    image_init(&im);
    other = image_new_id(&im);
    label = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_ref(&im, OP_JMP, label, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 3);
    emit_label(&im, label);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(f.nblocks == 4);
    join = &f.blocks[3];
    CHECK(join->npreds == 2 && join->nparams == 1);
    CHECK(f.ops[join->params[0]].code == SSA_PARAM && f.ops[join->params[0]].block == 3);
    for (i = 0; i < join->npreds; i++) {
        const SsaBlock *pred = &f.blocks[join->preds[i]];
        const SsaOp *fed = &f.ops[pred->exit_stack[0]];

        CHECK(pred->exit_depth == 1);
        CHECK(fed->code == OP_LIT && fed->imm == (join->preds[i] == 1 ? 2u : 3u));
    }
    CHECK(join->nops == 1 && f.ops[join->ops[0]].args[0] == join->params[0]);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT 0; top: LIT 1; ADD; DUP; JZ out; JMP top; out: RET */
static void loop_carried(void)
{
    Image im;
    SsaFunc f;
    int top;
    int out;
    int add;

    image_init(&im);
    top = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 0);
    emit_label(&im, top);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_DUP);
    emit_ref(&im, OP_JZ, out, 0);
    emit_ref(&im, OP_JMP, top, 0);
    emit_label(&im, out);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(f.nblocks == 4 && f.blocks[1].nparams == 1);
    add = f.blocks[1].ops[1];
    CHECK(f.ops[add].code == OP_ADD && f.ops[add].args[0] == f.blocks[1].params[0]);
    CHECK(f.ops[f.blocks[0].exit_stack[0]].code == OP_LIT);
    CHECK(f.blocks[2].exit_depth == 1 && f.blocks[2].exit_stack[0] == add);
    CHECK(f.blocks[3].nparams == 0 && f.ops[f.blocks[3].ops[0]].args[0] == add);
    ssa_func_free(&f);
    image_free(&im);
}

static void call_effect(void)
{
    Image im;
    SsaFunc f;
    int callee;
    int call;

    image_init(&im);
    callee = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_imm(&im, OP_LIT, 2);
    call = emit_ref(&im, OP_CALL, callee, 0);
    im.code[call].effect = 1;
    im.code[call].pop = 2;
    im.code[call].push = 1;
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(f.ops[2].code == OP_CALL && f.ops[2].nargs == 2 && f.ops[2].nres == 1);
    CHECK(f.ops[2].args[0] == 0 && f.ops[2].args[1] == 1 && f.ops[2].effect == 1);
    CHECK(f.ops[2].kind == OPND_REF && f.ops[2].ref == callee);
    CHECK(f.ops[f.blocks[0].ops[3]].args[0] == 2 && f.ops[2].mem_out == 2);
    ssa_func_free(&f);
    image_free(&im);
}

/* From the arguments a b c: ROT SWAP OVER DUP DROP PICK 1 PUT 1 XCH 2 leaves b c c a. */
static void permutations(void)
{
    static const Op ops[] = { OP_ROT, OP_SWAP, OP_OVER, OP_DUP, OP_DROP };
    Image im;
    SsaFunc f;
    const SsaBlock *b;
    const int *p;
    int i;

    image_init(&im);
    for (i = 0; i < (int)(sizeof ops / sizeof ops[0]); i++) {
        emit_op(&im, ops[i]);
    }
    emit_imm(&im, OP_PICK, 1);
    emit_imm(&im, OP_PUT, 1);
    emit_imm(&im, OP_XCH, 2);
    emit_op(&im, OP_HALT);
    CHECK(lift(&f, &im, 3, 0) == SSA_OK);
    b = &f.blocks[0];
    p = b->params;
    CHECK(b->nparams == 3 && b->nops == 1 && f.ops[b->ops[0]].code == OP_HALT);
    CHECK(f.nops == 4);
    CHECK(b->exit_depth == 4);
    CHECK(b->exit_stack[0] == p[1] && b->exit_stack[1] == p[2]);
    CHECK(b->exit_stack[2] == p[2] && b->exit_stack[3] == p[0]);
    ssa_func_free(&f);
    image_free(&im);
}

/* Lifts a one-block image of the given instructions. */
static SsaRefusal refusal(Op op, uint32_t imm, int args, int results, int fixed)
{
    Image im;
    SsaFunc f;
    SsaRefusal r;
    int at;

    image_init(&im);
    at = emit_imm(&im, op, imm);
    im.code[at].fixed = fixed;
    emit_op(&im, OP_RET);
    r = lift(&f, &im, args, results);
    ssa_func_free(&f);
    image_free(&im);
    return r;
}

static void refusals(void)
{
    Image im;
    SsaFunc f;
    int other;

    CHECK(refusal(OP_LIT, 1, 0, 1, 0) == SSA_OK);
    CHECK(refusal(OP_LIT, 1, 0, 1, 1) == SSA_REFUSE_FIXED);
    CHECK(refusal(OP_RDCTX, 9, 0, 1, 0) == SSA_REFUSE_CONTEXT);
    CHECK(refusal(OP_EI, 0, 0, 0, 0) == SSA_REFUSE_CONTEXT);
    CHECK(refusal(OP_CALL, 0, 0, 0, 0) == SSA_REFUSE_EFFECT);
    CHECK(refusal(OP_ADD, 0, 1, 1, 0) == SSA_REFUSE_DEPTH);
    CHECK(refusal(OP_LIT, 1, 0, 0, 0) == SSA_REFUSE_DEPTH);
    image_init(&im);
    other = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_label(&im, other);
    emit_op(&im, OP_HALT);
    CHECK(lift(&f, &im, 0, 0) == SSA_REFUSE_EFFECT);
    ssa_func_free(&f);
    ssa_cfg_build(&f, &im, 0, im.count);
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    f.is_interrupt = 1;
    CHECK(ssa_lift(&f) == SSA_REFUSE_INTERRUPT);
    ssa_func_free(&f);
    image_free(&im);
}

int lift_test(void)
{
    expression();
    diamond();
    loop_carried();
    call_effect();
    permutations();
    refusals();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
