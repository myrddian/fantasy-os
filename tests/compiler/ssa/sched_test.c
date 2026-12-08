/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>
#include <string.h>

/* The schedule of step 4's lowering (compiler/ssa_sched.c): one step per operation in block order,
 * each operand in place or pushed from its home, each result kept, stored or dropped, and the
 * exit copy before the branch. The emitter writes what the schedule says. The lowering's checks
 * (an output past its room, an opening under temporaries) abandon the function, reported as
 * "check". */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t offsets[3] = { -4, -8, -12 };

/* Analyses, lifts and allocates the whole image. */
static int lift(SsaFunc *f, Image *im, int args)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = 1;
    f->slots = offsets;
    f->nslots = 3;
    if (ssa_lift(f) != SSA_OK) {
        return -1;
    }
    ssa_live_compute(f);
    return ssa_alloc(f);
}

/* The step of block b whose operation has code, or NULL. */
static SsaStep *step_of(const SsaFunc *f, int b, int code)
{
    const SsaSched *s = &f->alloc->sched[b];
    int j;

    for (j = 0; j < s->n; j++) {
        if (f->ops[s->steps[j].op].code == code) {
            return &s->steps[j];
        }
    }
    return NULL;
}

static int count_op(const Image *im, Op op, uint32_t imm)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op && im->code[i].imm == imm;
    }
    return n;
}

/* (a + 3) * b with an unused a + 1:
 *   ENTER 8; STL -8; STL -4; LDL -4; LIT 1; ADD; DROP; LDL -4; LIT 3; ADD; LDL -8; MUL; LEAVE; RET */
static void build_expression(Image *im)
{
    image_init(im);
    emit_imm(im, OP_ENTER, 8);
    emit_imm(im, OP_STL, (uint32_t)-8);
    emit_imm(im, OP_STL, (uint32_t)-4);
    emit_imm(im, OP_LDL, (uint32_t)-4);
    emit_imm(im, OP_LIT, 1);
    emit_op(im, OP_ADD);
    emit_op(im, OP_DROP);
    emit_imm(im, OP_LDL, (uint32_t)-4);
    emit_imm(im, OP_LIT, 3);
    emit_op(im, OP_ADD);
    emit_imm(im, OP_LDL, (uint32_t)-8);
    emit_op(im, OP_MUL);
    emit_op(im, OP_LEAVE);
    emit_op(im, OP_RET);
}

/* The steps follow the block's operations, with their sources and results. */
static void expression_steps(void)
{
    Image im;
    SsaFunc f;
    const SsaBlock *entry;
    const SsaSched *s;
    const SsaStep *mul;
    const SsaStep *ret;
    int add = -1;
    int drop = -1;
    int j;

    build_expression(&im);
    CHECK(lift(&f, &im, 2) >= 0);
    entry = &f.blocks[0];
    s = &f.alloc->sched[0];
    CHECK(s->n == entry->nops && s->copy == s->n);
    for (j = 0; j < s->n; j++) {
        const SsaStep *st = &s->steps[j];
        const SsaOp *op = &f.ops[st->op];

        CHECK(st->op == entry->ops[j] && st->nuses == op->nargs);
        CHECK(st->emit == (op->code != OP_ENTER && op->code != OP_LEAVE && op->code != OP_LIT));
        if (op->code == OP_ADD && st->result == SSA_RES_DROP) {
            drop = j;
        } else if (op->code == OP_ADD) {
            add = j;
        }
    }
    CHECK(drop >= 0 && add > drop);
    if (add >= 0) {
        const SsaStep *st = &s->steps[add];

        CHECK(st->uses[0].src == SSA_SRC_SLOT && st->uses[1].src == SSA_SRC_REMAKE);
        CHECK(st->result == SSA_RES_STACK && ssa_sched_stacked(st) == 0);
        CHECK(f.alloc->temps[st->op] == 0);
    }
    mul = step_of(&f, 0, OP_MUL);
    ret = step_of(&f, 0, OP_RET);
    CHECK(mul != NULL && ret != NULL);
    if (mul != NULL && ret != NULL) {
        CHECK(mul->uses[0].src == SSA_SRC_STACK && mul->uses[1].src == SSA_SRC_SLOT);
        CHECK(ssa_sched_stacked(mul) == 1 && mul->result == SSA_RES_STACK);
        CHECK(f.alloc->temps[mul->op] == 1 && f.alloc->temps[ret->op] == 1);
        CHECK(ret->uses[0].src == SSA_SRC_STACK && ret->result == SSA_RES_NONE);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* A source set in the schedule is what the emitter writes; a home resolved again follows it. */
static void emission_follows(void)
{
    Image im;
    SsaFunc f;
    SsaStep *mul;
    int a;

    build_expression(&im);
    CHECK(lift(&f, &im, 2) >= 0);
    mul = step_of(&f, 0, OP_MUL);
    CHECK(mul != NULL);
    if (mul == NULL) {
        image_free(&im);
        return;
    }
    a = mul->uses[1].value;
    CHECK(ssa_sched_source(&f, f.alloc, a) == SSA_SRC_SLOT);
    CHECK(ssa_sched_source(&f, f.alloc, -1) == SSA_SRC_ZERO);
    f.alloc->home[a] = SSA_HOME_FRAME;
    f.alloc->where[a] = 0;
    ssa_sched_resolve(&f, f.alloc);
    CHECK(mul->uses[1].src == SSA_SRC_FRAME);
    f.alloc->home[a] = SSA_HOME_SLOT;
    f.alloc->where[a] = 1;
    ssa_sched_resolve(&f, f.alloc);
    CHECK(mul->uses[1].src == SSA_SRC_SLOT);
    mul->uses[1].src = SSA_SRC_ZERO;
    CHECK(count_op(&im, OP_LIT, 0) == 0);
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_LIT, 0) == 1 && count_op(&im, OP_LIT, 3) == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* From a and n:  do { a = a + 3; } while (a <= n); return a;
 *   ENTER 8; STL -8; STL -4; head: LDL -4; LIT 3; ADD; STL -4; LDL -4; LDL -8; LE; JZ head;
 *   LDL -4; LEAVE; RET
 * The loop's exit copy goes before its JZ, and a + 3 goes to its slot. */
static void loop_copy(void)
{
    Image im;
    SsaFunc f;
    int head;
    int b;
    int stored = 0;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 8);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 3);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_LE);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 2) >= 0);
    for (b = 0; b < f.nblocks; b++) {
        const SsaSched *s = &f.alloc->sched[b];
        const SsaStep *jz = step_of(&f, b, OP_JZ);
        const SsaStep *add = step_of(&f, b, OP_ADD);

        if (jz != NULL) {
            CHECK(s->copy == s->n - 1 && &s->steps[s->copy] == jz);
            CHECK(jz->uses[0].src == SSA_SRC_STACK);
            CHECK(f.alloc->exit_temps[b] == 1);
        }
        stored += add != NULL && add->result == SSA_RES_SLOT;
    }
    CHECK(stored == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* An instruction past the room of the output, or an opening under temporaries, sets fault and
 * writes nothing out of bounds; the report counts the function under "check". */
static void checks(void)
{
    SsaEmit e;
    SsaAlloc a;
    Insn out[3];
    SsaReport r;
    Buffer text;
    int i;

    memset(&e, 0, sizeof e);
    memset(&a, 0, sizeof a);
    memset(out, 0, sizeof out);
    e.a = &a;
    e.out = out;
    e.cap = 2;
    for (i = 0; i < 4; i++) {
        ssa_emit(&e, OP_DUP, 0);
    }
    CHECK(e.fault && e.n == 2 && out[2].op != OP_DUP);
    memset(&e, 0, sizeof e);
    e.a = &a;
    e.out = out;
    e.cap = 3;
    a.nslots = 2;
    e.t = 1;
    ssa_open_all(&e);
    CHECK(e.fault && e.n == 0);
    e.fault = 0;
    e.t = 0;
    ssa_open_all(&e);
    CHECK(!e.fault && e.n == 2 && e.open == 2);
    memset(&r, 0, sizeof r);
    buf_init(&text);
    ssa_report_step4(&r, "f", SSA_STEP4_CHECK, &text);
    CHECK(r.step4[SSA_STEP4_CHECK] == 1 && strcmp(text.data, "ssa: f step4 check\n") == 0);
    buf_free(&text);
}

int sched_test(void)
{
    expression_steps();
    emission_follows();
    loop_copy();
    checks();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
