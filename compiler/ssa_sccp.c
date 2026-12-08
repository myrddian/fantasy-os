/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_sccp.h"

/*
 * Conditional constant propagation (Wegman and Zadeck 1991, "Constant Propagation with Conditional
 * Branches"). Each value starts unknown (TOP) and only moves down, to one constant and then to
 * BOTTOM, and an edge is followed only once the branch before it may take it, so a value that is
 * the same constant on every path that runs is found even through joins and loops. The blocks
 * are visited in reverse post-order until nothing changes, which gives Wegman and Zadeck's result
 * with no def-use chains; each value changes twice at most.
 *
 * The arguments of the entry, SSA_UNDEF, loads, calls and every other operation that ssa_fold does
 * not fold are BOTTOM, as is a division by a zero constant, which keeps its trap. The rewrite by
 * the result is in ssa_sccp_rewrite.c.
 */

static void lower(Sccp *s, int v, int state, uint32_t value)
{
    if (s->state[v] == BOTTOM || (s->state[v] == state && (state != CONSTANT || s->value[v] == value))) {
        return;
    }
    if (s->state[v] == CONSTANT && state == CONSTANT) {
        state = BOTTOM;
    }
    if (state > s->state[v]) {
        s->state[v] = (char)state;
        s->value[v] = value;
        s->changed = 1;
    }
}

/* The value that the edge from predecessor k of block b passes to parameter p, or -1. */
static int passed(const SsaFunc *f, int b, int k, const SsaOp *p)
{
    const SsaBlock *pred = &f->blocks[f->blocks[b].preds[k]];

    if (p->code == SSA_PARAM) {
        return (int)p->imm < pred->exit_depth ? pred->exit_stack[p->imm] : -1;
    }
    return k < p->nargs ? p->args[k] : -1;
}

/* The meet of what the edges that run pass to parameter p of block b. */
static void visit_param(Sccp *s, int b, int p)
{
    const SsaOp *op = &s->f->ops[p];
    int k;

    if (b == 0 || (op->code == SSA_PHI && op->imm == SSA_MEMORY_VAR)) {
        lower(s, p, BOTTOM, 0);
        return;
    }
    for (k = 0; k < s->f->blocks[b].npreds; k++) {
        int v;

        if (!s->taken[s->edge0[b] + k]) {
            continue;
        }
        v = passed(s->f, b, k, op);
        if (v < 0) {
            lower(s, p, BOTTOM, 0);
        } else if (s->state[v] != TOP) {
            lower(s, p, s->state[v], s->value[v]);
        }
    }
}

static void visit_op(Sccp *s, int id)
{
    const SsaOp *op = &s->f->ops[id];
    uint32_t a[2];
    uint32_t r;
    int k;

    if (op->nres == 0) {
        return;
    }
    if (op->code == OP_LIT && op->nargs == 0 && op->kind == OPND_IMM) {
        lower(s, id, CONSTANT, op->imm);
        return;
    }
    if (op->effect || op->mem_in >= 0 || op->nargs == 0 || ssa_fold_arity(op->code) != op->nargs) {
        lower(s, id, BOTTOM, 0);
        return;
    }
    for (k = 0; k < op->nargs; k++) {
        int v = op->args[k];

        if (v < 0 || s->state[v] == BOTTOM) {
            lower(s, id, BOTTOM, 0);
            return;
        }
        if (s->state[v] == TOP) {
            return;
        }
        a[k] = s->value[v];
    }
    if (ssa_fold(op->code, a[0], op->nargs > 1 ? a[1] : 0, &r)) {
        lower(s, id, CONSTANT, r);
    } else {
        lower(s, id, BOTTOM, 0);
    }
}

static void take(Sccp *s, int b, int succ)
{
    const SsaBlock *to = &s->f->blocks[succ];
    int k;

    for (k = 0; k < to->npreds && to->preds[k] != b; k++) {
    }
    if (k < to->npreds && !s->taken[s->edge0[succ] + k]) {
        s->taken[s->edge0[succ] + k] = 1;
        s->changed = 1;
    }
    if (!s->run[succ]) {
        s->run[succ] = 1;
        s->changed = 1;
    }
}

const SsaOp *ssa_sccp_branch(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaOp *last = block->nops > 0 ? &f->ops[block->ops[block->nops - 1]] : NULL;

    return last != NULL && last->code == OP_JZ ? last : NULL;
}

/* The block a JZ jumps to, or -1. */
static int target(const SsaFunc *f, const SsaOp *jz)
{
    return jz->kind == OPND_REF && jz->ref >= 0 && jz->ref < f->nsyms ? f->sym_block[jz->ref] : -1;
}

/* 1 when the JZ jz that ends block b is on a constant whose way is known: to its target, or for a
 * nonzero constant on to the next block, which must exist. Any other JZ may go either way. */
int ssa_sccp_settled(const Sccp *s, int b, const SsaOp *jz)
{
    int cond = jz->args[0];

    return cond >= 0 && s->state[cond] == CONSTANT && (s->value[cond] == 0 || b + 1 < s->f->nblocks);
}

/* Follows the edges out of block b that its transfer may take. The JZ's target may be the next
 * block too, its one successor then. */
static void visit_edges(Sccp *s, int b)
{
    const SsaBlock *block = &s->f->blocks[b];
    const SsaOp *jz = ssa_sccp_branch(s->f, b);
    int cond = jz != NULL ? jz->args[0] : -1;
    int i;

    if (jz != NULL && cond >= 0 && s->state[cond] == TOP) {
        return;
    }
    for (i = 0; i < block->nsuccs; i++) {
        int succ = block->succs[i];

        if (jz == NULL || !ssa_sccp_settled(s, b, jz) ||
            (s->value[cond] == 0 ? succ == target(s->f, jz) : succ == b + 1)) {
            take(s, b, succ);
        }
    }
}

static void propagate(Sccp *s)
{
    const SsaFunc *f = s->f;
    int k;
    int i;

    s->run[0] = 1;
    do {
        s->changed = 0;
        for (k = 0; k < f->nrpo; k++) {
            int b = f->rpo[k];

            if (!s->run[b]) {
                continue;
            }
            for (i = 0; i < f->blocks[b].nparams; i++) {
                visit_param(s, b, f->blocks[b].params[i]);
            }
            for (i = 0; i < f->blocks[b].nops; i++) {
                visit_op(s, f->blocks[b].ops[i]);
            }
            visit_edges(s, b);
        }
    } while (s->changed);
}

static void setup(Sccp *s, SsaFunc *f)
{
    size_t n = (size_t)f->nops + 1;
    int edges = 0;
    int b;
    int i;

    s->f = f;
    s->state = arena_alloc(&f->arena, n);
    s->value = arena_alloc(&f->arena, sizeof *s->value * n);
    s->run = arena_alloc(&f->arena, (size_t)f->nblocks);
    s->edge0 = arena_alloc(&f->arena, sizeof *s->edge0 * (size_t)f->nblocks);
    for (b = 0; b < f->nblocks; b++) {
        s->edge0[b] = edges;
        edges += f->blocks[b].npreds;
    }
    s->taken = arena_alloc(&f->arena, (size_t)edges + 1);
    if (f->undef >= 0) {
        s->state[f->undef] = BOTTOM;
    }
    if (f->memory >= 0) {
        s->state[f->memory] = BOTTOM;
    }
    /* A LIT an earlier round made for a parameter is on no block, so no visit would reach it. */
    for (i = 0; i < f->nops; i++) {
        if (f->ops[i].code == OP_LIT && f->ops[i].nargs == 0 && f->ops[i].kind == OPND_IMM) {
            s->state[i] = CONSTANT;
            s->value[i] = f->ops[i].imm;
        }
    }
}

int ssa_sccp(SsaFunc *f)
{
    Sccp s;

    if (f->nrpo == 0) {
        return 0;
    }
    setup(&s, f);
    propagate(&s);
    return ssa_sccp_rewrite(&s);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
