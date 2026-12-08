/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include "stack_locals.h"

#include <string.h>

/* Abstract interpretation of one block's stack. The stack holds value ids; an instruction takes
 * its operands from the top, deepest first, and pushes the value it defines. The stack effects
 * are the ones stack-locals proves its functions with (stack_locals_effect). Permutations only
 * move ids, so they make no operations, and neither do the LDL and STL of a frame-slot variable,
 * which push its current value and define a new one. */

/* PICK n copies x_n to a new top, XCH n swaps the top and x_n, PUT n stores the top over x_n and
 * pops (spec/isa/native-v6.md). DUP, OVER, SWAP and DROP are PICK 0, PICK 1, XCH 1 and PUT 0. */
static void exchange(Op op, int n, int *s, int *depth)
{
    int top = *depth - 1;
    int t = s[top];

    if (op == OP_PICK) {
        s[top + 1] = s[top - n];
        *depth = top + 2;
    } else if (op == OP_XCH) {
        s[top] = s[top - n];
        s[top - n] = t;
    } else {
        s[top - n] = t;
        *depth = top;
    }
}

/* Applies a permutation of the top words. Returns 0 when op is not one. */
static int permute(Op op, uint32_t n, int *s, int *depth)
{
    int t;

    switch (op) {
    case OP_PICK:
    case OP_XCH:
    case OP_PUT: exchange(op, (int)n, s, depth); return 1;
    case OP_DUP: exchange(OP_PICK, 0, s, depth); return 1;
    case OP_OVER: exchange(OP_PICK, 1, s, depth); return 1;
    case OP_SWAP: exchange(OP_XCH, 1, s, depth); return 1;
    case OP_DROP: exchange(OP_PUT, 0, s, depth); return 1;
    case OP_ROT: /* a b c -> b c a */
        t = s[*depth - 3];
        s[*depth - 3] = s[*depth - 2];
        s[*depth - 2] = s[*depth - 1];
        s[*depth - 1] = t;
        return 1;
    default: return 0;
    }
}

/* The words in pops and pushes, with a return taking the whole stack as its results. */
static SsaRefusal effect(const SsaFunc *f, const Insn *in, int depth, int *pop, int *push)
{
    StackFlow flow = FLOW_NEXT;

    *pop = 0;
    *push = 0;
    if (in->op != OP_ENTER) {
        flow = stack_locals_effect(in, pop, push);
    }
    if (flow == FLOW_UNKNOWN || in->op == OP_WORD) {
        return SSA_REFUSE_EFFECT;
    }
    if (in->op == OP_RET) {
        if (depth != f->result_words) {
            return SSA_REFUSE_DEPTH;
        }
        *pop = depth;
    }
    return *pop > depth ? SSA_REFUSE_DEPTH : SSA_OK;
}

/* An LDL or STL of a frame-slot variable. Returns 0 when in is not one. */
static int frame_variable(SsaFunc *f, int b, const Insn *in, int *stack, int *depth)
{
    int var = ssa_vars_find(f, in);

    if (var < 0) {
        return 0;
    }
    if (in->op == OP_LDL) {
        int value = ssa_vars_read(f, var, b);

        stack[(*depth)++] = value;
    } else {
        *depth -= 1;
        ssa_vars_write(f, var, b, stack[*depth]);
    }
    return 1;
}

static void define(SsaFunc *f, int b, const Insn *in, int *stack, int *depth, int pop, int push)
{
    SsaBlock *block = &f->blocks[b];
    int id = ssa_new_op(f, in->op, pop, b);
    SsaOp *op = &f->ops[id];
    int k;

    op->imm = in->imm;
    op->kind = in->kind;
    op->ref = in->ref;
    op->access = in->access;
    op->effect = in->effect;
    op->insn = (int)(in - f->im->code);
    op->nres = push;
    for (k = 0; k < pop; k++) {
        op->args[k] = stack[*depth - pop + k];
    }
    *depth -= pop;
    if (push) {
        stack[(*depth)++] = id;
    }
    block->ops[block->nops++] = id;
    ssa_memory_step(f, b, id);
}

SsaRefusal ssa_lift_block(SsaFunc *f, int b, int *stack, int depth, int cap)
{
    SsaBlock *block = &f->blocks[b];
    int i;

    block->ops = arena_alloc(&f->arena, sizeof *block->ops * (size_t)(block->end - block->first));
    for (i = block->first; i < block->end; i++) {
        const Insn *in = &f->im->code[i];
        int pop;
        int push;
        SsaRefusal r;

        if (in->op == OP_LABEL || in->op == OP_NOP) {
            continue;
        }
        r = effect(f, in, depth, &pop, &push);
        if (r == SSA_OK && depth - pop + push > cap) {
            r = SSA_REFUSE_DEPTH;
        }
        if (r != SSA_OK) {
            return r;
        }
        if (!in->effect && permute(in->op, in->imm, stack, &depth)) {
            continue;
        }
        if (frame_variable(f, b, in, stack, &depth)) {
            continue;
        }
        if (push > 1) {
            return SSA_REFUSE_EFFECT; /* an operation defines one value at most */
        }
        define(f, b, in, stack, &depth, pop, push);
    }
    block->exit_depth = depth;
    block->exit_stack = arena_alloc(&f->arena, sizeof *stack * (size_t)(depth > 0 ? depth : 1));
    memcpy(block->exit_stack, stack, sizeof *stack * (size_t)depth);
    return SSA_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
