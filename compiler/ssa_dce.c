/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/*
 * Dead code elimination by marking (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md,
 * step 3). Every operation of a reachable block that may do more than make its value is live, and
 * so is each value a live operation or a live parameter uses; a stack parameter uses what each
 * predecessor leaves in its place on the exit stack. The rest goes: pure operations nothing uses,
 * and the parameters of joins that nothing uses, with the values only they kept. The entry's
 * parameters are the arguments the caller pushed and always stay.
 *
 * Only the pure operations of the list below may go. Loads and stores of every kind, calls, CALLI,
 * operations with a recorded stack effect, DIV, MOD, DIVU and MODU (which trap on a zero divisor)
 * and every operation on the memory chain stay, used or not.
 */

static int is_pure(const SsaOp *op)
{
    if (op->effect || op->mem_in >= 0 || op->mem_out >= 0 || op->nres != 1) {
        return 0;
    }
    switch (op->code) {
    case OP_LIT:
    case OP_LEAL:
    case OP_ADD:
    case OP_SUB:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_ULT:
    case OP_LT:
    case OP_GT:
    case OP_LE:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
    case OP_MUL:
    case OP_NEG:
    case OP_NOT:
    case SSA_PARAM: return 1;
    case SSA_PHI: return op->imm != SSA_MEMORY_VAR;
    default: return 0;
    }
}

typedef struct Dce {
    SsaFunc *f;
    char *live;
    int *work;
    int top;
} Dce;

static void mark(Dce *d, int v)
{
    if (v >= 0 && !d->live[v]) {
        d->live[v] = 1;
        d->work[d->top++] = v;
    }
}

static void mark_roots(Dce *d)
{
    const SsaFunc *f = d->f;
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nparams; i++) {
            if (f->rpo[k] == 0 || !is_pure(&f->ops[block->params[i]])) {
                mark(d, block->params[i]);
            }
        }
        for (i = 0; i < block->nops; i++) {
            if (!is_pure(&f->ops[block->ops[i]])) {
                mark(d, block->ops[i]);
            }
        }
    }
}

/* Marks what each live value uses until nothing more is live. */
static void mark_uses(Dce *d)
{
    const SsaFunc *f = d->f;
    int i;

    while (d->top > 0) {
        const SsaOp *op = &f->ops[d->work[--d->top]];

        for (i = 0; i < op->nargs; i++) {
            mark(d, op->args[i]);
        }
        if (op->code != SSA_PARAM || op->block == 0) {
            continue;
        }
        for (i = 0; i < f->blocks[op->block].npreds; i++) {
            const SsaBlock *pred = &f->blocks[f->blocks[op->block].preds[i]];

            if (f->rpo_index[f->blocks[op->block].preds[i]] >= 0 && (int)op->imm < pred->exit_depth) {
                mark(d, pred->exit_stack[op->imm]);
            }
        }
    }
}

/* Keeps the live entries of list[0, *n) in order. Returns how many went. */
static int sweep(const Dce *d, int *list, int *n)
{
    int kept = 0;
    int i;

    for (i = 0; i < *n; i++) {
        if (d->live[list[i]]) {
            list[kept++] = list[i];
        }
    }
    i = *n - kept;
    *n = kept;
    return i;
}

int ssa_dce(SsaFunc *f)
{
    Dce d;
    int removed = 0;
    int k;

    if (f->nrpo == 0) {
        return 0;
    }
    d.f = f;
    d.live = arena_alloc(&f->arena, (size_t)f->nops + 1);
    d.work = arena_alloc(&f->arena, sizeof *d.work * ((size_t)f->nops + 1));
    d.top = 0;
    mark_roots(&d);
    mark_uses(&d);
    for (k = 0; k < f->nrpo; k++) {
        SsaBlock *block = &f->blocks[f->rpo[k]];

        removed += sweep(&d, block->ops, &block->nops);
        if (f->rpo[k] != 0) {
            removed += sweep(&d, block->params, &block->nparams);
        }
    }
    f->removed += removed;
    return removed;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
