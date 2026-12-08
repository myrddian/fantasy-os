/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/*
 * The schedule of step 4's lowering (ssa_lower.h): per block, the steps the lowering writes, with
 * where each operand comes from and where each result goes. It is built once, before the dry run,
 * from the operations in block order and the plain temporaries of ssa_live_compute, and resolved
 * once the homes are chosen.
 */

/* The step of operation op, which comes in block order. A reversed operation (SsaLive.rev) takes
 * its second operand, a temporary, in place and pushes its first after it. Any other takes in place
 * every operand up to its last temporary, which ssa_lower_settle_temps left on top in order with
 * the leaves among them pushed early (place_leaves), and pushes the rest. */
static void make_step(SsaFunc *f, SsaStep *s, int op)
{
    const SsaOp *o = &f->ops[op];
    int rev = f->live->rev[op];
    int last = -1;
    int k;

    for (k = 0; k < o->nargs; k++) {
        last = o->args[k] >= 0 && f->live->temp[o->args[k]] ? k : last;
    }
    s->op = op;
    s->nuses = o->nargs;
    s->uses = arena_alloc(&f->arena, sizeof *s->uses * (size_t)(o->nargs > 0 ? o->nargs : 1));
    s->close = 0;
    s->pre = NULL;
    s->npre = 0;
    for (k = 0; k < o->nargs; k++) {
        s->uses[k].value = o->args[rev ? 1 - k : k];
        s->uses[k].src = (char)((rev ? k == 0 : k <= last) ? SSA_SRC_STACK : SSA_SRC_HOME);
    }
    s->order = (char)(rev ? ssa_lower_order(o->code) : SSA_ORDER_SAME);
    s->emit = (char)ssa_alloc_emitted(o);
    if (!s->emit || o->nres == 0) {
        s->result = SSA_RES_NONE;
    } else {
        s->result = (char)(f->live->temp[op] ? SSA_RES_STACK : SSA_RES_POP);
    }
}

static int is_temp(const SsaFunc *f, int v)
{
    return v >= 0 && f->live->temp[v];
}

/* The index of the step where the tree of the temporary made at step j starts: j, or the start of
 * the first temporary step j takes in place. at gives each value's step. */
static int tree_start(const SsaFunc *f, const SsaSched *sc, const int *at, int j)
{
    for (;;) {
        const SsaStep *s = &sc->steps[j];
        int k;

        for (k = 0; k < s->nuses && s->uses[k].src == SSA_SRC_STACK && !is_temp(f, s->uses[k].value); k++) {
        }
        if (k == s->nuses || s->uses[k].src != SSA_SRC_STACK) {
            return j;
        }
        j = at[s->uses[k].value];
    }
}

/* Calls each leaf that step j takes in place, with the step where it is pushed early: where the
 * tree of the next temporary it takes starts. With fill 0 counts them into npre, else appends them. */
static void each_leaf(const SsaFunc *f, SsaSched *sc, const int *at, int j, int fill)
{
    const SsaStep *s = &sc->steps[j];
    int k;
    int n;

    for (k = 0; k < s->nuses && s->uses[k].src == SSA_SRC_STACK; k++) {
        SsaStep *to;

        if (is_temp(f, s->uses[k].value)) {
            continue;
        }
        for (n = k + 1; n < s->nuses && !is_temp(f, s->uses[n].value); n++) {
        }
        if (n == s->nuses) {
            /* A trailing leaf can be loaded when this step runs. */
            s->uses[k].src = SSA_SRC_HOME;
            continue;
        }
        to = &sc->steps[tree_start(f, sc, at, at[s->uses[n].value])];
        if (fill) {
            to->pre[to->npre].value = s->uses[k].value;
            to->pre[to->npre].src = SSA_SRC_HOME;
        }
        to->npre++;
    }
}

/* Gives each step the leaves pushed early there (SsaStep.pre). Of two steps whose leaves go to the
 * same place, the later is the outer one, so its leaves go first. */
static void place_leaves(SsaFunc *f, SsaSched *sc, int *at)
{
    int j;

    for (j = 0; j < sc->n; j++) {
        at[sc->steps[j].op] = j;
    }
    for (j = 0; j < sc->n; j++) {
        if (f->live->rev[sc->steps[j].op] == 0) {
            each_leaf(f, sc, at, j, 0);
        }
    }
    for (j = 0; j < sc->n; j++) {
        SsaStep *s = &sc->steps[j];

        s->pre = s->npre > 0 ? arena_alloc(&f->arena, sizeof *s->pre * (size_t)s->npre) : NULL;
        s->npre = 0;
    }
    for (j = sc->n - 1; j >= 0; j--) {
        if (f->live->rev[sc->steps[j].op] == 0) {
            each_leaf(f, sc, at, j, 1);
        }
    }
}

void ssa_sched_build(SsaFunc *f, SsaAlloc *a)
{
    int *at = arena_alloc(&f->arena, sizeof *at * (size_t)(f->nops + 1));
    int k;
    int i;

    a->sched = arena_alloc(&f->arena, sizeof *a->sched * (size_t)(f->nblocks + 1));
    memset(a->sched, 0, sizeof *a->sched * (size_t)(f->nblocks + 1));
    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const SsaBlock *block = &f->blocks[b];
        SsaSched *s = &a->sched[b];

        s->n = block->nops;
        s->steps = arena_alloc(&f->arena, sizeof *s->steps * (size_t)(block->nops + 1));
        for (i = 0; i < block->nops; i++) {
            make_step(f, &s->steps[i], block->ops[i]);
        }
        s->copy = ssa_alloc_copy_at(f, b);
        place_leaves(f, s, at);
    }
}

int ssa_sched_source(const SsaFunc *f, const SsaAlloc *a, int v)
{
    if (v < 0 || v == f->undef) {
        return SSA_SRC_ZERO;
    }
    if (ssa_lower_is_constant(&f->ops[v]) || a->home[v] == SSA_HOME_REMAKE) {
        return SSA_SRC_REMAKE;
    }
    if (a->home[v] == SSA_HOME_SLOT) {
        return SSA_SRC_SLOT;
    }
    return a->home[v] == SSA_HOME_FRAME ? SSA_SRC_FRAME : SSA_SRC_HOME;
}

/* Where the result of operation op goes when it leaves the stack. */
static int result_of(const SsaAlloc *a, int op)
{
    if (a->home[op] == SSA_HOME_SLOT) {
        return SSA_RES_SLOT;
    }
    return a->home[op] == SSA_HOME_FRAME ? SSA_RES_FRAME : SSA_RES_DROP;
}

void ssa_sched_resolve(const SsaFunc *f, SsaAlloc *a)
{
    int b;
    int j;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        for (j = 0; j < a->sched[b].n; j++) {
            SsaStep *s = &a->sched[b].steps[j];

            for (k = 0; k < s->nuses; k++) {
                if (s->uses[k].src != SSA_SRC_STACK) {
                    s->uses[k].src = (char)ssa_sched_source(f, a, s->uses[k].value);
                }
            }
            for (k = 0; k < s->npre; k++) {
                s->pre[k].src = (char)ssa_sched_source(f, a, s->pre[k].value);
            }
            if (a->home[s->op] == SSA_HOME_REMAKE) {
                s->emit = 0;
                s->result = SSA_RES_NONE;
            } else if (s->result != SSA_RES_NONE && s->result != SSA_RES_STACK) {
                s->result = (char)result_of(a, s->op);
            }
        }
    }
}

const SsaStep *ssa_sched_find(const SsaFunc *f, const SsaAlloc *a, int op)
{
    const SsaSched *sc = &a->sched[f->ops[op].block];
    int j;

    for (j = 0; j < sc->n && sc->steps[j].op != op; j++) {
    }
    return j < sc->n ? &sc->steps[j] : NULL;
}

int ssa_sched_stacked(const SsaStep *s)
{
    int k = 0;

    while (s != NULL && k < s->nuses && s->uses[k].src == SSA_SRC_STACK) {
        k++;
    }
    return k;
}

int ssa_sched_under(const SsaAlloc *a, const SsaStep *s)
{
    return a->temps[s->op] + s->npre - ssa_sched_stacked(s);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
