/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"
#include "value_guides.h"

#include <stdio.h>

/* The on-chip stack as a register file (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md,
 * step 4): a function whose values fit the register budget keeps every one of them on the stack;
 * one whose values do not keeps the most used and sends the rest to the frame; and a value live
 * across a call to a callee deep enough to push it out of the buffer goes to the frame where its
 * spills would cost more, while one live only between calls stays. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

#define LOCALS 70

static int32_t offsets[LOCALS];

/* The function's own symbol for the next lift (SsaFunc.self), or -1. */
static int lift_self = -1;

/* Analyses, lifts and allocates the whole image, with the word locals at -4, -8 and on. */
static int lift(SsaFunc *f, Image *im, int args, int locals)
{
    int i;

    for (i = 0; i < LOCALS; i++) {
        offsets[i] = -4 * (i + 1);
    }
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = 0;
    f->slots = offsets;
    f->self = lift_self;
    f->nslots = locals;
    if (ssa_lift(f) != SSA_OK) {
        return -1;
    }
    ssa_live_compute(f);
    return ssa_alloc(f);
}

static int load_global(Image *im)
{
    int load;

    emit_ref(im, OP_LIT, image_new_id(im), 0);
    load = emit_op(im, OP_LOAD);
    im->code[load].access = ACCESS_TRACKED;
    return load;
}

static void store_global(Image *im)
{
    emit_ref(im, OP_LIT, image_new_id(im), 0);
    im->code[emit_op(im, OP_STORE)].access = ACCESS_TRACKED;
}

static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* n loads, each stored to its own local; then every local read twice and the first hot of them
 * four times more, all after the last load, so that all n values are live at once. */
static void many(Image *im, int n, int hot)
{
    int pass;
    int i;

    image_init(im);
    for (i = 0; i < n; i++) {
        load_global(im);
        emit_imm(im, OP_STL, (uint32_t)(-4 * (i + 1)));
    }
    for (pass = 0; pass < 6; pass++) {
        for (i = 0; i < (pass < 2 ? n : hot); i++) {
            emit_imm(im, OP_LDL, (uint32_t)(-4 * (i + 1)));
            if (pass > 0 || i > 0) {
                emit_op(im, OP_ADD);
            }
        }
    }
    store_global(im);
    emit_op(im, OP_RET);
}

/* The homes of the loads in block 0: how many SLOT and FRAME, and the least weight of a SLOT and
 * the most of a FRAME. */
static void homes(const SsaFunc *f, int *slots, int *frames, uint32_t *least_slot, uint32_t *most_frame)
{
    int i;

    *slots = 0;
    *frames = 0;
    *least_slot = 0xffffffffu;
    *most_frame = 0;
    for (i = 0; i < f->blocks[0].nops; i++) {
        int v = f->blocks[0].ops[i];
        uint32_t w = f->live->weight[v];

        if (f->ops[v].code != OP_LOAD) {
            continue;
        }
        if (f->alloc->home[v] == SSA_HOME_SLOT) {
            (*slots)++;
            *least_slot = w < *least_slot ? w : *least_slot;
        } else if (f->alloc->home[v] == SSA_HOME_FRAME) {
            (*frames)++;
            *most_frame = w > *most_frame ? w : *most_frame;
        }
    }
}

/* Twenty values live at once and no call, or as many as the soft cap allows: all of them fit the
 * budget and take slots. */
#define TWENTY (SSA_REG_CAP < 20 ? SSA_REG_CAP : 20)

static void twenty(void)
{
    Image im;
    SsaFunc f;
    int slots;
    int frames;
    uint32_t least;
    uint32_t most;

    many(&im, TWENTY, 0);
    CHECK(lift(&f, &im, 0, TWENTY) == TWENTY);
    homes(&f, &slots, &frames, &least, &most);
    CHECK(slots == TWENTY && frames == 0);
    CHECK(f.alloc->nslots == TWENTY && f.alloc->nframe == 0 && f.alloc->budget >= TWENTY);
    ssa_func_free(&f);
    image_free(&im);
}

/* Seventy values live at once: more than the budget, so the budget's worth take slots, the most
 * used first, and the rest the frame, none of them used more than any slot. With a budget of
 * fewer than twenty the twenty most used fill it. */
static void seventy(void)
{
    Image im;
    SsaFunc f;
    int slots;
    int frames;
    uint32_t least;
    uint32_t most;

    many(&im, LOCALS, 20);
    CHECK(lift(&f, &im, 0, LOCALS) > 0);
    homes(&f, &slots, &frames, &least, &most);
    CHECK(f.alloc->budget < LOCALS && f.alloc->nslots == f.alloc->budget);
    CHECK(slots == f.alloc->nslots && slots + frames == LOCALS && frames == f.alloc->nframe);
    CHECK(least >= most && least == (slots > 20 ? 2u : 6u));
    CHECK(f.alloc->budget <= SSA_REG_CAP);
    CHECK(f.alloc->budget + 2 <= VALUE_STACK_ENTRIES - VALUE_SSA_ENTRY_DEPTH);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n, with callee needing need words:
 *   ENTER 16; STL -8; x = LIT g; LOAD; STL -4;
 *   head: LDL -8; JZ done; CALL callee; LDL -4; LIT h; STORE;
 *         y = LIT k; LOAD; STL -12; LDL -12; LDL -12; ADD; LIT m; STORE;
 *         LDL -8; LIT 1; SUB; STL -8; JMP head
 *   done: LEAVE; RET
 * x is made once and read once an iteration, after the call: it is live across the call. y is
 * made and read twice between one call and the next. The loop counter is live across the call
 * too, but is made and read every iteration. ACROSS_FRAMED first reads the frame word -16
 * (LDL -16; LIT g; STORE), which keeps the frame whatever the homes; ACROSS_ADDRESS makes x the
 * address of that word (LEAL -16), which keeps the frame too; ACROSS_SELF makes the call one of
 * the function to itself, with no recorded need, and keeps the frame as ACROSS_FRAMED. Returns the homes of x and y in *x
 * and *y, and the lowered code's LDLs and STLs in *frame_ops. */
enum { ACROSS_PLAIN, ACROSS_FRAMED, ACROSS_ADDRESS, ACROSS_SELF };

static void across(int need, int how, char *x, char *y, int *frame_ops)
{
    Image im;
    SsaFunc f;
    int callee;
    int head;
    int done;
    int call;
    int lx;
    int ly;

    image_init(&im);
    callee = image_new_id(&im);
    head = image_new_id(&im);
    done = image_new_id(&im);
    im.syms[callee].stack_need = how == ACROSS_SELF ? 0 : need;
    lift_self = how == ACROSS_SELF ? callee : -1;
    emit_imm(&im, OP_ENTER, 16);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    if (how == ACROSS_FRAMED || how == ACROSS_SELF) {
        emit_imm(&im, OP_LDL, (uint32_t)-16);
        store_global(&im);
    }
    lx = how == ACROSS_ADDRESS ? emit_imm(&im, OP_LEAL, (uint32_t)-16) : load_global(&im);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_ref(&im, OP_JZ, done, 0);
    call = emit_ref(&im, OP_CALL, callee, 0);
    im.code[call].effect = 1;
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    store_global(&im);
    ly = load_global(&im);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_op(&im, OP_ADD);
    store_global(&im);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_SUB);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, done);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    *x = *y = -1;
    *frame_ops = -1;
    CHECK(lift(&f, &im, 1, 3) >= 1);
    if (f.alloc != NULL) {
        int i;

        for (i = 0; i < f.nops; i++) {
            if (f.ops[i].insn == lx) {
                *x = f.alloc->home[i];
            } else if (f.ops[i].insn == ly) {
                *y = f.alloc->home[i];
            }
        }
        CHECK(ssa_lower(&f, &im) >= 0);
        *frame_ops = count_op(&im, OP_LDL) + count_op(&im, OP_STL);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* Under a callee whose own words fill the buffer, every word the caller holds is spilled at each
 * call, at the loop's weight, which costs x more than its frame word in a function that has a
 * frame anyway; y, held only between calls, stays. So it is under a known callee whose words pass
 * the buffer above the callers' VALUE_SSA_ENTRY_DEPTH words, and under a call of the function to
 * itself, whose depth has no bound. Under a shallow callee x stays. An address that would go to
 * the frame is made again at each use instead, with no LDL or STL. */
static void calls(void)
{
    char x;
    char y;
    int frame_ops;

    across(VALUE_STACK_ENTRIES, ACROSS_FRAMED, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_FRAME && y == SSA_HOME_SLOT && frame_ops == 3);
    across(VALUE_STACK_ENTRIES - VALUE_SSA_ENTRY_DEPTH, ACROSS_FRAMED, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_FRAME && y == SSA_HOME_SLOT && frame_ops == 3);
    across(1, ACROSS_SELF, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_FRAME && y == SSA_HOME_SLOT && frame_ops == 3);
    across(1, ACROSS_FRAMED, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_SLOT && y == SSA_HOME_SLOT && frame_ops == 1);
    across(1, ACROSS_PLAIN, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_SLOT && y == SSA_HOME_SLOT && frame_ops == 0);
    across(VALUE_STACK_ENTRIES, ACROSS_ADDRESS, &x, &y, &frame_ops);
    CHECK(x == SSA_HOME_REMAKE && y == SSA_HOME_SLOT && frame_ops == 0);
}

/* Simulate the parameter count without constructing the enormous edge-copy table. The
 * allocator and the naive emitter use different bounds per predecessor and parameter. */
static void output_room(void)
{
    SsaFunc f = {0};
    SsaBlock blocks[2] = {{0}};
    int succ = 1;
    int max = (int)(UINT32_MAX / sizeof(Insn));

    f.blocks = blocks;
    f.nblocks = 2;
    blocks[0].succs = &succ;
    blocks[0].nsuccs = 1;
    blocks[0].label = -1;
    blocks[1].label = -1;
    blocks[1].nparams = 3;
    CHECK(ssa_lower_room(&f, 0, -1) == 13);
    CHECK(ssa_lower_room(&f, 0, 2) == 39);
    CHECK(ssa_lower_room(&f, max - 39, 2) == 39);
    CHECK(ssa_lower_room(&f, max - 38, 2) < 0);
    blocks[1].nparams = 1 << 30;
    CHECK(ssa_lower_room(&f, 0, 2) < 0);
    CHECK(ssa_lower_room(&f, 0, -1) < 0);
}

int budget_test(void)
{
    output_room();
    twenty();
    seventy();
    calls();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
