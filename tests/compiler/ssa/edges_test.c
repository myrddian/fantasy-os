/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>

/* Edge copies of step 4's lowering (compiler/ssa_edges.c), run on a small interpreter of the
 * instructions they use, before and after lowering: the results must agree. A JZ that jumps back
 * to its loop's header while the exit still reads the header's old value cannot write the header's
 * parameter before the JZ, so that copy goes into a stub that jumps on to the header. */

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

/* The entry of the label sym in im, or -1. */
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

/* Applies the stack operation in to s[0, *sp). Returns 0 for one it does not know. */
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
    for (steps = 0; steps < RUN_STEPS && pc < im->count && sp >= 0 && sp < RUN_STACK - 1; steps++) {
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
        if (pc < 0) {
            return -1;
        }
    }
    return -1;
}

/* From i and n:  do { old = i; i = i + 3; } while (i < n); return old * 100 + i;
 *   ENTER 12; STL -8; STL -4;
 *   head: LDL -4; STL -12; LDL -4; LIT 3; ADD; STL -4; LDL -8; LDL -4; LE; JZ head;
 *   LDL -12; LIT 100; MUL; LDL -4; ADD; LEAVE; RET
 * The loop's block jumps to itself, and the exit reads old, the header's i. */
static void split_to_header(void)
{
    Image im;
    SsaFunc f;
    int head;
    int i;
    int jz = -1;

    image_init(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LIT, 3);
    emit_op(&im, OP_ADD);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_LE);
    emit_ref(&im, OP_JZ, head, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_imm(&im, OP_LIT, 100);
    emit_op(&im, OP_MUL);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    CHECK(run(&im, 1, 10) == 710 && run(&im, 5, 2) == 508);
    ssa_cfg_build(&f, &im, 0, im.count);
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    f.arg_words = 2;
    f.result_words = 1;
    f.slots = offsets;
    f.nslots = 3;
    CHECK(ssa_lift(&f) == SSA_OK);
    ssa_live_compute(&f);
    CHECK(ssa_alloc(&f) >= 0);
    CHECK(f.alloc != NULL && f.alloc->split[1] == SSA_SPLIT_TARGET);
    CHECK(ssa_lower(&f, &im) >= 0);
    for (i = 0; i < im.count; i++) {
        jz = im.code[i].op == OP_JZ ? i : jz;
    }
    CHECK(jz >= 0 && im.code[jz].ref != head && label_at(&im, im.code[jz].ref) > jz);
    CHECK(im.code[im.count - 1].op == OP_JMP && im.code[im.count - 1].ref == head);
    CHECK(run(&im, 1, 10) == 710 && run(&im, 5, 2) == 508);
    ssa_func_free(&f);
    image_free(&im);
}

/* A header phi receives next on its backedge. The fallthrough passes the old header value
 * to its own phi but never reads it as a live-in. Only the backedge's copy may overwrite it. */
static void passed_only(void)
{
    enum { HEADER, EXIT, NEXT, BRANCH };
    const int header = 0;
    int preds[] = { 0 };
    int successors[] = { 0, 1 };
    int params[] = { HEADER, EXIT };
    int args[] = { NEXT, HEADER };
    int branch = BRANCH;
    int uses[] = { 1, 1, 1, 0 };
    uint32_t in[2] = { 0, 0 };
    char split[2] = { 0, 0 };
    SsaOp ops[4] = { 0 };
    SsaBlock blocks[2] = { 0 };
    SsaLive live = { 0 };
    SsaAlloc alloc = { 0 };
    SsaFunc f = { 0 };
    int b;

    for (b = 0; b < 2; b++) {
        blocks[b].params = &params[b];
        blocks[b].nparams = 1;
        blocks[b].preds = preds;
        blocks[b].npreds = 1;
        ops[params[b]].code = SSA_PHI;
        ops[params[b]].args = &args[b];
        ops[params[b]].nargs = 1;
    }
    ops[NEXT].code = OP_LIT;
    ops[BRANCH].code = OP_JZ;
    ops[BRANCH].args = &args[0];
    ops[BRANCH].nargs = 1;
    blocks[header].succs = successors;
    blocks[header].nsuccs = 2;
    blocks[header].ops = &branch;
    blocks[header].nops = 1;
    live.uses = uses;
    live.in = in;
    live.words = 1;
    alloc.split = split;
    f.live = &live;
    f.blocks = blocks;
    f.nblocks = 2;
    f.ops = ops;
    f.nops = 4;
    CHECK(ssa_edges_split(&f, &alloc, header));
    CHECK(split[header] == SSA_SPLIT_TARGET);
    ops[BRANCH].code = OP_JMPI;
    CHECK(!ssa_edges_split(&f, &alloc, header));
}

int edges_test(void)
{
    split_to_header();
    passed_only();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
