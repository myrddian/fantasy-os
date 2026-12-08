/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_sccp.h"

/* The rewrite after conditional constant propagation (ssa_sccp.c). A constant value becomes a LIT:
 * an operation in place, a parameter by a new LIT that takes its uses. A JZ on a constant becomes
 * a JMP when it always jumps and goes when it never does, and the edges and blocks that never run
 * leave the graph (ssa_cfg_edit.c), so the lowering sees one consistent graph. */

static void make_constant(SsaOp *op, uint32_t value)
{
    op->code = OP_LIT;
    op->nargs = 0;
    op->kind = OPND_IMM;
    op->imm = value;
    op->ref = -1;
    op->access = ACCESS_UNMARKED;
    op->effect = 0;
    op->insn = -1;
}

static int is_constant(const SsaOp *op)
{
    return op->code == OP_LIT && op->nargs == 0 && op->kind == OPND_IMM;
}

/* Gives the uses in the blocks that run of each value v with repl[v] >= 0 to repl[v]. */
static void rename(const Sccp *s, const int *repl, int n)
{
    SsaFunc *f = s->f;
    int b;
    int i;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        SsaBlock *block = &f->blocks[b];

        for (i = 0; s->run[b] && i < block->nparams + block->nops; i++) {
            SsaOp *op = &f->ops[i < block->nparams ? block->params[i] : block->ops[i - block->nparams]];

            for (k = 0; k < op->nargs; k++) {
                op->args[k] = op->args[k] >= 0 && op->args[k] < n && repl[op->args[k]] >= 0 ?
                                  repl[op->args[k]] : op->args[k];
            }
        }
        for (i = 0; s->run[b] && i < block->exit_depth; i++) {
            int v = block->exit_stack[i];

            block->exit_stack[i] = v >= 0 && v < n && repl[v] >= 0 ? repl[v] : v;
        }
    }
}

/* Makes each constant value of the blocks that run a LIT. Returns how many it made. */
static int fold_values(Sccp *s)
{
    SsaFunc *f = s->f;
    int n = f->nops;
    int *repl = arena_alloc(&f->arena, sizeof *repl * (size_t)(n + 1));
    int folded = 0;
    int b;
    int i;

    for (i = 0; i < n; i++) {
        repl[i] = -1;
    }
    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; s->run[b] && i < f->blocks[b].nparams; i++) {
            int p = f->blocks[b].params[i];

            if (s->state[p] == CONSTANT) {
                repl[p] = ssa_new_op(f, OP_LIT, 0, b);
                make_constant(&f->ops[repl[p]], s->value[p]);
                f->ops[repl[p]].nres = 1;
                folded++;
            }
        }
        for (i = 0; s->run[b] && i < f->blocks[b].nops; i++) {
            int id = f->blocks[b].ops[i];

            if (s->state[id] == CONSTANT && !is_constant(&f->ops[id])) {
                make_constant(&f->ops[id], s->value[id]);
                folded++;
            }
        }
    }
    rename(s, repl, n);
    return folded;
}

/* Takes out every edge that leaves a block that runs and never runs. The edges go after all are
 * found, as taken is by the original predecessor indices. */
static void cut_edges(Sccp *s)
{
    SsaFunc *f = s->f;
    int *cut;
    int n = 0;
    int b;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        n += f->blocks[b].npreds;
    }
    cut = arena_alloc(&f->arena, sizeof *cut * (size_t)(2 * n + 1));
    n = 0;
    for (b = 0; b < f->nblocks; b++) {
        for (k = 0; f->rpo_index[b] >= 0 && k < f->blocks[b].npreds; k++) {
            if (s->run[f->blocks[b].preds[k]] && !s->taken[s->edge0[b] + k]) {
                cut[n++] = f->blocks[b].preds[k];
                cut[n++] = b;
            }
        }
    }
    for (k = 0; k < n; k += 2) {
        ssa_cfg_remove_edge(f, cut[k], cut[k + 1]);
    }
}

/* Makes each JZ on a constant a JMP or takes it out. Returns how many it settled. */
static int settle_branches(Sccp *s)
{
    SsaFunc *f = s->f;
    int settled = 0;
    int b;

    for (b = 0; b < f->nblocks; b++) {
        SsaBlock *block = &f->blocks[b];
        const SsaOp *jz = s->run[b] ? ssa_sccp_branch(f, b) : NULL;
        SsaOp *jmp;

        if (jz == NULL || !ssa_sccp_settled(s, b, jz)) {
            continue;
        }
        settled++;
        if (s->value[jz->args[0]] != 0) {
            block->nops--;
            continue;
        }
        jmp = &f->ops[block->ops[block->nops - 1]];
        jmp->code = OP_JMP;
        jmp->nargs = 0;
        jmp->insn = -1;
    }
    return settled;
}

/* An operation that runs on a value still unknown, which no analysis that finished leaves: if
 * one does, the analysis cannot be trusted, so nothing changes. */
static int unsettled(const Sccp *s)
{
    const SsaFunc *f = s->f;
    int b;
    int i;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; s->run[b] && i < f->blocks[b].nops; i++) {
            const SsaOp *op = &f->ops[f->blocks[b].ops[i]];

            for (k = 0; k < op->nargs; k++) {
                if (op->args[k] >= 0 && s->state[op->args[k]] == TOP) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

int ssa_sccp_rewrite(Sccp *s)
{
    SsaFunc *f = s->f;
    int settled;
    int folded;

    if (unsettled(s)) {
        return 0;
    }
    settled = settle_branches(s);
    if (settled > 0) {
        cut_edges(s);
    }
    folded = fold_values(s);
    if (settled > 0) {
        ssa_cfg_refresh(f);
    }
    f->folded += folded;
    f->branches += settled;
    return folded + settled;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
