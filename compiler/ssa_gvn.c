/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_gvn.h"

/*
 * Global value numbering and store-to-load forwarding (docs/superpowers/specs/2026-11-30-compiler-
 * ssa-design.md, step 3), over the dominator tree with the scoped table of ssa_gvn_table.c, so an
 * operation only ever takes the value of one that dominates it.
 *
 * Numbered are the pure operations, DIV, MOD, DIVU and MODU (one that dominates with the same
 * operands traps first, if either does) and the tracked loads. A load is keyed by its memory
 * state: the first state up its chain that may change its bytes (ssa_memory_clobbers). A memory
 * parameter is passed when every predecessor's state leads back to one state, or around a loop
 * back to the parameter itself. Two tracked loads of the same address and state read the same
 * bytes; a load whose state is a tracked store of exactly its word, to a known symbol or frame
 * range, reads the stored value. Fresh, device and unmarked loads are never numbered.
 *
 * A redundant operation's uses go to its leader and it leaves its block. A LEAL keeps its uses,
 * since it is cheaper to make again than to keep, but numbering still sees it as its leader.
 * The generated function enters its one frame at entry and leaves it only on return paths.
 */

#define WALK_STEPS 256 /* the states one load's walk may visit before it stops where it is */

typedef struct Gvn {
    SsaFunc *f;
    SsaGvnTable table;
    int *leader;  /* per value */
    char *onpath; /* per value: a memory parameter being passed */
    char *seen;   /* per block: scratch of crosses */
    int *work;    /* per block: scratch of crosses and of the walk */
    int steps;
} Gvn;

/* 1 when op is numbered as a pure value or a division, 2 as a tracked load, else 0. */
static int numbered(const SsaOp *op)
{
    if (op->effect || op->nres != 1 || op->mem_out >= 0) {
        return 0;
    }
    switch (op->code) {
    case OP_LOAD:
    case OP_LOADB:
    case OP_LOADBS:
    case OP_LOADH:
    case OP_LOADHS:
    case OP_LDL: return op->access == ACCESS_TRACKED && op->mem_in >= 0 ? 2 : 0;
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
    case OP_DIV:
    case OP_MOD:
    case OP_DIVU:
    case OP_MODU: return op->mem_in < 0 ? 1 : 0;
    default: return 0;
    }
}

static int settle(Gvn *g, const SsaOp *load, int s);

/* The state memory parameter p stands for as far as load is concerned: the one state every
 * predecessor's leads back to, ignoring those that come around to p, or else p itself. */
static int pass_phi(Gvn *g, const SsaOp *load, int p)
{
    const SsaOp *phi = &g->f->ops[p];
    int result = -1;
    int k;

    if (g->onpath[p]) {
        return p;
    }
    g->onpath[p] = 1;
    for (k = 0; k < phi->nargs && result != p; k++) {
        int t = phi->args[k] >= 0 ? settle(g, load, phi->args[k]) : p;

        if (t != p && result >= 0 && t != result) {
            result = p;
        } else if (t != p) {
            result = t;
        }
    }
    g->onpath[p] = 0;
    return result >= 0 ? result : p;
}

/* The first state from s up the chain that may change the bytes load reads. Stopping early is
 * always sound: nothing between the state returned and s changes them. */
static int settle(Gvn *g, const SsaOp *load, int s)
{
    while (s >= 0 && g->steps-- > 0) {
        const SsaOp *op = &g->f->ops[s];

        if (op->code == SSA_PHI) {
            return pass_phi(g, load, s);
        }
        if (op->code == SSA_MEMORY || op->mem_in < 0 || ssa_memory_clobbers(op, load)) {
            return s;
        }
        s = op->mem_in;
    }
    return s;
}

/* 1 when store wrote exactly the word load reads, at a known place. */
static int forwards(const SsaOp *store, const SsaOp *load)
{
    return store->code == OP_STORE && (load->code == OP_LOAD || load->code == OP_LDL) &&
           store->access == ACCESS_TRACKED && store->base == load->base &&
           (store->base == SSA_BASE_SYMBOL || store->base == SSA_BASE_FRAME) &&
           store->base_ref == load->base_ref && store->base_lo == load->base_lo &&
           store->base_hi == load->base_hi && (uint32_t)store->base_hi - (uint32_t)store->base_lo == 4u;
}

/* 1 when block b lies on a cycle that does not pass block a, which dominates it: a value made in
 * a and used in b comes around that cycle's back edge. */
static int crosses(Gvn *g, int a, int b)
{
    const SsaFunc *f = g->f;
    int top = 0;
    int found = 0;
    int i;

    if (a == b || (f->blocks[b].loop_depth == 0 && !f->blocks[b].irreducible)) {
        return 0;
    }
    for (i = 0; i < f->nblocks; i++) {
        g->seen[i] = (char)(i == a);
    }
    g->work[top++] = b;
    while (top > 0 && !found) {
        const SsaBlock *block = &f->blocks[g->work[--top]];

        for (i = 0; i < block->nsuccs; i++) {
            int s = block->succs[i];

            found = found || s == b;
            if (!g->seen[s]) {
                g->seen[s] = 1;
                g->work[top++] = s;
            }
        }
    }
    return found;
}

/* Records load, whose value now comes from operation from, for the report when that crosses a
 * back edge. */
static void note_loop(Gvn *g, int from, int load)
{
    if (crosses(g, g->f->ops[from].block, g->f->ops[load].block)) {
        ssa_load_list_add(g->f, &g->f->loop_loads, load);
    }
}

/* Numbers operation id. Returns 1 when it equals an earlier value. */
static int visit(Gvn *g, int id)
{
    SsaFunc *f = g->f;
    int kind = numbered(&f->ops[id]);
    int state = -1;
    int found;

    if (kind == 0) {
        return 0;
    }
    if (kind == 2) {
        g->steps = WALK_STEPS;
        state = settle(g, &f->ops[id], f->ops[id].mem_in);
        if (state >= 0 && forwards(&f->ops[state], &f->ops[id])) {
            g->leader[id] = g->leader[f->ops[state].args[0]];
            f->forwarded++;
            note_loop(g, state, id);
            return 1;
        }
    }
    found = ssa_gvn_table_find(&g->table, id, state);
    if (found < 0) {
        return 0;
    }
    g->leader[id] = found;
    if (kind == 2) {
        f->reused++;
        note_loop(g, found, id);
    }
    return 1;
}

/* Visits the blocks in a preorder of the dominator tree, each with the table of its dominators.
 * work holds the path, and mark[k] the table's mark on entering path entry k. Returns the
 * operations found redundant. */
static int walk(Gvn *g, const int *kids, const int *kid0)
{
    SsaFunc *f = g->f;
    int *path = arena_alloc(&f->arena, sizeof *path * (size_t)f->nblocks);
    int *next = arena_alloc(&f->arena, sizeof *next * (size_t)f->nblocks);
    int *mark = arena_alloc(&f->arena, sizeof *mark * (size_t)f->nblocks);
    int depth = 0;
    int changed = 0;
    int i;

    path[0] = 0;
    next[0] = kid0[0];
    mark[0] = 0;
    for (i = 0; i < f->blocks[0].nops; i++) {
        changed += visit(g, f->blocks[0].ops[i]);
    }
    while (depth >= 0) {
        int b = path[depth];

        if (next[depth] == kid0[b + 1]) {
            ssa_gvn_table_pop(&g->table, mark[depth--]);
            continue;
        }
        b = kids[next[depth]++];
        depth++;
        path[depth] = b;
        next[depth] = kid0[b];
        mark[depth] = g->table.nundo;
        for (i = 0; i < f->blocks[b].nops; i++) {
            changed += visit(g, f->blocks[b].ops[i]);
        }
    }
    return changed;
}

/* The dominator tree's children of each reachable block b: kids[kid0[b], kid0[b + 1]). */
static int walk_tree(Gvn *g)
{
    SsaFunc *f = g->f;
    int *kid0 = arena_alloc(&f->arena, sizeof *kid0 * ((size_t)f->nblocks + 1));
    int *kids = arena_alloc(&f->arena, sizeof *kids * ((size_t)f->nblocks + 1));
    int *fill = arena_alloc(&f->arena, sizeof *fill * ((size_t)f->nblocks + 1));
    int b;
    int k;

    for (k = 0; k < f->nrpo; k++) {
        b = f->rpo[k];
        if (f->blocks[b].idom >= 0) {
            kid0[f->blocks[b].idom + 1]++;
        }
    }
    for (b = 0; b < f->nblocks; b++) {
        kid0[b + 1] += kid0[b];
        fill[b] = kid0[b];
    }
    for (k = 0; k < f->nrpo; k++) {
        b = f->rpo[k];
        if (f->blocks[b].idom >= 0) {
            kids[fill[f->blocks[b].idom]++] = b;
        }
    }
    return walk(g, kids, kid0);
}

/* The value a use of v takes. */
static int use(const Gvn *g, int v)
{
    return v >= 0 && g->f->ops[v].code != OP_LEAL ? g->leader[v] : v;
}

/* Gives every use its leader and takes the redundant operations out of their blocks. */
static void rewrite(Gvn *g)
{
    SsaFunc *f = g->f;
    int k;
    int i;
    int j;

    for (k = 0; k < f->nrpo; k++) {
        SsaBlock *block = &f->blocks[f->rpo[k]];
        int kept = 0;

        for (i = 0; i < block->nparams + block->nops; i++) {
            SsaOp *op = &f->ops[i < block->nparams ? block->params[i] : block->ops[i - block->nparams]];

            for (j = 0; j < op->nargs; j++) {
                op->args[j] = use(g, op->args[j]);
            }
        }
        for (i = 0; i < block->exit_depth; i++) {
            block->exit_stack[i] = use(g, block->exit_stack[i]);
        }
        for (i = 0; i < block->nops; i++) {
            if (use(g, block->ops[i]) == block->ops[i]) {
                block->ops[kept++] = block->ops[i];
            }
        }
        block->nops = kept;
    }
}

int ssa_gvn(SsaFunc *f)
{
    Gvn g;
    int changed;
    int i;

    if (f->nrpo == 0) {
        return 0;
    }
    g.f = f;
    g.leader = arena_alloc(&f->arena, sizeof *g.leader * ((size_t)f->nops + 1));
    g.onpath = arena_alloc(&f->arena, (size_t)f->nops + 1);
    g.seen = arena_alloc(&f->arena, (size_t)f->nblocks + 1);
    g.work = arena_alloc(&f->arena, sizeof *g.work * ((size_t)f->nblocks + 1));
    g.steps = 0;
    for (i = 0; i < f->nops; i++) {
        g.leader[i] = i;
    }
    ssa_gvn_table_init(&g.table, f, g.leader);
    changed = walk_tree(&g);
    if (changed > 0) {
        rewrite(&g);
    }
    return changed;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
