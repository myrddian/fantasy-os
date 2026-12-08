/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/*
 * Natural loops. An edge t -> h is a back edge when h dominates t; the loop of h is h and
 * every block that reaches a back edge's tail without passing through h. A retreating edge
 * (to a block no later in reverse post-order) whose head does not dominate its tail closes a
 * cycle with several entries. Its blocks are marked irreducible. They retain the depth of any
 * enclosing natural loop.
 */

typedef struct LoopScratch {
    char *member;
    char *forward;
    int *work;
    int *size; /* per header: the number of blocks in its loop */
} LoopScratch;

int ssa_loop_members(const SsaFunc *f, int h, char *member, int *work)
{
    int top = 0;
    int size = 1;
    int i;

    for (i = 0; i < f->nblocks; i++) {
        member[i] = 0;
    }
    member[h] = 1;
    for (i = 0; i < f->blocks[h].npreds; i++) {
        int t = f->blocks[h].preds[i];

        if (ssa_dominates(f, h, t) && !member[t]) {
            member[t] = 1;
            work[top++] = t;
            size++;
        }
    }
    while (top > 0) {
        const SsaBlock *b = &f->blocks[work[--top]];

        for (i = 0; i < b->npreds; i++) {
            int p = b->preds[i];

            if (!member[p] && f->rpo_index[p] >= 0) {
                member[p] = 1;
                work[top++] = p;
                size++;
            }
        }
    }
    return size;
}

static int is_header(const SsaFunc *f, int h)
{
    int i;

    for (i = 0; i < f->blocks[h].npreds; i++) {
        if (ssa_dominates(f, h, f->blocks[h].preds[i])) {
            return 1;
        }
    }
    return 0;
}

static void find_natural(SsaFunc *f, LoopScratch *s)
{
    int h;
    int b;

    for (h = 0; h < f->nblocks; h++) {
        if (f->rpo_index[h] < 0 || !is_header(f, h)) {
            continue;
        }
        s->size[h] = ssa_loop_members(f, h, s->member, s->work);
        for (b = 0; b < f->nblocks; b++) {
            if (!s->member[b]) {
                continue;
            }
            f->blocks[b].loop_depth++;
            if (f->blocks[b].loop_header < 0 || s->size[h] < s->size[f->blocks[b].loop_header]) {
                f->blocks[b].loop_header = h;
            }
        }
    }
}

/* Marks the blocks that lie on a path from s to t: reachable from s and reaching t. */
static void mark_cycle(SsaFunc *f, LoopScratch *sc, int s, int t)
{
    int top = 0;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        sc->forward[b] = 0;
        sc->member[b] = 0;
    }
    for (sc->work[top++] = s, sc->forward[s] = 1; top > 0;) {
        const SsaBlock *blk = &f->blocks[sc->work[--top]];

        for (i = 0; i < blk->nsuccs; i++) {
            if (!sc->forward[blk->succs[i]]) {
                sc->forward[blk->succs[i]] = 1;
                sc->work[top++] = blk->succs[i];
            }
        }
    }
    for (sc->work[top++] = t, sc->member[t] = 1; top > 0;) {
        int cur = sc->work[--top];

        if (sc->forward[cur]) {
            f->blocks[cur].irreducible = 1;
        }
        for (i = 0; i < f->blocks[cur].npreds; i++) {
            int p = f->blocks[cur].preds[i];

            if (!sc->member[p]) {
                sc->member[p] = 1;
                sc->work[top++] = p;
            }
        }
    }
}

static void find_irreducible(SsaFunc *f, LoopScratch *sc)
{
    int t;
    int i;

    for (t = 0; t < f->nblocks; t++) {
        if (f->rpo_index[t] < 0) {
            continue;
        }
        for (i = 0; i < f->blocks[t].nsuccs; i++) {
            int h = f->blocks[t].succs[i];

            if (f->rpo_index[h] <= f->rpo_index[t] && !ssa_dominates(f, h, t)) {
                mark_cycle(f, sc, h, t);
            }
        }
    }
}

void ssa_loops_find(SsaFunc *f)
{
    LoopScratch s;
    size_t n = (size_t)(f->nblocks > 0 ? f->nblocks : 1);
    int b;

    if (f->nrpo == 0) {
        return;
    }
    s.member = arena_alloc(&f->arena, n);
    s.forward = arena_alloc(&f->arena, n);
    s.work = arena_alloc(&f->arena, sizeof *s.work * n);
    s.size = arena_alloc(&f->arena, sizeof *s.size * n);
    for (b = 0; b < f->nblocks; b++) {
        f->blocks[b].loop_header = -1;
        f->blocks[b].loop_depth = 0;
        f->blocks[b].irreducible = 0;
    }
    find_natural(f, &s);
    find_irreducible(f, &s);
}

/* 1 when block b may go on into the next block in index order. */
static int falls_through(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    int code = block->nops > 0 ? f->ops[block->ops[block->nops - 1]].code : -1;

    return code != OP_JMP && code != OP_RET && code != OP_IRET && code != OP_JMPI &&
           code != OP_HALT;
}

/* The JMP or JZ that ends block p when it goes to a label of block h, or -1. */
static int jump_to(const SsaFunc *f, int p, int h)
{
    const SsaBlock *block = &f->blocks[p];
    const SsaOp *last = block->nops > 0 ? &f->ops[block->ops[block->nops - 1]] : NULL;

    if (last != NULL && (last->code == OP_JMP || last->code == OP_JZ) && last->kind == OPND_REF &&
        last->ref >= 0 && last->ref < f->nsyms && f->sym_block[last->ref] == h) {
        return last->id;
    }
    return -1;
}

/* 1 when a preheader can go just before header h: h takes no stack words and has a value in each
 * variable parameter for each predecessor, every predecessor runs, each from outside reaches h by
 * a jump or by falling through, and none from inside falls through into it. */
static int can_split(const SsaFunc *f, int h)
{
    const SsaBlock *head = &f->blocks[h];
    int i;

    for (i = 0; i < head->nparams; i++) {
        const SsaOp *param = &f->ops[head->params[i]];

        if (param->code != SSA_PHI || param->nargs != head->npreds) {
            return 0;
        }
    }
    for (i = 0; i < head->npreds; i++) {
        int p = head->preds[i];
        int falls = p == h - 1 && falls_through(f, p);
        int inside = ssa_dominates(f, h, p);

        if (f->rpo_index[p] < 0 || (inside ? falls : !falls && jump_to(f, p, h) < 0)) {
            return 0;
        }
    }
    return 1;
}

/* The value the outside predecessors of header h pass to its parameter phi, from preheader n: the
 * value they all pass, or a new parameter of n that takes theirs. outside is by index in preds. */
static int outside_value(SsaFunc *f, int n, int phi, const char *outside)
{
    int nargs = f->ops[phi].nargs;
    int value = -1;
    int differ = 0;
    int param;
    int k;

    for (k = 0; k < nargs; k++) {
        if (outside[k]) {
            differ = differ || (value >= 0 && f->ops[phi].args[k] != value);
            value = value >= 0 ? value : f->ops[phi].args[k];
        }
    }
    if (!differ) {
        return value;
    }
    param = ssa_add_param(f, n, SSA_PHI);
    f->ops[param].imm = f->ops[phi].imm;
    f->ops[param].args = arena_alloc(&f->arena, sizeof(int) * (size_t)nargs);
    for (k = 0; k < nargs; k++) {
        if (outside[k]) {
            f->ops[param].args[f->ops[param].nargs++] = f->ops[phi].args[k];
        }
    }
    return param;
}

/* Gives each parameter of header h one value from preheader n in place of those of the outside
 * predecessors, at the first one's index. */
static void split_phis(SsaFunc *f, int n, int h, const char *outside)
{
    int i;
    int k;

    for (i = 0; i < f->blocks[h].nparams; i++) {
        int phi = f->blocks[h].params[i];
        int value = outside_value(f, n, phi, outside);
        int nargs = f->ops[phi].nargs;
        int *args = arena_alloc(&f->arena, sizeof *args * (size_t)nargs);
        int kept = 0;
        int first = 1;

        for (k = 0; k < nargs; k++) {
            if (!outside[k]) {
                args[kept++] = f->ops[phi].args[k];
            } else if (first) {
                args[kept++] = value;
                first = 0;
            }
        }
        f->ops[phi].args = args;
        f->ops[phi].nargs = kept;
    }
}

/* Makes the edges of preheader n, just before header h: each outside predecessor goes to n, by its
 * jump when it has one, and n goes to h. */
static void link_preheader(SsaFunc *f, int n, int h, const char *outside)
{
    SsaBlock *head = &f->blocks[h];
    SsaBlock *pre = &f->blocks[n];
    int *preds = arena_alloc(&f->arena, sizeof *preds * (size_t)head->npreds);
    int kept = 0;
    int k;
    int i;

    pre->preds = arena_alloc(&f->arena, sizeof *pre->preds * (size_t)head->npreds);
    pre->succs = arena_alloc(&f->arena, sizeof *pre->succs);
    pre->succs[pre->nsuccs++] = h;
    for (k = 0; k < head->npreds; k++) {
        int p = head->preds[k];
        int jump = jump_to(f, p, h);

        if (!outside[k]) {
            preds[kept++] = p;
            continue;
        }
        if (pre->npreds == 0) {
            preds[kept++] = n;
        }
        pre->preds[pre->npreds++] = p;
        for (i = 0; i < f->blocks[p].nsuccs; i++) {
            f->blocks[p].succs[i] = f->blocks[p].succs[i] == h ? n : f->blocks[p].succs[i];
        }
        if (jump >= 0) {
            f->ops[jump].ref = pre->label;
            f->ops[jump].insn = -1;
        }
    }
    split_phis(f, n, h, outside);
    head->preds = preds;
    head->npreds = kept;
}

int ssa_loop_preheader(SsaFunc *f, int h)
{
    const SsaBlock *head = &f->blocks[h];
    char *outside;
    int count = 0;
    int last = -1;
    int k;

    if (h <= 0 || h >= f->nblocks || f->rpo_index[h] < 0) {
        return -1;
    }
    outside = arena_alloc(&f->arena, (size_t)head->npreds + 1);
    for (k = 0; k < head->npreds; k++) {
        outside[k] = (char)!ssa_dominates(f, h, head->preds[k]);
        count += outside[k];
        last = outside[k] ? head->preds[k] : last;
    }
    if (count == 1 && f->rpo_index[last] >= 0 && f->blocks[last].nsuccs == 1) {
        return last;
    }
    if (count == 0 || !can_split(f, h)) {
        return -1;
    }
    ssa_cfg_insert_block(f, h);
    link_preheader(f, h, h + 1, outside);
    ssa_cfg_refresh(f);
    return h;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
