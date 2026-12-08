/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/*
 * Interference for step 4's allocation (ssa_alloc.c). The candidates are the values that need a
 * home: an operation's result or a block parameter that is used, is no constant and is no plain
 * stack temporary. In SSA form two values interfere when one is live where the other is defined,
 * so the schedule of each reachable block (ssa_sched.c) is walked backwards from what its
 * successors need: an operation's result
 * interferes with every candidate live after it, and the parameters an exit copy writes interfere
 * with every candidate live after the copy, and with each other, except the very value each one
 * is given there, which may then share its home and need no copy. The values live across each
 * call are recorded for the call charge (ssa_alloc_calls.c). A copy split off the exit copy
 * (ssa_lower.h, SSA_SPLIT_TARGET) runs on its own edge, after the branch, where only what that
 * successor needs is live, and its sources are live across the branch.
 */

static int has(const uint32_t *set, int v)
{
    return (set[v >> 5] >> (v & 31)) & 1u;
}

static void add(uint32_t *set, int v)
{
    set[v >> 5] |= 1u << (v & 31);
}

int ssa_interferes(const SsaGraph *g, int a, int b)
{
    return has(g->bits + (size_t)a * (size_t)g->words, b);
}

static void link(SsaGraph *g, int a, int b)
{
    if (a >= 0 && b >= 0 && a != b) {
        add(g->bits + (size_t)a * (size_t)g->words, b);
        add(g->bits + (size_t)b * (size_t)g->words, a);
    }
}

static int candidate(const SsaGraph *g, const SsaFunc *f, int v)
{
    return v >= 0 && v < f->nops ? g->index[v] : -1;
}

/* Records that candidate c is live under t temporaries in block b. */
static void deepen(const SsaFunc *f, SsaGraph *g, int c, int t, int b)
{
    if (c < 0) {
        return;
    }
    if (t > g->tmax[c] || (t == g->tmax[c] && ssa_block_weight(f, b) > ssa_block_weight(f, g->deep[c]))) {
        g->tmax[c] = t;
        g->deep[c] = b;
    }
}

/* Every candidate of live is live under t temporaries in block b, and with >= 0 interferes with
 * candidate with, unless it is value spare. */
static void each_live(const SsaFunc *f, SsaGraph *g, const uint32_t *live, int t, int b, int with,
                      int spare)
{
    int words = f->live->words;
    int w;
    int k;

    for (w = 0; w < words; w++) {
        for (k = 0; k < 32 && live[w] != 0; k++) {
            int v = w * 32 + k;

            if (((live[w] >> k) & 1u) && v < f->nops && g->index[v] >= 0) {
                deepen(f, g, g->index[v], t, b);
                if (v != spare) {
                    link(g, with, g->index[v]);
                }
            }
        }
    }
}

/* The parallel copy of block b into successor s, with live what is live after it: each parameter
 * written interferes with that, but for the value it is given, and with the others written in the
 * same copy, listed in written[0, *n). Each such parameter and value are copy partners. */
static void copy_into(const SsaFunc *f, SsaGraph *g, int b, int s, uint32_t *live, int t, int *written,
                      int *n)
{
    const SsaBlock *succ = &f->blocks[s];
    int i;
    int j;

    for (i = 0; i < succ->nparams; i++) {
        int p = succ->params[i];
        int cp = candidate(g, f, p);
        int v;

        if (cp < 0) {
            continue;
        }
        v = ssa_lower_passed(f, b, s, p);
        deepen(f, g, cp, t, b);
        each_live(f, g, live, t, b, cp, v);
        for (j = 0; j < *n; j++) {
            link(g, cp, written[j]);
        }
        written[(*n)++] = cp;
        if (candidate(g, f, v) >= 0) {
            g->pair[2 * g->npairs] = cp;
            g->pair[2 * g->npairs + 1] = candidate(g, f, v);
            g->npairs++;
        }
    }
}

/* Adds what block b passes to successor s to live. */
static void sources(const SsaFunc *f, const SsaGraph *g, int b, int s, uint32_t *live)
{
    const SsaBlock *succ = &f->blocks[s];
    int i;

    for (i = 0; i < succ->nparams; i++) {
        int p = succ->params[i];
        int v = candidate(g, f, p) >= 0 ? ssa_lower_passed(f, b, s, p) : -1;

        if (candidate(g, f, v) >= 0) {
            add(live, v);
        }
    }
}

static void or_in(const SsaFunc *f, uint32_t *live, int s)
{
    const uint32_t *in = f->live->in + (size_t)s * (size_t)f->live->words;
    int w;

    for (w = 0; w < f->live->words; w++) {
        live[w] |= in[w];
    }
}

/* Sets live to what is live after block b's branch, with the split copies' interference. */
static void after_branch(const SsaFunc *f, const SsaAlloc *a, SsaGraph *g, int b, uint32_t *live,
                         uint32_t *scratch, int *written)
{
    const SsaBlock *block = &f->blocks[b];
    size_t bytes = sizeof *live * (size_t)f->live->words;
    int i;
    int n;

    memset(live, 0, bytes);
    for (i = 0; i < block->nsuccs; i++) {
        int s = block->succs[i];

        or_in(f, live, s);
        if (ssa_edges_is_split(f, a, b, s)) {
            memset(scratch, 0, bytes);
            or_in(f, scratch, s);
            n = 0;
            copy_into(f, g, b, s, scratch, 1, written, &n);
            sources(f, g, b, s, live);
        }
    }
}

/* The exit copy of block b, into the successors whose copies are not split off. */
static void exit_copy(const SsaFunc *f, const SsaAlloc *a, SsaGraph *g, int b, uint32_t *live,
                      int *written)
{
    const SsaBlock *block = &f->blocks[b];
    int t = a->exit_temps[b] + 1;
    int n = 0;
    int i;

    for (i = 0; i < block->nsuccs; i++) {
        if (!ssa_edges_is_split(f, a, b, block->succs[i])) {
            copy_into(f, g, b, block->succs[i], live, t, written, &n);
        }
    }
    for (i = 0; i < block->nsuccs; i++) {
        if (!ssa_edges_is_split(f, a, b, block->succs[i])) {
            sources(f, g, b, block->succs[i], live);
        }
    }
}

static int is_call(const SsaOp *op)
{
    return op->code == OP_CALL || op->code == OP_CALLI;
}

/* Records the values live across a call, those live after it but its own result. */
static void cross(const SsaFunc *f, SsaGraph *g, const SsaOp *op, const uint32_t *live)
{
    uint32_t *row = g->across + (size_t)g->ncalls * (size_t)f->live->words;

    memcpy(row, live, sizeof *row * (size_t)f->live->words);
    row[op->id >> 5] &= ~(1u << (op->id & 31));
    g->call[g->ncalls++] = op->id;
}

/* A step, walking backwards: its result interferes with what is live after it, then its operands
 * become live, then its leaves pushed early. A leaf it takes in place was read there, not here. */
static void define(const SsaFunc *f, SsaGraph *g, int b, const SsaStep *s, uint32_t *live)
{
    const SsaOp *op = &f->ops[s->op];
    int c = op->nres ? candidate(g, f, op->id) : -1;
    int j;

    if (is_call(op)) {
        cross(f, g, op, live);
    }
    each_live(f, g, live, g->peak[op->id], b, c, op->id);
    if (c >= 0) {
        deepen(f, g, c, g->peak[op->id], b);
        live[op->id >> 5] &= ~(1u << (op->id & 31));
    }
    for (j = 0; j < s->nuses; j++) {
        if (s->uses[j].src != SSA_SRC_STACK && candidate(g, f, s->uses[j].value) >= 0) {
            add(live, s->uses[j].value);
        }
    }
    for (j = 0; j < s->npre; j++) {
        if (candidate(g, f, s->pre[j].value) >= 0) {
            add(live, s->pre[j].value);
        }
    }
}

static void walk(const SsaFunc *f, const SsaAlloc *a, SsaGraph *g, int b, uint32_t *live,
                 uint32_t *scratch, int *written)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaSched *sc = &a->sched[b];
    int i;
    int j;

    after_branch(f, a, g, b, live, scratch, written);
    for (i = sc->n - 1; i >= -1; i--) {
        if (i == sc->copy - 1) {
            exit_copy(f, a, g, b, live, written);
        }
        if (i >= 0) {
            define(f, g, b, &sc->steps[i], live);
        }
    }
    for (i = 0; i < block->nparams; i++) {
        int c = candidate(g, f, block->params[i]);

        if (c >= 0) {
            each_live(f, g, live, 0, b, c, -1);
            deepen(f, g, c, 0, b);
            for (j = 0; j < i; j++) {
                link(g, c, candidate(g, f, block->params[j]));
            }
        }
    }
}

/* A value that needs a home. */
static int needs_home(const SsaFunc *f, int v)
{
    const SsaOp *op = &f->ops[v];
    const SsaLive *lv = f->live;

    return v != f->undef && lv->start[v] >= 0 && lv->uses[v] > 0 && !lv->temp[v] &&
           !ssa_lower_is_constant(op) && (ssa_lower_is_insn_value(op) || ssa_lower_is_var_param(op));
}

/* The candidates, room for the calls, and room for the pairs: one per parameter and
 * predecessor. */
static int collect(SsaFunc *f, SsaGraph *g)
{
    int pairs = 0;
    int words;
    int calls = 0;
    int v;
    int b;

    g->index = arena_alloc(&f->arena, sizeof *g->index * (size_t)(f->nops + 1));
    g->value = arena_alloc(&f->arena, sizeof *g->value * (size_t)(f->nops + 1));
    g->n = 0;
    for (v = 0; v < f->nops; v++) {
        g->index[v] = needs_home(f, v) ? g->n : -1;
        if (g->index[v] >= 0) {
            g->value[g->n++] = v;
        }
        calls += is_call(&f->ops[v]);
    }
    words = ssa_table_count((uint32_t)calls, (uint32_t)f->live->words, sizeof *g->across);
    if (words < 0 || g->n > SSA_ALLOC_VALUES_MAX) {
        return -1;
    }
    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];
        int count = ssa_table_count((uint32_t)block->nparams, (uint32_t)block->npreds,
                                    2 * sizeof *g->pair);

        if (count < 0 || (uint32_t)count > UINT32_MAX / (2 * sizeof *g->pair) - (uint32_t)pairs) {
            return -1;
        }
        pairs += count;
    }
    g->call = arena_alloc(&f->arena, sizeof *g->call * (size_t)calls);
    g->across = arena_alloc(&f->arena, sizeof *g->across * (size_t)words);
    g->ncalls = 0;
    return pairs;
}

void ssa_interfere(SsaFunc *f, const SsaAlloc *a, SsaGraph *g)
{
    size_t live_bytes = sizeof(uint32_t) * (size_t)f->live->words;
    uint32_t *live = arena_alloc(&f->arena, live_bytes);
    uint32_t *scratch = arena_alloc(&f->arena, live_bytes);
    int pairs = collect(f, g);
    int *written;
    size_t bits;
    int i;

    if (pairs < 0) {
        g->n = -1;
        return;
    }
    g->words = (g->n + 32) / 32;
    bits = sizeof *g->bits * (size_t)g->words * (size_t)(g->n + 1);
    g->bits = arena_alloc(&f->arena, bits);
    memset(g->bits, 0, bits);
    g->pair_cap = pairs;
    g->pair = arena_alloc(&f->arena, sizeof *g->pair * (size_t)pairs * 2);
    g->npairs = 0;
    g->tmax = arena_alloc(&f->arena, sizeof *g->tmax * (size_t)(g->n + 1));
    g->deep = arena_alloc(&f->arena, sizeof *g->deep * (size_t)(g->n + 1));
    written = arena_alloc(&f->arena, sizeof *written * (size_t)(g->n + 1));
    for (i = 0; i < g->n; i++) {
        g->tmax[i] = -1;
        g->deep[i] = f->ops[g->value[i]].block;
    }
    for (i = 0; i < f->nrpo; i++) {
        walk(f, a, g, f->rpo[i], live, scratch, written);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
