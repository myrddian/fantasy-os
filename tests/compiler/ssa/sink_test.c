/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_color.h"
#include "ssa_sink.h"

#include <stdio.h>

/* Sinking and coalescing before step 4's colouring (compiler/ssa_sink.c, compiler/ssa_color.c).
 * An increment written before the old value's last use moves after it, so the loop parameter and
 * the value passed back to it share one position and the back edge needs no copy; it does not move
 * past a call or past a branch that reads the old value. An argument passed to a loop parameter
 * keeps that parameter at its own position even when a heavier loop value could take it first, so
 * the entry needs no copy. Each function is run on a small interpreter before and after lowering:
 * the results must agree. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

#define RUN_STACK 128
#define RUN_FRAME 16
#define RUN_STEPS 10000

static int32_t offsets[3] = { -4, -8, -12 };

static int label_at(const Image *im, int sym)
{
    int i;

    for (i = 0; i < im->count; i++) {
        if (im->code[i].op == OP_LABEL && im->code[i].ref == sym) {
            return i;
        }
    }
    return -1;
}

/* Applies the stack or arithmetic operation in to s[0, *sp). Returns 0 for one it does not know. */
static int stack_op(const Insn *in, int32_t *s, int *sp)
{
    int n = (int)in->imm;
    int32_t t;

    switch (in->op) {
    case OP_LIT: s[(*sp)++] = (int32_t)in->imm; return 1;
    case OP_DUP: s[*sp] = s[*sp - 1]; (*sp)++; return 1;
    case OP_OVER: s[*sp] = s[*sp - 2]; (*sp)++; return 1;
    case OP_PICK: s[*sp] = s[*sp - 1 - n]; (*sp)++; return 1;
    case OP_DROP: (*sp)--; return 1;
    case OP_PUT: s[*sp - 1 - n] = s[*sp - 1]; (*sp)--; return 1;
    case OP_SWAP: n = 1; /* fall through */
    case OP_XCH: t = s[*sp - 1]; s[*sp - 1] = s[*sp - 1 - n]; s[*sp - 1 - n] = t; return 1;
    case OP_ADD: (*sp)--; s[*sp - 1] += s[*sp]; return 1;
    case OP_MUL: (*sp)--; s[*sp - 1] *= s[*sp]; return 1;
    case OP_LE: (*sp)--; s[*sp - 1] = s[*sp - 1] <= s[*sp]; return 1;
    default: return 0;
    }
}

/* Runs im from entry 0 on the arguments a and b, and returns the result, or -1 when the run goes
 * wrong or leaves the stack unbalanced. */
static int32_t run(const Image *im, int32_t a, int32_t b)
{
    int32_t s[RUN_STACK];
    int32_t frame[RUN_FRAME] = { 0 };
    int sp = 2;
    int pc = 0;
    int steps;

    s[0] = a;
    s[1] = b;
    for (steps = 0; steps < RUN_STEPS && pc >= 0 && pc < im->count && sp >= 0 && sp < RUN_STACK - 1;
         steps++) {
        const Insn *in = &im->code[pc++];

        if (in->op == OP_RET) {
            return sp == 1 ? s[0] : -1;
        } else if (in->op == OP_JMP || (in->op == OP_JZ && s[--sp] == 0)) {
            pc = label_at(im, in->ref);
        } else if (in->op == OP_LDL) {
            s[sp++] = frame[-(int32_t)in->imm / 4];
        } else if (in->op == OP_STL) {
            frame[-(int32_t)in->imm / 4] = s[--sp];
        } else if (in->op != OP_LABEL && in->op != OP_ENTER && in->op != OP_LEAVE && in->op != OP_JZ &&
                   !stack_op(in, s, &sp)) {
            return -1;
        }
    }
    return -1;
}

static void lift(SsaFunc *f, Image *im)
{
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = 2;
    f->result_words = 1;
    f->slots = offsets;
    f->nslots = 3;
    CHECK(ssa_lift(f) == SSA_OK);
}

/* The index in block b of the first operation with code, or -1. */
static int index_of(const SsaFunc *f, int b, int code)
{
    int i;

    for (i = 0; i < f->blocks[b].nops && f->ops[f->blocks[b].ops[i]].code != code; i++) {
    }
    return i < f->blocks[b].nops ? i : -1;
}

/* The index of operation v in its block, or -1. */
static int place(const SsaFunc *f, int v)
{
    const SsaBlock *block = &f->blocks[f->ops[v].block];
    int i;

    for (i = 0; i < block->nops && block->ops[i] != v; i++) {
    }
    return i < block->nops ? i : -1;
}

/* The value that block b passes to its own variable parameter p. */
static int passed_back(const SsaFunc *f, int b, int p)
{
    int k;

    for (k = 0; k < f->blocks[b].npreds && f->blocks[b].preds[k] != b; k++) {
    }
    return k < f->blocks[b].npreds ? f->ops[p].args[k] : -1;
}

/* 1 when values v and w have one slot. */
static int same_slot(const SsaFunc *f, int v, int w)
{
    const SsaAlloc *a = f->alloc;

    return v >= 0 && w >= 0 && a->home[v] == SSA_HOME_SLOT && a->home[w] == SSA_HOME_SLOT &&
           a->where[v] == a->where[w];
}

/* do { s = s + i++; } while (i < n); return s + i * 1000;
 *   ENTER 12; STL -8; STL -4; LIT 0; STL -12;
 *   head: LDL -4; DUP; LIT 1; ADD; STL -4; BETWEEN; LDL -12; ADD; STL -12;
 *         LDL -8; LDL -4; LE; JZ head;
 *   LDL -12; LDL -4; LIT 1000; MUL; ADD; LEAVE; RET
 * i + 1 is made before s + i reads the old i, and moves after it. With call set, BETWEEN is a
 * CALL with no words in or out, which the increment does not move past. */
static void post_increment(int call)
{
    Image im;
    SsaFunc f;
    int head;
    int i;
    int inc;
    int at;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 0);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_DUP);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    if (call) {
        at = emit_ref(&im, OP_CALL, image_new_id(&im), 0);
        im.code[at].effect = 1;
    }
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LE);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 1000);
    emit_op(&im, OP_MUL);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    if (!call) {
        CHECK(run(&im, 1, 4) == 4006 && run(&im, 7, 2) == 8007);
    }
    lift(&f, &im);
    i = f.blocks[1].params[0];
    inc = passed_back(&f, 1, i);
    CHECK(inc >= 0 && f.ops[inc].code == OP_ADD && f.ops[inc].args[0] == i);
    CHECK(place(&f, inc) >= 0 && place(&f, inc) < index_of(&f, 1, OP_LE) - 1);
    CHECK(ssa_sink(&f) == (call ? 0 : 1));
    CHECK(call ? place(&f, inc) < index_of(&f, 1, OP_LE) - 1 : place(&f, inc) == index_of(&f, 1, OP_LE) - 1);
    ssa_live_compute(&f);
    CHECK(ssa_alloc(&f) >= 0);
    if (!call) {
        CHECK(same_slot(&f, i, inc));
        CHECK(ssa_lower(&f, &im) >= 0);
        CHECK(run(&im, 1, 4) == 4006 && run(&im, 7, 2) == 8007);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* do { } while (i++ == 0); return i: the JZ reads the old i, so i + 1 stays before it. */
static void read_by_branch(void)
{
    Image im;
    SsaFunc f;
    int head;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_DUP);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    lift(&f, &im);
    CHECK(ssa_sink(&f) == 0);
    CHECK(index_of(&f, 1, OP_ADD) == 1 && index_of(&f, 1, OP_JZ) == 2);
    ssa_func_free(&f);
    image_free(&im);
}

/* do { } while (!(n <= i++)); return i: the LE reads the old i last, so i + 1 moves after it and
 * stays before the JZ. */
static void before_branch(void)
{
    Image im;
    SsaFunc f;
    int head;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_DUP);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_op(&im, OP_LE);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    lift(&f, &im);
    CHECK(index_of(&f, 1, OP_ADD) == 1 && index_of(&f, 1, OP_LE) == 2);
    CHECK(ssa_sink(&f) == 1);
    CHECK(index_of(&f, 1, OP_LE) == 1 && index_of(&f, 1, OP_ADD) == 2 && index_of(&f, 1, OP_JZ) == 3);
    ssa_func_free(&f);
    image_free(&im);
}

/* p = a; do { h = n * 7; p = p + h + h + h + h + h; } while (p < n); return p;
 *   ENTER 12; STL -8; STL -4;
 *   head: LDL -8; LIT 7; MUL; STL -12; LDL -4; LDL -12; ADD; (LDL -12; ADD) 4 times; STL -4;
 *         LDL -8; LDL -4; LE; JZ head;
 *   LDL -4; LEAVE; RET
 * h is heavier than p, even with a and the value passed back to p, and does not interfere with a,
 * which is dead in the loop, so colouring the heaviest first gave h a's position and p another,
 * and the entry copied a into it. The group of a, p and the value passed back to p is coloured
 * first, at a's position. */
static void argument_group(void)
{
    Image im;
    SsaFunc f;
    int head;
    int p;
    int k;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LIT, 7);
    emit_op(&im, OP_MUL);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_op(&im, OP_ADD);
    for (k = 0; k < 4; k++) {
        emit_imm(&im, OP_LDL, (uint32_t)-12);
        emit_op(&im, OP_ADD);
    }
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LE);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    CHECK(run(&im, 1, 100) == 3501 && run(&im, -50, 1) == 20);
    lift(&f, &im);
    CHECK(ssa_sink(&f) == 0);
    ssa_live_compute(&f);
    CHECK(ssa_alloc(&f) >= 0);
    p = f.blocks[1].params[0];
    CHECK(f.ops[p].code == SSA_PHI && f.ops[p].args[0] == f.blocks[0].params[0]);
    CHECK(same_slot(&f, p, f.blocks[0].params[0]) && f.alloc->where[p] == 0);
    CHECK(same_slot(&f, p, f.ops[p].args[1]));
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(label_at(&im, head) >= 0 && label_at(&im, head) <= 2);
    CHECK(run(&im, 1, 100) == 3501 && run(&im, -50, 1) == 20);
    ssa_func_free(&f);
    image_free(&im);
}

int sink_test(void)
{
    post_increment(0);
    post_increment(1);
    before_branch();
    read_by_branch();
    argument_group();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
