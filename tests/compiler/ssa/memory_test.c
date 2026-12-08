/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Memory states and bases (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2,
 * "Memory"): one token chain orders the effects, each access records its base, and
 * ssa_memory_clobbers says which effects may change a load's bytes. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int access_op(Image *im, Op op, InsnAccess access)
{
    int at = emit_op(im, op);

    im->code[at].access = (uint8_t)access;
    return at;
}

/* From the argument p:
 *   LIT 5; LIT a; STORE      a = 5
 *   LIT b; LOAD              b
 *   LIT a; LOAD              a
 *   LIT 9; PICK 3; STORE     *p = 9
 *   CALL g                   g()
 *   LIT v; LOAD.fresh; LIT v; LOAD.fresh
 *   LIT a; LIT 4; ADD; LOAD  a[1]
 *   LIT a; PICK 6; ADD; LOAD a[p]
 *   HALT */
static void build(Image *im, int *a, int *b)
{
    int g;
    int v;
    int call;

    *a = image_new_id(im);
    *b = image_new_id(im);
    g = image_new_id(im);
    v = image_new_id(im);
    emit_imm(im, OP_LIT, 5);
    emit_ref(im, OP_LIT, *a, 0);
    access_op(im, OP_STORE, ACCESS_TRACKED);
    emit_ref(im, OP_LIT, *b, 0);
    access_op(im, OP_LOAD, ACCESS_TRACKED);
    emit_ref(im, OP_LIT, *a, 0);
    access_op(im, OP_LOAD, ACCESS_TRACKED);
    emit_imm(im, OP_LIT, 9);
    emit_imm(im, OP_PICK, 3);
    access_op(im, OP_STORE, ACCESS_TRACKED);
    call = emit_ref(im, OP_CALL, g, 0);
    im->code[call].effect = 1;
    emit_ref(im, OP_LIT, v, 0);
    access_op(im, OP_LOAD, ACCESS_FRESH);
    emit_ref(im, OP_LIT, v, 0);
    access_op(im, OP_LOAD, ACCESS_FRESH);
    emit_ref(im, OP_LIT, *a, 0);
    emit_imm(im, OP_LIT, 4);
    emit_op(im, OP_ADD);
    access_op(im, OP_LOAD, ACCESS_TRACKED);
    emit_ref(im, OP_LIT, *a, 0);
    emit_imm(im, OP_PICK, 6);
    emit_op(im, OP_ADD);
    access_op(im, OP_LOAD, ACCESS_TRACKED);
    emit_op(im, OP_HALT);
}

static void chain_and_clobbers(void)
{
    Image im;
    SsaFunc f;
    SsaOp unmarked;
    const SsaOp *op[22];
    int a;
    int b;
    int i;

    image_init(&im);
    build(&im, &a, &b);
    ssa_cfg_build(&f, &im, 0, im.count);
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    f.arg_words = 1;
    CHECK(ssa_lift(&f) == SSA_OK);
    CHECK(f.blocks[0].nops == 22);
    for (i = 0; i < 22 && i < f.blocks[0].nops; i++) {
        op[i] = &f.ops[f.blocks[0].ops[i]];
    }
    CHECK(op[2]->base == SSA_BASE_SYMBOL && op[2]->base_ref == a);
    CHECK(op[2]->base_lo == 0 && op[2]->base_hi == 4);
    CHECK(op[4]->base == SSA_BASE_SYMBOL && op[4]->base_ref == b);
    CHECK(op[8]->base == SSA_BASE_POINTER);
    CHECK(op[17]->base == SSA_BASE_SYMBOL && op[17]->base_lo == 4 && op[17]->base_hi == 8);
    CHECK(op[20]->base == SSA_BASE_SYMBOL && op[20]->base_lo == 0 && op[20]->base_hi == INT32_MAX);
    /* The chain: loads read the state, effects make a new one. */
    CHECK(op[2]->mem_in == f.memory && op[2]->mem_out == op[2]->id);
    CHECK(op[4]->mem_in == op[2]->id && op[4]->mem_out < 0);
    CHECK(op[8]->mem_in == op[2]->id && op[8]->mem_out == op[8]->id);
    CHECK(op[9]->mem_in == op[8]->id && op[9]->mem_out == op[9]->id);
    CHECK(op[11]->mem_in == op[9]->id && op[11]->mem_out == op[11]->id);
    CHECK(op[13]->mem_in == op[11]->id && op[13]->mem_out == op[13]->id);
    CHECK(op[17]->mem_in == op[13]->id);
    /* Clobbers. */
    CHECK(ssa_memory_clobbers(op[2], op[4]) == 0);
    CHECK(ssa_memory_clobbers(op[2], op[6]) == 1);
    CHECK(ssa_memory_clobbers(op[2], op[17]) == 0);
    CHECK(ssa_memory_clobbers(op[2], op[20]) == 1);
    CHECK(ssa_memory_clobbers(op[8], op[4]) == 1 && ssa_memory_clobbers(op[8], op[6]) == 1);
    CHECK(ssa_memory_clobbers(op[9], op[4]) == 1 && ssa_memory_clobbers(op[9], op[6]) == 1);
    CHECK(ssa_memory_clobbers(op[4], op[6]) == 0);
    CHECK(ssa_memory_clobbers(op[2], op[11]) == 1);
    memcpy(&unmarked, op[2], sizeof unmarked);
    unmarked.access = ACCESS_UNMARKED;
    CHECK(ssa_memory_clobbers(&unmarked, op[4]) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

static SsaRefusal lift_image(Image *im, SsaFunc *f)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    return ssa_lift(f);
}

/* Operation k of the entry block. */
static const SsaOp *entry_op(const SsaFunc *f, int k)
{
    return &f->ops[f->blocks[0].ops[k]];
}

/* A store through a layout name, an undefined symbol or an incomplete array may reach any
 * global: LIT 7; LIT x; STORE; LIT a; LOAD. */
static void unknown_extent_base(void)
{
    Image im;
    SsaFunc f;
    int a;
    int x;

    image_init(&im);
    a = image_new_id(&im);
    x = image_new_id(&im);
    im.syms[x].unknown_extent = 1;
    emit_imm(&im, OP_LIT, 7);
    emit_ref(&im, OP_LIT, x, 0);
    access_op(&im, OP_STORE, ACCESS_TRACKED);
    emit_ref(&im, OP_LIT, a, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_op(&im, OP_HALT);
    CHECK(lift_image(&im, &f) == SSA_OK);
    CHECK(entry_op(&f, 2)->base == SSA_BASE_POINTER);
    CHECK(ssa_memory_clobbers(entry_op(&f, 2), entry_op(&f, 4)) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* A device store may start DMA into RAM: LIT 1; LIT d; STORE.device; LIT a; LOAD. */
static void device_store_clobbers_all(void)
{
    Image im;
    SsaFunc f;
    int a;
    int d;

    image_init(&im);
    a = image_new_id(&im);
    d = image_new_id(&im);
    emit_imm(&im, OP_LIT, 1);
    emit_ref(&im, OP_LIT, d, 0);
    access_op(&im, OP_STORE, ACCESS_DEVICE);
    emit_ref(&im, OP_LIT, a, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_op(&im, OP_HALT);
    CHECK(lift_image(&im, &f) == SSA_OK);
    CHECK(entry_op(&f, 2)->base == SSA_BASE_SYMBOL);
    CHECK(ssa_memory_clobbers(entry_op(&f, 2), entry_op(&f, 4)) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* ENTER and LEAVE make memory states that clobber frame and pointer loads, not globals:
 * ENTER 8; LIT a; LOAD; LEAL 0; LOAD; PICK 1; LOAD; LEAVE. */
static void frame_edges(void)
{
    Image im;
    SsaFunc f;
    const SsaOp *op[8];
    int a;
    int k;

    image_init(&im);
    a = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 8);
    emit_ref(&im, OP_LIT, a, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_imm(&im, OP_LEAL, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_imm(&im, OP_PICK, 1);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_HALT);
    CHECK(lift_image(&im, &f) == SSA_OK);
    CHECK(f.blocks[0].nops == 8);
    for (k = 0; k < 8 && k < f.blocks[0].nops; k++) {
        op[k] = entry_op(&f, k);
    }
    CHECK(op[0]->code == OP_ENTER && op[0]->mem_in == f.memory && op[0]->mem_out == op[0]->id);
    CHECK(op[2]->mem_in == op[0]->id);
    CHECK(op[6]->code == OP_LEAVE && op[6]->mem_in == op[5]->mem_in);
    CHECK(op[6]->mem_out == op[6]->id);
    CHECK(ssa_memory_clobbers(op[0], op[2]) == 0);
    CHECK(ssa_memory_clobbers(op[0], op[4]) == 1);
    CHECK(ssa_memory_clobbers(op[0], op[5]) == 1);
    CHECK(ssa_memory_clobbers(op[6], op[2]) == 0);
    CHECK(ssa_memory_clobbers(op[6], op[4]) == 1);
    CHECK(ssa_memory_clobbers(op[6], op[5]) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

int memory_test(void)
{
    chain_and_clobbers();
    unknown_extent_base();
    device_store_clobbers_all();
    frame_edges();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
