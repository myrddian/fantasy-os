/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

/*
 * Block parameters at edges (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 4):
 * each predecessor writes its successors' parameters with one parallel copy. A move whose source
 * already shares its parameter's home (ssa_alloc.c gives a value and the parameter it is passed to
 * one home where it may) costs nothing. The others run one at a time, each one whose home no
 * pending move still reads first, as a push of the source and a PUT or STL. What is left is cycles
 * of homes. One is broken with one extra push: the source of one move is pushed, and XCH (for a
 * frame word LDL, SWAP and STL) swaps it into that move's home, which brings up the word another
 * move of the cycle reads, until the last home, which no pending move reads, takes the top with a
 * PUT. A swap of two values is then PICK, XCH and PUT.
 *
 * The copy goes at the predecessor's exit, before its branch (ssa.h, SsaLive). A JZ block whose
 * copy into one successor would overwrite a parameter the other successor still needs, or the JZ
 * reads, splits that copy off (ssa_lower.h, SSA_SPLIT_TARGET); a JMPI in that case is refused.
 */

/* The successor other than the fall-through, which is the next block in layout. */
int ssa_edges_target(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];

    return block->nsuccs == 2 && block->succs[0] == b + 1 ? block->succs[1] : block->succs[0];
}

int ssa_edges_is_split(const SsaFunc *f, const SsaAlloc *a, int b, int s)
{
    int split = a->split[b];

    return ((split & SSA_SPLIT_TARGET) && s == ssa_edges_target(f, b)) ||
           ((split & SSA_SPLIT_NEXT) && s == b + 1);
}

/* 1 when block b passes value v to a parameter of its successor other. */
static int passes(const SsaFunc *f, int b, int other, int v)
{
    const SsaBlock *succ = &f->blocks[other];
    int i;

    for (i = 0; i < succ->nparams; i++) {
        int q = succ->params[i];

        if (ssa_lower_is_var_param(&f->ops[q]) && ssa_lower_passed(f, b, other, q) == v) {
            return 1;
        }
    }
    return 0;
}

/* 1 when block b's copy into successor s would overwrite a parameter of s that the edge to block
 * other still needs: one live into other or passed to its parameters by b. */
static int clashes_other(const SsaFunc *f, int b, int s, int other)
{
    const SsaBlock *succ = &f->blocks[s];
    int i;

    for (i = 0; i < succ->nparams; i++) {
        int p = succ->params[i];

        if (ssa_lower_is_var_param(&f->ops[p]) && f->live->uses[p] > 0 &&
            (ssa_live_in(f, other, p) || passes(f, b, other, p))) {
            return 1;
        }
    }
    return 0;
}

/* 1 when block b's copy into successor s would overwrite a parameter of s still needed after it:
 * by the branch op, or on the edge to any other successor. */
static int clashes(const SsaFunc *f, int b, int s, const SsaOp *branch)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaBlock *succ = &f->blocks[s];
    int i;
    int j;

    for (i = 0; i < block->nsuccs; i++) {
        if (block->succs[i] != s && clashes_other(f, b, s, block->succs[i])) {
            return 1;
        }
    }
    for (i = 0; i < succ->nparams; i++) {
        for (j = 0; j < branch->nargs; j++) {
            if (branch->args[j] == succ->params[i] && f->live->uses[succ->params[i]] > 0) {
                return 1;
            }
        }
    }
    return 0;
}

int ssa_edges_split(const SsaFunc *f, SsaAlloc *a, int b)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaOp *branch;
    int target;
    int i;

    a->split[b] = 0;
    if (block->nsuccs < 2) {
        return 1;
    }
    branch = &f->ops[block->ops[block->nops - 1]];
    if (branch->code == OP_JMPI) {
        for (i = 0; i < block->nsuccs; i++) {
            if (clashes(f, b, block->succs[i], branch)) {
                return 0;
            }
        }
        return 1;
    }
    target = ssa_edges_target(f, b);
    a->split[b] = (char)((clashes(f, b, target, branch) ? SSA_SPLIT_TARGET : 0) |
                         (clashes(f, b, b + 1, branch) ? SSA_SPLIT_NEXT : 0));
    return 1;
}

typedef struct Move {
    int dst; /* the parameter */
    int src; /* the value passed */
} Move;

/* The pending move other than skip that reads the home of v, or -1. */
static int reader(const SsaEmit *e, const Move *m, int n, int v, int skip)
{
    int i;

    for (i = 0; i < n; i++) {
        if (i != skip && m[i].src >= 0 && ssa_emit_same_home(e, m[i].src, v)) {
            return i;
        }
    }
    return -1;
}

static void take(Move *m, int *n, int i)
{
    m[i] = m[--*n];
}

/* Breaks the cycle through m[0]. */
static void cycle(SsaEmit *e, Move *m, int *n)
{
    int dst = m[0].dst;
    int next;

    ssa_emit_load(e, m[0].src);
    take(m, n, 0);
    for (next = reader(e, m, *n, dst, -1); next >= 0; next = reader(e, m, *n, dst, -1)) {
        ssa_emit_exchange(e, dst);
        dst = m[next].dst;
        take(m, n, next);
    }
    ssa_emit_store(e, dst);
}

/* The moves into the parameters of successor s of block b that need code. */
static int moves_into(SsaEmit *e, int b, int s, Move *m, int n)
{
    const SsaFunc *f = e->f;
    const SsaBlock *succ = &f->blocks[s];
    int i;

    for (i = 0; i < succ->nparams; i++) {
        int p = succ->params[i];
        int home = e->a->home[p];
        int v;

        if (!ssa_lower_is_var_param(&f->ops[p]) || (home != SSA_HOME_SLOT && home != SSA_HOME_FRAME) ||
            (e->placed != NULL && e->placed[p])) {
            continue;
        }
        v = ssa_lower_passed(f, b, s, p);
        if (!ssa_emit_same_home(e, p, v)) {
            m[n].dst = p;
            m[n].src = v;
            n++;
        }
    }
    return n;
}

void ssa_edges_copy(SsaEmit *e, int b, int only)
{
    SsaFunc *f = e->f;
    const SsaBlock *block = &f->blocks[b];
    Move *m;
    int count = 0;
    int n = 0;
    int i;

    for (i = 0; i < block->nsuccs; i++) {
        count += f->blocks[block->succs[i]].nparams;
    }
    if (count == 0) {
        return;
    }
    m = arena_alloc(&f->arena, sizeof *m * (size_t)count);
    for (i = 0; i < block->nsuccs; i++) {
        int s = block->succs[i];

        if (only >= 0 ? s == only : !ssa_edges_is_split(f, e->a, b, s)) {
            n = moves_into(e, b, s, m, n);
        }
    }
    while (n > 0) {
        for (i = 0; i < n && reader(e, m, n, m[i].dst, i) >= 0; i++) {
        }
        if (i == n) {
            cycle(e, m, &n);
            continue;
        }
        ssa_emit_load(e, m[i].src);
        ssa_emit_store(e, m[i].dst);
        take(m, &n, i);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
