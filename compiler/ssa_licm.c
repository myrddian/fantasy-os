/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/*
 * Loop-invariant code motion (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 3),
 * innermost loops first. A value is invariant in a loop when no block of the loop defines it, when
 * it is a constant (written again at each use, so it moves with the operations that use it), or
 * when it has already moved. These move to the loop's preheader (ssa_loop_preheader), in their
 * order, before the preheader's closing jump:
 *
 * - a pure operation whose operands are all invariant, from anywhere in the loop: it cannot trap
 *   and touches no memory, so running it when the loop body would not is harmless;
 * - DIV, MOD, DIVU and MODU with invariant operands, and a tracked load (never a fresh, device or
 *   unmarked one) of an invariant address that no operation of the loop may clobber
 *   (ssa_memory_clobbers). Each may trap, so it moves only from where every entry to the loop
 *   reaches it before anything else that may trap or touch memory: the header, after nothing that
 *   stays but pure operations. The preheader always goes on into the header, so the moved copy
 *   runs exactly when the first run of the original would, and a loop that may run its body zero
 *   times keeps every such operation of its body.
 *
 * A moved load reads the memory state the preheader passes to the header. A loop with an
 * irreducible block is left: such a block keeps the loop's header and depth (ssa_loops.c), but its
 * cycle has more than one entry.
 */

typedef struct Licm {
    SsaFunc *f;
    int h;          /* the header */
    char *member;   /* per block: in the loop */
    char *moved;    /* per value: moving to the preheader */
    int *list;      /* the values moving, in order */
    int n;
    int *makers;    /* the operations of the loop that make a memory state */
    int nmakers;
    int state;      /* the header's memory parameter, or -1 */
    int *work;      /* per block: scratch of ssa_loop_members */
    int ops_cap;    /* the values and blocks the scratch covers, which a new preheader adds to */
    int blocks_cap;
} Licm;

enum { STAYS, PURE, TRAPS, LOADS };

/* What kind of operation op is for moving. The arithmetic is what ssa_fold folds: pure, but for
 * the divisions, which trap on a zero divisor. */
static int kind(const SsaOp *op)
{
    if (op->effect || op->nres != 1 || op->mem_out >= 0) {
        return STAYS;
    }
    switch (op->code) {
    case OP_LOAD:
    case OP_LOADB:
    case OP_LOADBS:
    case OP_LOADH:
    case OP_LOADHS:
    case OP_LDL: return op->access == ACCESS_TRACKED && op->mem_in >= 0 ? LOADS : STAYS;
    default: break;
    }
    if (ssa_fold_arity(op->code) == 0 || op->mem_in >= 0) {
        return STAYS;
    }
    return op->code == OP_DIV || op->code == OP_MOD || op->code == OP_DIVU || op->code == OP_MODU ?
               TRAPS : PURE;
}

static int is_constant(const SsaOp *op)
{
    return op->code == OP_LIT && op->nargs == 0;
}

static int invariant(const Licm *l, int v)
{
    return v >= 0 && (is_constant(&l->f->ops[v]) || l->moved[v] || !l->member[l->f->ops[v].block]);
}

/* 1 when load reads the bytes it would on entry to the loop: no operation of the loop may change
 * them, and its state comes from outside when the header has no memory parameter (then the loop
 * makes no state). */
static int reads_entry(const Licm *l, const SsaOp *load)
{
    int i;

    if (l->state < 0 && l->member[l->f->ops[load->mem_in].block]) {
        return 0;
    }
    for (i = 0; i < l->nmakers; i++) {
        if (ssa_memory_clobbers(&l->f->ops[l->makers[i]], load)) {
            return 0;
        }
    }
    return 1;
}

/* Decides whether operation id moves; quiet is 1 when it would run on every entry to the loop
 * before anything that may trap or touch memory. Its constant operands in the loop move first. */
static int consider(Licm *l, int id, int quiet)
{
    const SsaOp *op = &l->f->ops[id];
    int k = kind(op);
    int i;

    if (k == STAYS || (k != PURE && !quiet) || (k == LOADS && !reads_entry(l, op))) {
        return 0;
    }
    for (i = 0; i < op->nargs; i++) {
        if (!invariant(l, op->args[i])) {
            return 0;
        }
    }
    for (i = 0; i < op->nargs; i++) {
        int v = op->args[i];

        if (!l->moved[v] && l->member[l->f->ops[v].block]) {
            l->moved[v] = 1;
            l->list[l->n++] = v;
        }
    }
    l->moved[id] = 1;
    l->list[l->n++] = id;
    return 1;
}

/* Fills the list of values that move, block by block in reverse post-order. Returns 0 when the loop
 * has an irreducible block. */
static int choose(Licm *l)
{
    SsaFunc *f = l->f;
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        if (l->member[f->rpo[k]] && block->irreducible) {
            return 0;
        }
        for (i = 0; l->member[f->rpo[k]] && i < block->nops; i++) {
            if (f->ops[block->ops[i]].mem_out >= 0) {
                l->makers[l->nmakers++] = block->ops[i];
            }
        }
    }
    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];
        int quiet = f->rpo[k] == l->h;

        for (i = 0; l->member[f->rpo[k]] && i < block->nops; i++) {
            int id = block->ops[i];

            if (!consider(l, id, quiet) && !is_constant(&f->ops[id])) {
                quiet = quiet && kind(&f->ops[id]) == PURE;
            }
        }
    }
    return 1;
}

/* The memory state that preheader p passes to its header's memory parameter phi, or -1. */
static int entry_state(const SsaFunc *f, int p, int phi)
{
    const SsaBlock *head = &f->blocks[f->blocks[p].succs[0]];
    int k;

    for (k = 0; k < head->npreds && head->preds[k] != p; k++) {
    }
    return phi >= 0 && k < f->ops[phi].nargs ? f->ops[phi].args[k] : -1;
}

/* Takes the listed values out of their blocks and puts them in p, before the jump that ends it, if
 * any: p goes only to the header, so it ends with no other transfer. */
static void move(Licm *l, int p)
{
    SsaFunc *f = l->f;
    SsaBlock *pre = &f->blocks[p];
    int *ops = arena_alloc(&f->arena, sizeof *ops * (size_t)(pre->nops + l->n));
    int last = pre->nops > 0 ? f->ops[pre->ops[pre->nops - 1]].code : -1;
    int tail = last == OP_JMP || last == OP_JZ || last == OP_JMPI;
    int n = 0;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        SsaBlock *block = &f->blocks[b];
        int kept = 0;

        for (i = 0; i < block->nops; i++) {
            if (!l->moved[block->ops[i]]) {
                block->ops[kept++] = block->ops[i];
            }
        }
        block->nops = kept;
    }
    for (i = 0; i < pre->nops - tail; i++) {
        ops[n++] = pre->ops[i];
    }
    for (i = 0; i < l->n; i++) {
        ops[n++] = l->list[i];
        f->ops[l->list[i]].block = p;
    }
    for (i = pre->nops - tail; i < pre->nops; i++) {
        ops[n++] = pre->ops[i];
    }
    pre->ops = ops;
    pre->nops = n;
}

/* Makes the scratch of l cover the function, which grows with each preheader made, and sets it up
 * for the loop of header h, with the header's memory parameter. */
static void ready(Licm *l, int h)
{
    SsaFunc *f = l->f;
    int i;

    if (l->ops_cap < f->nops + 1) {
        l->ops_cap = 2 * f->nops + 1;
        l->moved = arena_alloc(&f->arena, (size_t)l->ops_cap);
        l->list = arena_alloc(&f->arena, sizeof *l->list * (size_t)l->ops_cap);
        l->makers = arena_alloc(&f->arena, sizeof *l->makers * (size_t)l->ops_cap);
    }
    if (l->blocks_cap < f->nblocks) {
        l->blocks_cap = 2 * f->nblocks;
        l->member = arena_alloc(&f->arena, (size_t)l->blocks_cap);
        l->work = arena_alloc(&f->arena, sizeof *l->work * (size_t)l->blocks_cap);
    }
    for (i = 0; i < f->nops; i++) {
        l->moved[i] = 0;
    }
    l->h = h;
    l->n = 0;
    l->nmakers = 0;
    l->state = -1;
    for (i = 0; i < f->blocks[h].nparams; i++) {
        const SsaOp *phi = &f->ops[f->blocks[h].params[i]];

        l->state = phi->code == SSA_PHI && phi->imm == SSA_MEMORY_VAR ? phi->id : l->state;
    }
    ssa_loop_members(f, h, l->member, l->work);
}

/* Moves what may leave the loop of header h. Returns the operations other than constants moved. */
static int hoist(Licm *l, int h)
{
    SsaFunc *f = l->f;
    int p;
    int state;
    int count = 0;
    int i;

    ready(l, h);
    if (!choose(l) || l->n == 0) {
        return 0;
    }
    p = ssa_loop_preheader(f, h);
    if (p < 0) {
        return 0;
    }
    state = entry_state(f, p, l->state);
    move(l, p);
    for (i = 0; i < l->n; i++) {
        SsaOp *op = &f->ops[l->list[i]];

        if (kind(op) == LOADS) {
            op->mem_in = state >= 0 ? state : op->mem_in;
            ssa_load_list_add(f, &f->licm_loads, op->id);
        }
        count += !is_constant(op);
    }
    return count;
}

int ssa_licm(SsaFunc *f)
{
    Licm l;
    int depth = 0;
    int moved = 0;
    int b;

    l.f = f;
    l.ops_cap = 0;
    l.blocks_cap = 0;
    for (b = 0; b < f->nblocks; b++) {
        if (f->rpo_index[b] >= 0 && f->blocks[b].loop_depth > depth) {
            depth = f->blocks[b].loop_depth;
        }
    }
    for (; depth > 0; depth--) {
        for (b = f->nblocks - 1; b > 0; b--) {
            const SsaBlock *block = &f->blocks[b];

            if (f->rpo_index[b] >= 0 && block->loop_header == b && block->loop_depth == depth) {
                moved += hoist(&l, b);
            }
        }
    }
    f->hoisted += moved;
    return moved;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
