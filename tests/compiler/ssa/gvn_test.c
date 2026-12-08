/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>

/* Global value numbering and store-to-load forwarding (docs/superpowers/specs/2026-11-30-compiler-
 * ssa-design.md, step 3): a tracked load that a dominating one of the same address and memory
 * state makes redundant goes, a tracked store forwards its value to a load of its bytes, and fresh,
 * device, call-clobbered and pointer-clobbered loads all stay. */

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

static void access_op(Image *im, Op op, InsnAccess access)
{
    int at = emit_op(im, op);

    im->code[at].access = (uint8_t)access;
}

/* LIT sym; LOAD with access */
static void load_sym(Image *im, int sym, InsnAccess access)
{
    emit_ref(im, OP_LIT, sym, 0);
    access_op(im, OP_LOAD, access);
}

/* LIT value; LIT sym; STORE.tracked */
static void store_sym(Image *im, uint32_t value, int sym)
{
    emit_imm(im, OP_LIT, value);
    emit_ref(im, OP_LIT, sym, 0);
    access_op(im, OP_STORE, ACCESS_TRACKED);
}

/* The LOAD operations left in the reachable blocks. */
static int count_loads(const SsaFunc *f)
{
    int n = 0;
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nops; i++) {
            n += f->ops[block->ops[i]].code == OP_LOAD;
        }
    }
    return n;
}

/* The operand of the return that ends block b. */
static const SsaOp *returned(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaOp *ret = &f->ops[block->ops[block->nops - 1]];

    return ret->code == OP_RET && ret->nargs == 1 ? &f->ops[ret->args[0]] : NULL;
}

/* Lifts im, runs GVN and checks the loads left and the counts. */
static void expect(Image *im, int args, int loads, int reused, int forwarded, int loop)
{
    SsaFunc f;

    CHECK(lift(&f, im, args, 1) == SSA_OK);
    ssa_gvn(&f);
    CHECK(count_loads(&f) == loads);
    CHECK(f.reused == reused && f.forwarded == forwarded);
    CHECK(f.loop_loads.n == loop);
    ssa_func_free(&f);
}

/* From the index i:  a[i] ? a[i] : 0
 *   LIT a; PICK 1; ADD; LOAD; JZ zero; LIT a; PICK 1; ADD; LOAD; SWAP; DROP; RET
 *   zero: DROP; LIT 0; RET */
static void queue_first(void)
{
    Image im;
    int a;
    int zero;
    int k;

    image_init(&im);
    a = image_new_id(&im);
    zero = image_new_id(&im);
    for (k = 0; k < 2; k++) {
        emit_ref(&im, OP_LIT, a, 0);
        emit_imm(&im, OP_PICK, 1);
        emit_op(&im, OP_ADD);
        access_op(&im, OP_LOAD, ACCESS_TRACKED);
        if (k == 0) {
            emit_ref(&im, OP_JZ, zero, 0);
        }
    }
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    emit_label(&im, zero);
    emit_op(&im, OP_DROP);
    emit_imm(&im, OP_LIT, 0);
    emit_op(&im, OP_RET);
    expect(&im, 1, 1, 1, 0, 0);
    image_free(&im);
}

/* From c:  x = a; if (c) b = 1; else b = 2 (or a = 2); return x + a;
 *   LOAD a; PICK 1; JZ other; STORE b 1; JMP join; other: STORE b 2;
 *   join: LOAD a; ADD; SWAP; DROP; RET */
static void diamond_load_after_join(int store_to_a)
{
    Image im;
    int a;
    int b;
    int other;
    int join;

    image_init(&im);
    a = image_new_id(&im);
    b = image_new_id(&im);
    other = image_new_id(&im);
    join = image_new_id(&im);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_imm(&im, OP_PICK, 1);
    emit_ref(&im, OP_JZ, other, 0);
    store_sym(&im, 1, b);
    emit_ref(&im, OP_JMP, join, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 2);
    emit_ref(&im, OP_LIT, store_to_a ? a : b, 0);
    access_op(&im, OP_STORE, ACCESS_TRACKED);
    emit_label(&im, join);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    if (store_to_a) {
        expect(&im, 1, 2, 0, 0, 0);
    } else {
        expect(&im, 1, 1, 1, 0, 0);
    }
    image_free(&im);
}

/*   STORE a 5; LIT 1; LIT b; STORE; LOAD a; RET   forwards 5 past the store to b */
static void store_then_load(void)
{
    Image im;
    SsaFunc f;
    const SsaOp *r;
    int a;
    int b;

    image_init(&im);
    a = image_new_id(&im);
    b = image_new_id(&im);
    store_sym(&im, 5, a);
    store_sym(&im, 1, b);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(ssa_gvn(&f) >= 1);
    CHECK(count_loads(&f) == 0 && f.forwarded == 1 && f.reused == 0);
    r = returned(&f, 0);
    CHECK(r != NULL && r->code == OP_LIT && r->kind == OPND_IMM && r->imm == 5);
    ssa_func_free(&f);
    image_free(&im);
}

/*   LOAD v; LOAD v; ADD; RET   with fresh or device loads, which both stay in order (the second
 * LIT v is the first) */
static void read_twice(InsnAccess access)
{
    Image im;
    SsaFunc f;
    const SsaOp *load[2] = { NULL, NULL };
    int n = 0;
    int v;
    int i;

    image_init(&im);
    v = image_new_id(&im);
    load_sym(&im, v, access);
    load_sym(&im, v, access);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    CHECK(ssa_gvn(&f) == 1);
    CHECK(count_loads(&f) == 2 && f.reused == 0);
    for (i = 0; i < f.blocks[0].nops; i++) {
        if (f.ops[f.blocks[0].ops[i]].code == OP_LOAD && n < 2) {
            load[n++] = &f.ops[f.blocks[0].ops[i]];
        }
    }
    CHECK(n == 2 && load[1]->mem_in == load[0]->id && load[0]->args[0] == load[1]->args[0]);
    ssa_func_free(&f);
    image_free(&im);
}

/*   LOAD a; CALL g; LOAD a; ADD; RET */
static void call_between(void)
{
    Image im;
    int a;
    int g;
    int call;

    image_init(&im);
    a = image_new_id(&im);
    g = image_new_id(&im);
    load_sym(&im, a, ACCESS_TRACKED);
    call = emit_ref(&im, OP_CALL, g, 0);
    im.code[call].effect = 1;
    load_sym(&im, a, ACCESS_TRACKED);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    expect(&im, 0, 2, 0, 0, 0);
    image_free(&im);
}

/* From p:  LOAD a; LIT 9; PICK 2; STORE; LOAD a; ADD; SWAP; DROP; RET   (*p may be a) */
static void pointer_store_between(void)
{
    Image im;
    int a;

    image_init(&im);
    a = image_new_id(&im);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_imm(&im, OP_LIT, 9);
    emit_imm(&im, OP_PICK, 2);
    access_op(&im, OP_STORE, ACCESS_TRACKED);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    expect(&im, 1, 2, 0, 0, 0);
    image_free(&im);
}

/* From n:  x = a; while (n) { x += a; s = 0; n--; } return x;   with the store to s, or to a
 *   LOAD a; head: PICK 1; JZ out; LOAD a; ADD; STORE s 0; SWAP; LIT 1; SUB; SWAP; JMP head;
 *   out: SWAP; DROP; RET */
static void loop_load(int store_to_a)
{
    Image im;
    int a;
    int s;
    int head;
    int out;

    image_init(&im);
    a = image_new_id(&im);
    s = image_new_id(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_label(&im, head);
    emit_imm(&im, OP_PICK, 1);
    emit_ref(&im, OP_JZ, out, 0);
    load_sym(&im, a, ACCESS_TRACKED);
    emit_op(&im, OP_ADD);
    store_sym(&im, 0, store_to_a ? a : s);
    emit_op(&im, OP_SWAP);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_SUB);
    emit_op(&im, OP_SWAP);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    if (store_to_a) {
        expect(&im, 1, 2, 0, 0, 0);
    } else {
        expect(&im, 1, 1, 1, 0, 1);
    }
    image_free(&im);
}

/* Pure values: the second (a + b) * 3 is the first, and a / b merges with a / b, not a DIVU. */
static void pure_values(int same_div)
{
    Image im;
    SsaFunc f;
    int k;
    int muls = 0;
    int divs = 0;
    int i;

    image_init(&im);
    for (k = 0; k < 2; k++) {
        emit_imm(&im, OP_PICK, 1 + 2 * k);
        emit_imm(&im, OP_PICK, 1 + 2 * k);
        emit_op(&im, OP_ADD);
        emit_imm(&im, OP_LIT, 3);
        emit_op(&im, OP_MUL);
        emit_imm(&im, OP_PICK, 2 + 2 * k);
        emit_imm(&im, OP_PICK, 2 + 2 * k);
        emit_op(&im, k == 0 || same_div ? OP_DIV : OP_DIVU);
    }
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 2, 1) == SSA_OK);
    CHECK(ssa_gvn(&f) >= 3);
    for (i = 0; i < f.blocks[0].nops; i++) {
        muls += f.ops[f.blocks[0].ops[i]].code == OP_MUL;
        divs += f.ops[f.blocks[0].ops[i]].code == OP_DIV || f.ops[f.blocks[0].ops[i]].code == OP_DIVU;
    }
    CHECK(muls == 1 && divs == (same_div ? 1 : 2) && f.reused == 0);
    ssa_func_free(&f);
    image_free(&im);
}

int gvn_test(void)
{
    queue_first();
    diamond_load_after_join(0);
    diamond_load_after_join(1);
    store_then_load();
    read_twice(ACCESS_FRESH);
    read_twice(ACCESS_DEVICE);
    call_between();
    pointer_store_between();
    loop_load(0);
    loop_load(1);
    pure_values(0);
    pure_values(1);
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
