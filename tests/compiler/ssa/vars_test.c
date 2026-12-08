/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>
#include <string.h>

/* Frame slots as SSA variables (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2,
 * "Lifting"): a word local reached only by LDL and STL of its exact offset becomes a variable
 * whose joins are block parameters (Braun et al. 2013), and an address-taken one stays memory. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t slot_x[1] = { -4 };

/* Analyses and lifts the whole image with the candidate word local at -4. */
static SsaRefusal lift(SsaFunc *f, Image *im, int results)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->result_words = results;
    f->slots = slot_x;
    f->nslots = 1;
    return ssa_lift(f);
}

/* The variable parameter of block b for the local at offset, or -1. */
static int var_param(const SsaFunc *f, int b, int32_t offset)
{
    const SsaBlock *block = &f->blocks[b];
    int i;

    for (i = 0; i < block->nparams; i++) {
        const SsaOp *p = &f->ops[block->params[i]];

        if (p->code == SSA_PHI && p->imm == (uint32_t)offset) {
            return p->id;
        }
    }
    return -1;
}

/* How many operations of the function have the given code. */
static int count_code(const SsaFunc *f, int code)
{
    int n = 0;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < f->blocks[b].nops; i++) {
            n += f->ops[f->blocks[b].ops[i]].code == code;
        }
    }
    return n;
}

/* The value from the predecessor pred of phi. */
static int phi_from(const SsaFunc *f, int phi, int pred)
{
    const SsaBlock *block = &f->blocks[f->ops[phi].block];
    int i;

    for (i = 0; i < block->npreds; i++) {
        if (block->preds[i] == pred) {
            return f->ops[phi].args[i];
        }
    }
    return -2;
}

/* LIT 1; JZ other; LIT 2; STL -4; JMP join; other: LIT 3; STL -4; join: LDL -4; RET */
static void if_both_arms(void)
{
    Image im;
    SsaFunc f;
    int other;
    int join;
    int phi;
    int ret;

    image_init(&im);
    other = image_new_id(&im);
    join = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_ref(&im, OP_JMP, join, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 3);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, join);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 4);
    phi = var_param(&f, 3, -4);
    CHECK(phi >= 0);
    if (phi >= 0) {
        CHECK(f.ops[phi].nargs == 2);
        CHECK(f.ops[phi_from(&f, phi, 1)].imm == 2 && f.ops[phi_from(&f, phi, 2)].imm == 3);
    }
    ret = f.blocks[3].ops[f.blocks[3].nops - 1];
    CHECK(f.ops[ret].code == OP_RET && f.ops[ret].args[0] == phi);
    CHECK(count_code(&f, OP_LDL) == 0 && count_code(&f, OP_STL) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT 0; STL -4; top: LDL -4; LIT 10; LT; JZ out;
 * LDL -4; LIT 1; ADD; STL -4; JMP top; out: LDL -4; RET */
static void loop_counter(void)
{
    Image im;
    SsaFunc f;
    int top;
    int out;
    int phi;
    int latch;
    int add;

    image_init(&im);
    top = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 0);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, top);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 10);
    emit_op(&im, OP_LT);
    emit_ref(&im, OP_JZ, out, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_ref(&im, OP_JMP, top, 0);
    emit_label(&im, out);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 4 && f.blocks[1].loop_depth == 1);
    phi = var_param(&f, 1, -4);
    latch = 2;
    add = f.blocks[latch].ops[1];
    CHECK(phi >= 0 && f.ops[add].code == OP_ADD);
    if (phi >= 0) {
        CHECK(f.ops[phi_from(&f, phi, 0)].code == OP_LIT && f.ops[phi_from(&f, phi, 0)].imm == 0);
        CHECK(phi_from(&f, phi, latch) == add);
        CHECK(f.ops[add].args[0] == phi);
        CHECK(f.ops[f.blocks[3].ops[0]].args[0] == phi); /* out reads the header's value */
    }
    CHECK(count_code(&f, OP_LDL) == 0 && count_code(&f, OP_STL) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT 7; STL -4; top: LIT 1; JZ out; JMP top; out: LDL -4; RET. The loop never writes the
 * local, so the header's parameter is trivial and removed. */
static void trivial_phi(void)
{
    Image im;
    SsaFunc f;
    int top;
    int out;
    int ret;

    image_init(&im);
    top = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 7);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, top);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, out, 0);
    emit_ref(&im, OP_JMP, top, 0);
    emit_label(&im, out);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(var_param(&f, 1, -4) < 0);
    ret = f.blocks[3].ops[0];
    CHECK(f.ops[ret].code == OP_RET && f.ops[f.ops[ret].args[0]].code == OP_LIT);
    CHECK(f.ops[f.ops[ret].args[0]].imm == 7);
    ssa_func_free(&f);
    image_free(&im);
}

/* LEAL -4; DROP; LIT 5; STL -4; LDL -4; RET: the address is formed, so the local stays memory,
 * with its accesses on the memory chain. */
static void address_taken(void)
{
    Image im;
    SsaFunc f;
    const SsaOp *stl;
    const SsaOp *ldl;
    Buffer out;

    image_init(&im);
    emit_imm(&im, OP_LEAL, (uint32_t)-4);
    emit_op(&im, OP_DROP);
    emit_imm(&im, OP_LIT, 5);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(count_code(&f, OP_LDL) == 1 && count_code(&f, OP_STL) == 1);
    stl = &f.ops[f.blocks[0].ops[2]];
    ldl = &f.ops[f.blocks[0].ops[3]];
    CHECK(stl->code == OP_STL && ldl->code == OP_LDL);
    CHECK(stl->mem_out == stl->id && ldl->mem_in == stl->id && ldl->mem_out < 0);
    CHECK(ldl->base == SSA_BASE_FRAME && ldl->base_lo == -4 && ldl->base_hi == 0);
    buf_init(&out);
    ssa_dump(&f, "taken", &out);
    CHECK(strstr(out.data, "= LDL -4 m") != NULL);
    buf_free(&out);
    ssa_func_free(&f);
    image_free(&im);
}

/* A partial access disqualifies the slot as LEAL does. */
static void partial_access(void)
{
    Image im;
    SsaFunc f;

    image_init(&im);
    emit_imm(&im, OP_LIT, 5);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-2);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(count_code(&f, OP_STL) == 1 && count_code(&f, OP_LDL) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT 1; JZ other; LIT 2; STL -4; other: LDL -4; RET: one path never writes the local. */
static void undefined_path(void)
{
    Image im;
    SsaFunc f;
    int other;
    int phi;

    image_init(&im);
    other = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 2);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, other);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    phi = var_param(&f, 2, -4);
    CHECK(phi >= 0 && f.undef >= 0);
    if (phi >= 0) {
        CHECK(phi_from(&f, phi, 0) == f.undef && f.ops[f.undef].code == SSA_UNDEF);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* Refuse before indexing or allocating a table outside the 32-bit target's range.
 * Synthetic counts exercise the boundary without committing gigabytes on the host. */
static void table_bounds(void)
{
    SsaFunc f = {0};

    CHECK(ssa_table_count(46340, 46340, 1) == 2147395600);
    CHECK(ssa_table_count(46341, 46341, 1) < 0);
    CHECK(ssa_table_count(32768, 32767, sizeof(int32_t)) == 1073709056);
    CHECK(ssa_table_count(32768, 32768, sizeof(int32_t)) < 0);
    CHECK(ssa_table_count(UINT32_MAX, 0, sizeof(int32_t)) == 0);
    arena_init(&f.arena);
    f.nslots = 1;
    f.slots = slot_x;
    f.nblocks = 1 << 29;
    CHECK(ssa_vars_begin(&f) == SSA_REFUSE_SIZE);
    f.nops = 64;
    CHECK(!ssa_live_compute(&f));
    CHECK(f.live == NULL);
    arena_free(&f.arena);
}

int vars_test(void)
{
    table_bounds();
    if_both_arms();
    loop_counter();
    trivial_phi();
    address_taken();
    partial_access();
    undefined_path();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
