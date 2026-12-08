/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>

/* Loop-invariant code motion (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 3):
 * an invariant tracked load leaves its loop for the preheader, which is made when the header has
 * none; fresh, stored, call-clobbered loads stay, as does everything in a loop with an irreducible
 * block, and a division leaves a loop only from where every entry reaches it. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static SsaRefusal lift(SsaFunc *f, Image *im, int args)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = 1;
    return ssa_lift(f);
}

static int access_op(Image *im, Op op, InsnAccess access)
{
    int at = emit_op(im, op);

    im->code[at].access = (uint8_t)access;
    return at;
}

/* LIT value; LIT sym; STORE.tracked */
static void store_sym(Image *im, uint32_t value, int sym)
{
    emit_imm(im, OP_LIT, value);
    emit_ref(im, OP_LIT, sym, 0);
    access_op(im, OP_STORE, ACCESS_TRACKED);
}

/* The operations of code in block b. */
static int count_in(const SsaFunc *f, int b, int code)
{
    int n = 0;
    int i;

    for (i = 0; i < f->blocks[b].nops; i++) {
        n += f->ops[f->blocks[b].ops[i]].code == code;
    }
    return n;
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

enum { PLAIN, FRESH, STORE_SAME, STORE_OTHER, STORE_FIRST, CALL };

/* From n:  x = 0; do { x += g; (a store or call by kind) n--; } while (n); return x;
 *   LIT 0; head: LIT g; LOAD; ADD; ...; SWAP; LIT 1; SUB; SWAP; PICK 1; JZ out; JMP head;
 *   out: SWAP; DROP; RET */
static void do_while_load(int kind)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int head;
    int out;
    int at;
    int moved = kind == PLAIN || kind == STORE_OTHER;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 0);
    emit_label(&im, head);
    if (kind == STORE_FIRST) {
        store_sym(&im, 1, h);
    }
    emit_ref(&im, OP_LIT, g, 0);
    access_op(&im, OP_LOAD, kind == FRESH ? ACCESS_FRESH : ACCESS_TRACKED);
    emit_op(&im, OP_ADD);
    if (kind == STORE_SAME || kind == STORE_OTHER) {
        store_sym(&im, 1, kind == STORE_SAME ? g : h);
    }
    if (kind == CALL) {
        at = emit_ref(&im, OP_CALL, h, 0);
        im.code[at].effect = 1;
    }
    emit_op(&im, OP_SWAP);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_SUB);
    emit_op(&im, OP_SWAP);
    emit_imm(&im, OP_PICK, 1);
    emit_ref(&im, OP_JZ, out, 0);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK((ssa_licm(&f) > 0) == moved);
    CHECK(f.nblocks == 4 && count_in(&f, 0, OP_LOAD) == moved && count_in(&f, 1, OP_LOAD) == !moved);
    CHECK(f.licm_loads.n == moved && f.hoisted == moved);
    if (kind == STORE_OTHER) {
        at = find_in(&f, 0, OP_LOAD);
        CHECK(at >= 0 && f.ops[at].mem_in == f.memory);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  while (n) { (in a goto cycle between a and b when irreducible) n--; } return n;
 * with the load of g in the header and an invariant sum in a:
 *   LIT 1; ADD; head: LIT g; LOAD; DROP; PICK 0; JZ out; PICK 0; LIT 1; AND; JZ b;
 *   a: LIT 3; LIT 4; ADD; DROP; PICK 0; LIT 2; AND; JZ b; LIT 1; SUB; JMP head;
 *   b: PICK 0; LIT 4; AND; JZ a (or out); LIT 1; SUB; JMP head; out: RET */
static void goto_loop(int irreducible)
{
    Image im;
    SsaFunc f;
    int g;
    int ids[4];
    int i;

    image_init(&im);
    g = image_new_id(&im);
    for (i = 0; i < 4; i++) {
        ids[i] = image_new_id(&im);
    }
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_label(&im, ids[0]);
    emit_ref(&im, OP_LIT, g, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_op(&im, OP_DROP);
    emit_imm(&im, OP_PICK, 0);
    emit_ref(&im, OP_JZ, ids[3], 0);
    for (i = 0; i < 3; i++) {
        if (i > 0) {
            emit_label(&im, ids[i]);
        }
        if (i == 1) {
            emit_imm(&im, OP_LIT, 3);
            emit_imm(&im, OP_LIT, 4);
            emit_op(&im, OP_ADD);
            emit_op(&im, OP_DROP);
        }
        emit_imm(&im, OP_PICK, 0);
        emit_imm(&im, OP_LIT, 1u << i);
        emit_op(&im, OP_AND);
        emit_ref(&im, OP_JZ, i < 2 ? ids[2] : irreducible ? ids[1] : ids[3], 0);
        if (i > 0) {
            emit_imm(&im, OP_LIT, 1);
            emit_op(&im, OP_SUB);
            emit_ref(&im, OP_JMP, ids[0], 0);
        }
    }
    emit_label(&im, ids[3]);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(ssa_licm(&f) == (irreducible ? 0 : 2));
    CHECK(count_in(&f, 0, OP_LOAD) == !irreducible && count_in(&f, 0, OP_ADD) == 1 + !irreducible);
    CHECK(f.licm_loads.n == !irreducible);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  x = 0; while (n) { x += 1000 / 0; n--; } return x;  or the same as a do-while, where
 * the division is in the header and runs on every entry:
 *   LIT 0; head: PICK 1; JZ out; LIT 1000; LIT 0; DIV; ADD; SWAP; LIT 1; SUB; SWAP; JMP head;
 *   out: SWAP; DROP; RET */
static void division(int in_header)
{
    Image im;
    SsaFunc f;
    int head;
    int out;
    int k;

    image_init(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_LIT, 0);
    emit_label(&im, head);
    for (k = 0; k < 2; k++) {
        if (k == in_header) {
            emit_imm(&im, OP_PICK, 1);
            emit_ref(&im, OP_JZ, out, 0);
            continue;
        }
        emit_imm(&im, OP_LIT, 1000);
        emit_imm(&im, OP_LIT, 0);
        emit_op(&im, OP_DIV);
        emit_op(&im, OP_ADD);
        emit_op(&im, OP_SWAP);
        emit_imm(&im, OP_LIT, 1);
        emit_op(&im, OP_SUB);
        emit_op(&im, OP_SWAP);
    }
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_op(&im, OP_SWAP);
    emit_op(&im, OP_DROP);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    ssa_licm(&f);
    CHECK(count_in(&f, 0, OP_DIV) == in_header);
    CHECK(count_in(&f, in_header ? 1 : 2, OP_DIV) == !in_header);
    CHECK(f.hoisted == in_header && f.licm_loads.n == 0);
    ssa_func_free(&f);
    image_free(&im);
}

/* From c:  if (c) h = 5; while (g) h = 1; return 0;   The header has two outside predecessors, so
 * the load goes to a new preheader that both reach:
 *   JZ top; STORE h 5; top: LIT g; LOAD; JZ out; STORE h 1; JMP top; out: LIT 0; RET */
static void new_preheader(void)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int top;
    int out;
    int jz;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    top = image_new_id(&im);
    out = image_new_id(&im);
    emit_ref(&im, OP_JZ, top, 0);
    store_sym(&im, 5, h);
    emit_label(&im, top);
    emit_ref(&im, OP_LIT, g, 0);
    access_op(&im, OP_LOAD, ACCESS_TRACKED);
    emit_ref(&im, OP_JZ, out, 0);
    store_sym(&im, 1, h);
    emit_ref(&im, OP_JMP, top, 0);
    emit_label(&im, out);
    emit_imm(&im, OP_LIT, 0);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(ssa_licm(&f) == 1);
    CHECK(f.nblocks == 6 && f.blocks[2].label >= 0 && f.sym_block[f.blocks[2].label] == 2);
    CHECK(f.blocks[2].npreds == 2 && f.blocks[2].nsuccs == 1 && f.blocks[2].succs[0] == 3);
    CHECK(f.blocks[3].npreds == 2 && f.blocks[3].idom == 2 && f.blocks[3].loop_header == 3);
    jz = find_in(&f, 0, OP_JZ);
    CHECK(jz >= 0 && f.ops[jz].ref == f.blocks[2].label && f.ops[jz].insn == -1);
    load = find_in(&f, 2, OP_LOAD);
    CHECK(load >= 0 && count_in(&f, 3, OP_LOAD) == 0 && f.licm_loads.n == 1);
    CHECK(load >= 0 && f.ops[f.ops[load].mem_in].code == SSA_PHI && f.ops[f.ops[load].mem_in].block == 2);
    ssa_func_free(&f);
    image_free(&im);
}

int licm_test(void)
{
    do_while_load(PLAIN);
    do_while_load(FRESH);
    do_while_load(STORE_SAME);
    do_while_load(STORE_OTHER);
    do_while_load(STORE_FIRST);
    do_while_load(CALL);
    goto_loop(1);
    goto_loop(0);
    division(0);
    division(1);
    new_preheader();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
