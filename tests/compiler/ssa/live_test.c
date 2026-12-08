/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stdio.h>

/* Liveness (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 4): a value is live
 * into every block between its definition and its uses, a value passed to a successor's parameter
 * is live out of the predecessor only, and a block's weight is 8 per loop level up to 4. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t slots[2] = { -4, -8 };

/* Analyses and lifts the whole image of one argument with the word locals at -4 and -8, then
 * computes liveness. */
static SsaRefusal lift(SsaFunc *f, Image *im, int results)
{
    SsaRefusal r;

    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = 1;
    f->result_words = results;
    f->slots = slots;
    f->nslots = 2;
    r = ssa_lift(f);
    if (r == SSA_OK) {
        ssa_live_compute(f);
    }
    return r;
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

/* The position of block b's exit. */
static int exit_pos(const SsaFunc *f, int b)
{
    return f->live->pos[b] + f->blocks[b].nops + 1;
}

/* From n:  v = n; if (v) w = 1; else w = 2; return v + w;
 *   STL -4; LDL -4; JZ other; LIT 1; STL -8; JMP join; other: LIT 2; STL -8;
 *   join: LDL -4; LDL -8; ADD; RET */
static void diamond(void)
{
    Image im;
    SsaFunc f;
    int other;
    int join;
    int n;
    int phi;
    int one;
    int add;

    image_init(&im);
    other = image_new_id(&im);
    join = image_new_id(&im);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_ref(&im, OP_JZ, other, 0);
    emit_imm(&im, OP_LIT, 1);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_ref(&im, OP_JMP, join, 0);
    emit_label(&im, other);
    emit_imm(&im, OP_LIT, 2);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_label(&im, join);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 4 && f.live != NULL);
    n = f.blocks[0].params[0];
    phi = var_param(&f, 3, -8);
    one = find_in(&f, 1, OP_LIT);
    add = find_in(&f, 3, OP_ADD);
    CHECK(phi >= 0 && one >= 0 && add >= 0);
    CHECK(!ssa_live_in(&f, 0, n) && ssa_live_out(&f, 0, n));
    CHECK(ssa_live_in(&f, 1, n) && ssa_live_out(&f, 1, n));
    CHECK(ssa_live_in(&f, 2, n) && ssa_live_out(&f, 2, n));
    CHECK(ssa_live_in(&f, 3, n) && !ssa_live_out(&f, 3, n));
    CHECK(ssa_live_out(&f, 1, one) && !ssa_live_in(&f, 1, one) && !ssa_live_in(&f, 3, one));
    CHECK(!ssa_live_out(&f, 2, one) && !ssa_live_in(&f, 2, one));
    CHECK(!ssa_live_in(&f, 3, phi) && !ssa_live_out(&f, 3, phi));
    CHECK(f.live->start[n] == f.live->pos[0] && f.live->end[n] == f.live->pos[3] + 1);
    CHECK(f.live->start[one] == f.live->pos[1] + 1 && f.live->end[one] == exit_pos(&f, 1));
    CHECK(f.live->uses[n] == 2 && f.live->weight[n] == 2 && f.live->uses[one] == 1);
    CHECK(f.live->end[add] == f.live->pos[3] + 2);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  s = 0; do { s += n; } while (!g); return s;
 *   STL -4; LIT 0; STL -8; head: LDL -8; LDL -4; ADD; STL -8; LIT g; LOAD; JZ out; JMP head;
 *   out: LDL -8; RET */
static void loop(void)
{
    Image im;
    SsaFunc f;
    int g;
    int head;
    int out;
    int n;
    int s;
    int zero;
    int sum;

    image_init(&im);
    g = image_new_id(&im);
    head = image_new_id(&im);
    out = image_new_id(&im);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 0);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_ref(&im, OP_JZ, out, 0);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, out);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 4 && f.blocks[1].loop_depth == 1 && f.blocks[2].loop_depth == 1);
    n = f.blocks[0].params[0];
    s = var_param(&f, 1, -8);
    zero = find_in(&f, 0, OP_LIT);
    sum = find_in(&f, 1, OP_ADD);
    CHECK(s >= 0 && zero >= 0 && sum >= 0);
    CHECK(ssa_live_out(&f, 0, n) && ssa_live_in(&f, 1, n) && ssa_live_out(&f, 1, n));
    CHECK(ssa_live_in(&f, 2, n) && ssa_live_out(&f, 2, n) && !ssa_live_in(&f, 3, n));
    CHECK(ssa_live_out(&f, 0, zero) && !ssa_live_in(&f, 1, zero));
    CHECK(!ssa_live_in(&f, 1, s) && !ssa_live_out(&f, 1, s));
    CHECK(!ssa_live_in(&f, 1, sum) && ssa_live_out(&f, 1, sum) && ssa_live_in(&f, 2, sum));
    CHECK(ssa_live_out(&f, 2, sum) && ssa_live_in(&f, 3, sum) && !ssa_live_out(&f, 3, sum));
    CHECK(f.live->start[n] == f.live->pos[0] && f.live->end[n] == exit_pos(&f, 2));
    /* The latch is laid out after the header. It writes the header parameter at its exit. */
    CHECK(f.live->end[s] >= exit_pos(&f, 2));
    CHECK(f.live->uses[n] == 1 && f.live->weight[n] == 8);
    CHECK(f.live->uses[sum] == 2 && f.live->weight[sum] == 9);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  w = g; v = 5; if (h) { k = w; v = 6; } return v;  laid out as b, s2, s:
 *   DROP; LIT g; LOAD; STL -4; LIT 5; STL -8; LIT h; LOAD; JZ s;
 *   s2: LDL -4; LIT k; STORE; LIT 6; STL -8;  s: LDL -8; RET
 * Block 0 writes v's parameter in s at its end, where w is still live into s2, so their ranges
 * must overlap although w's last use comes before s in the layout. */
static void copy_gap(void)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int k;
    int join;
    int w;
    int v;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    k = image_new_id(&im);
    join = image_new_id(&im);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 5);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_ref(&im, OP_LIT, h, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_ref(&im, OP_JZ, join, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_ref(&im, OP_LIT, k, 0);
    im.code[emit_op(&im, OP_STORE)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_LIT, 6);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_label(&im, join);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 3);
    w = find_in(&f, 0, OP_LOAD);
    v = var_param(&f, 2, -8);
    CHECK(w >= 0 && v >= 0);
    CHECK(ssa_live_out(&f, 0, w) && ssa_live_in(&f, 1, w) && !ssa_live_in(&f, 2, w));
    CHECK(f.live->end[w] < f.live->pos[2]);
    CHECK(f.live->start[v] <= f.live->end[w] && f.live->start[w] <= f.live->end[v]);
    CHECK(f.live->start[v] == f.live->pos[0] + f.blocks[0].nops);
    ssa_func_free(&f);
    image_free(&im);
}

/* DROP; LIT h; LOAD; JZ two; LIT 7; JMP next; two: LIT g; LOAD; LIT h; LOAD; JZ next; next: RET
 * Both edges of the second JZ reach next: the load it passes to next's parameter is one use. */
static void double_edge(void)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int two;
    int next;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    two = image_new_id(&im);
    next = image_new_id(&im);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_LIT, h, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_ref(&im, OP_JZ, two, 0);
    emit_imm(&im, OP_LIT, 7);
    emit_ref(&im, OP_JMP, next, 0);
    emit_label(&im, two);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_ref(&im, OP_LIT, h, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_ref(&im, OP_JZ, next, 0);
    emit_label(&im, next);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1) == SSA_OK);
    CHECK(f.nblocks == 4 && f.blocks[2].nsuccs == 1 && f.blocks[3].nparams == 1);
    load = find_in(&f, 2, OP_LOAD);
    CHECK(load >= 0 && f.live->uses[load] == 1 && f.live->weight[load] == 1);
    CHECK(ssa_live_out(&f, 2, load) && !ssa_live_in(&f, 3, load));
    ssa_func_free(&f);
    image_free(&im);
}

/* 8 to the power of the loop depth, up to 4 levels. */
static void block_weights(void)
{
    static const uint32_t expect[6] = { 1, 8, 64, 512, 4096, 4096 };
    SsaBlock blocks[6];
    SsaFunc f;
    int i;

    for (i = 0; i < 6; i++) {
        blocks[i].loop_depth = i;
    }
    f.blocks = blocks;
    f.nblocks = 6;
    for (i = 0; i < 6; i++) {
        CHECK(ssa_block_weight(&f, i) == expect[i]);
    }
}

int live_test(void)
{
    diamond();
    loop();
    copy_gap();
    double_edge();
    block_weights();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
