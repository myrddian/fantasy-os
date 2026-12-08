/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <string.h>

/* The lifting driver (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2): the
 * refusals, then each reachable block in reverse post-order from the stack its predecessors
 * leave. A block with one predecessor continues that predecessor's exit stack; the entry and
 * every join take their entry stack as parameters, so a back edge processed later only has to
 * agree on the depth. The frame-slot variables and the memory state follow their own
 * definitions (ssa_vars.c), and the trivial parameters they leave go once every block is in. */

int ssa_new_op(SsaFunc *f, int code, int nargs, int block)
{
    SsaOp *op;

    if (f->nops == f->ops_cap) {
        int cap = f->ops_cap == 0 ? 32 : f->ops_cap * 2;
        SsaOp *ops = arena_alloc(&f->arena, sizeof *ops * (size_t)cap);

        if (f->nops > 0) {
            memcpy(ops, f->ops, sizeof *ops * (size_t)f->nops);
        }
        f->ops = ops;
        f->ops_cap = cap;
    }
    op = &f->ops[f->nops];
    op->code = code;
    op->nargs = nargs;
    op->args = nargs > 0 ? arena_alloc(&f->arena, sizeof *op->args * (size_t)nargs) : NULL;
    op->block = block;
    op->id = f->nops;
    op->mem_in = -1;
    op->mem_out = -1;
    op->insn = -1;
    op->address_uses = 0;
    return f->nops++;
}

int ssa_add_param(SsaFunc *f, int b, int code)
{
    SsaBlock *block = &f->blocks[b];
    int id = ssa_new_op(f, code, 0, b);

    if (block->nparams == block->params_cap) {
        int cap = block->params_cap == 0 ? 4 : block->params_cap * 2;
        int *params = arena_alloc(&f->arena, sizeof *params * (size_t)cap);

        if (block->nparams > 0) {
            memcpy(params, block->params, sizeof *params * (size_t)block->nparams);
        }
        block->params = params;
        block->params_cap = cap;
    }
    f->ops[id].nres = 1;
    block->params[block->nparams++] = id;
    return id;
}

/* Raw context and interrupt operations, which the old path keeps as written. */
int ssa_is_context(Op op)
{
    return op == OP_RDCTX || op == OP_WRCTX || op == OP_SPILL || op == OP_SETTVEC ||
           op == OP_SETIVEC || op == OP_IRET || op == OP_EI || op == OP_DI || op == OP_STACKROOM;
}

static SsaRefusal scan(const SsaFunc *f)
{
    const Insn *code = f->im->code;
    SsaRefusal context = SSA_OK;
    int i;

    if (f->is_interrupt) {
        return SSA_REFUSE_INTERRUPT;
    }
    if (f->is_variadic) {
        return SSA_REFUSE_VARIADIC;
    }
    for (i = f->begin; i < f->end; i++) {
        if (code[i].fixed) {
            return SSA_REFUSE_FIXED;
        }
        if (ssa_is_context(code[i].op)) {
            context = SSA_REFUSE_CONTEXT;
        }
    }
    return context;
}

/* Makes the depth words of stack the parameters of block b. A block that takes its stack as
 * parameters has a params array even when it is empty. */
static void make_params(SsaFunc *f, int b, int *stack, int depth)
{
    SsaBlock *block = &f->blocks[b];
    int i;

    block->params_cap = depth + 4;
    block->params = arena_alloc(&f->arena, sizeof *block->params * (size_t)block->params_cap);
    for (i = 0; i < depth; i++) {
        int id = ssa_add_param(f, b, SSA_PARAM);

        f->ops[id].imm = (uint32_t)i;
        stack[i] = id;
    }
}

/* A predecessor of the k-th block in reverse post-order that precedes it there, or -1. */
static int lifted_pred(const SsaFunc *f, int k)
{
    const SsaBlock *block = &f->blocks[f->rpo[k]];
    int i;

    for (i = 0; i < block->npreds; i++) {
        int index = f->rpo_index[block->preds[i]];

        if (index >= 0 && index < k) {
            return block->preds[i];
        }
    }
    return -1;
}

/* Sets up the entry stack of the k-th block in reverse post-order and returns its depth. */
static int entry_stack(SsaFunc *f, int k, int *stack)
{
    int b = f->rpo[k];
    const SsaBlock *block = &f->blocks[b];
    int pred = k == 0 ? -1 : lifted_pred(f, k);
    int depth = k == 0 ? f->arg_words : pred >= 0 ? f->blocks[pred].exit_depth : 0;

    if (pred >= 0 && block->npreds == 1) {
        memcpy(stack, f->blocks[pred].exit_stack, sizeof *stack * (size_t)depth);
    } else {
        make_params(f, b, stack, depth);
    }
    return depth;
}

/* The stack words that block b takes as parameters. */
static int stack_params(const SsaFunc *f, const SsaBlock *block)
{
    int n = 0;
    int i;

    for (i = 0; i < block->nparams; i++) {
        n += f->ops[block->params[i]].code == SSA_PARAM;
    }
    return n;
}

/* Every edge from a lifted block carries the depth its successor was lifted from. */
static SsaRefusal check_joins(const SsaFunc *f)
{
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nsuccs; i++) {
            const SsaBlock *succ = &f->blocks[block->succs[i]];

            if (succ->params != NULL && stack_params(f, succ) != block->exit_depth) {
                return SSA_REFUSE_EFFECT;
            }
        }
    }
    return SSA_OK;
}

SsaRefusal ssa_lift(SsaFunc *f)
{
    SsaRefusal r = scan(f);
    int cap = f->arg_words + (f->end - f->begin) + 1;
    int *stack;
    int k;

    f->undef = -1;
    f->memory = -1;
    if (r != SSA_OK || f->nrpo == 0) {
        return r;
    }
    r = ssa_vars_begin(f);
    if (r != SSA_OK) {
        return r;
    }
    stack = arena_alloc(&f->arena, sizeof *stack * (size_t)cap);
    for (k = 0; k < f->nrpo && r == SSA_OK; k++) {
        int depth = entry_stack(f, k, stack);

        r = ssa_lift_block(f, f->rpo[k], stack, depth, cap);
        if (r == SSA_OK) {
            ssa_vars_filled(f, f->rpo[k]);
        }
    }
    if (r == SSA_OK) {
        r = check_joins(f);
    }
    if (r == SSA_OK) {
        ssa_vars_finish(f);
        ssa_memory_bases(f);
    }
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
