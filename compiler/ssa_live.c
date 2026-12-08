/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/*
 * Liveness of a lifted function (ssa.h, SsaLive) for step 4 of docs/superpowers/specs/
 * 2026-11-30-compiler-ssa-design.md: the classic backward data flow over the reachable blocks,
 * iterated in post-order to a fixed point. In SSA form a block's definitions dominate their uses,
 * so a block's live-in set is its live-out set less what it defines, plus what it uses, and its
 * live-out set is its successors' live-in sets plus the values it passes to their parameters.
 * Each value's uses, weighted by ssa_block_weight, and whether it is expression-shaped come from
 * the same walk, for the cost model (ssa_cost.c).
 */

/* Beyond this a value's weighted uses are counted as this many. */
#define WEIGHT_CAP (1u << 24)

static int has(const uint32_t *set, int v)
{
    return (set[v >> 5] >> (v & 31)) & 1u;
}

static void add(uint32_t *set, int v)
{
    set[v >> 5] |= 1u << (v & 31);
}

static void take(uint32_t *set, int v)
{
    set[v >> 5] &= ~(1u << (v & 31));
}

/* A word the allocator places: an operation's result or a stack or variable parameter. */
static int is_value(const SsaFunc *f, int v)
{
    return v >= 0 && v != f->undef && v < f->nops &&
           (ssa_lower_is_insn_value(&f->ops[v]) || ssa_lower_is_var_param(&f->ops[v]));
}

static void alloc_live(SsaFunc *f, int words, int sets)
{
    SsaLive *lv = arena_alloc(&f->arena, sizeof *lv);
    size_t n = (size_t)f->nops + 1;
    int i;

    lv->words = words;
    lv->in = arena_alloc(&f->arena, sizeof *lv->in * sets);
    lv->out = arena_alloc(&f->arena, sizeof *lv->out * sets);
    memset(lv->in, 0, sizeof *lv->in * sets);
    memset(lv->out, 0, sizeof *lv->out * sets);
    lv->pos = arena_alloc(&f->arena, sizeof *lv->pos * (size_t)(f->nblocks + 1));
    lv->start = arena_alloc(&f->arena, sizeof *lv->start * n);
    lv->end = arena_alloc(&f->arena, sizeof *lv->end * n);
    lv->uses = arena_alloc(&f->arena, sizeof *lv->uses * n);
    lv->weight = arena_alloc(&f->arena, sizeof *lv->weight * n);
    lv->temp = arena_alloc(&f->arena, n);
    lv->rev = arena_alloc(&f->arena, n);
    memset(lv->rev, 0, n);
    for (i = 0; i < f->nops; i++) {
        lv->start[i] = -1;
        lv->end[i] = -1;
        lv->uses[i] = 0;
        lv->weight[i] = 0;
        lv->temp[i] = 0;
    }
    f->live = lv;
}

/* Numbers the positions in layout order and starts each value's range at its definition. */
static void define(SsaFunc *f, SsaLive *lv)
{
    int at = 0;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        lv->pos[b] = at;
        if (f->rpo_index[b] >= 0) {
            for (i = 0; i < block->nparams; i++) {
                if (is_value(f, block->params[i])) {
                    lv->start[block->params[i]] = lv->end[block->params[i]] = at;
                }
            }
            for (i = 0; i < block->nops; i++) {
                if (is_value(f, block->ops[i])) {
                    lv->start[block->ops[i]] = lv->end[block->ops[i]] = at + 1 + i;
                }
            }
        }
        at += block->nops + 2;
    }
    lv->pos[f->nblocks] = at;
}

/* Counts a use of v at position at of block b; cross marks one outside v's block or on an edge. */
static void use(SsaFunc *f, char *cross, int v, int b, int at, int edge)
{
    SsaLive *lv = f->live;
    uint32_t w = ssa_block_weight(f, b);

    if (!is_value(f, v)) {
        return;
    }
    lv->uses[v]++;
    lv->weight[v] = lv->weight[v] > WEIGHT_CAP - w ? WEIGHT_CAP : lv->weight[v] + w;
    lv->end[v] = at > lv->end[v] ? at : lv->end[v];
    if (edge || f->ops[v].block != b) {
        cross[v] = 1;
    }
}

/* Counts every use, by operations and by successors' parameters, and settles which values stay
 * plain stack temporaries, as step 2's lowering does. */
static void count_uses(SsaFunc *f, char *cross, int *stack)
{
    SsaLive *lv = f->live;
    SsaTree tree;
    int k;
    int i;
    int j;

    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const SsaBlock *block = &f->blocks[b];

        for (i = 0; i < block->nops; i++) {
            const SsaOp *op = &f->ops[block->ops[i]];

            for (j = 0; j < op->nargs; j++) {
                use(f, cross, op->args[j], b, lv->pos[b] + 1 + i, 0);
            }
        }
        for (i = 0; i < block->nsuccs; i++) {
            const SsaBlock *succ = &f->blocks[block->succs[i]];

            for (j = 0; j < succ->nparams; j++) {
                if (ssa_lower_is_var_param(&f->ops[succ->params[j]])) {
                    use(f, cross, ssa_lower_passed(f, b, block->succs[i], succ->params[j]), b,
                        lv->pos[b] + block->nops + 1, 1);
                }
            }
        }
    }
    for (i = 0; i < f->nops; i++) {
        lv->temp[i] = (char)(ssa_lower_is_insn_value(&f->ops[i]) &&
                             !ssa_lower_is_constant(&f->ops[i]) && lv->uses[i] == 1 && !cross[i]);
    }
    tree.start = stack + f->nops + 1;
    tree.at = tree.start + f->nops + 1;
    tree.rev = lv->rev;
    for (k = 0; k < f->nrpo; k++) {
        ssa_lower_settle_temps(f, lv->temp, stack, f->rpo[k], &tree);
    }
}

/* Recomputes block b's sets, with live as scratch. Returns 1 when its live-in set changed. */
static int flow(SsaFunc *f, int b, uint32_t *live)
{
    SsaLive *lv = f->live;
    const SsaBlock *block = &f->blocks[b];
    uint32_t *out = lv->out + (size_t)b * (size_t)lv->words;
    uint32_t *in = lv->in + (size_t)b * (size_t)lv->words;
    int i;
    int j;

    for (i = 0; i < block->nsuccs; i++) {
        int s = block->succs[i];
        const uint32_t *sin = lv->in + (size_t)s * (size_t)lv->words;

        for (j = 0; j < lv->words; j++) {
            out[j] |= sin[j];
        }
        for (j = 0; j < f->blocks[s].nparams; j++) {
            int p = f->blocks[s].params[j];
            int v = ssa_lower_is_var_param(&f->ops[p]) ? ssa_lower_passed(f, b, s, p) : -1;

            if (is_value(f, v)) {
                add(out, v);
            }
        }
    }
    memcpy(live, out, sizeof *live * (size_t)lv->words);
    for (i = block->nops - 1; i >= 0; i--) {
        const SsaOp *op = &f->ops[block->ops[i]];

        take(live, op->id);
        for (j = 0; j < op->nargs; j++) {
            if (is_value(f, op->args[j])) {
                add(live, op->args[j]);
            }
        }
    }
    for (i = 0; i < block->nparams; i++) {
        take(live, block->params[i]);
    }
    if (memcmp(live, in, sizeof *live * (size_t)lv->words) == 0) {
        return 0;
    }
    memcpy(in, live, sizeof *live * (size_t)lv->words);
    return 1;
}

/* Widens each value's range over the blocks it is live into or out of. */
static void widen(SsaFunc *f)
{
    SsaLive *lv = f->live;
    int k;
    int v;

    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const uint32_t *in = lv->in + (size_t)b * (size_t)lv->words;
        const uint32_t *out = lv->out + (size_t)b * (size_t)lv->words;
        int exit = lv->pos[b] + f->blocks[b].nops + 1;

        for (v = 0; v < f->nops; v++) {
            if (has(in, v)) {
                lv->start[v] = lv->pos[b] < lv->start[v] ? lv->pos[b] : lv->start[v];
                lv->end[v] = lv->pos[b] > lv->end[v] ? lv->pos[b] : lv->end[v];
            }
            if (has(out, v)) {
                lv->end[v] = exit > lv->end[v] ? exit : lv->end[v];
            }
        }
    }
}

/* A block parameter's home is written in each predecessor, by the parallel copy at its exit (ssa.h,
 * SsaLive), so its range also covers each predecessor from its last operation through its exit:
 * it then overlaps every value that predecessor still uses there or passes on, whatever the
 * layout order of the blocks. The hull is conservative; step 4's allocation shares homes by the
 * interference of ssa_interfere.c, which also places the copies split off after a JZ. */
static void cover_copies(SsaFunc *f)
{
    SsaLive *lv = f->live;
    int k;
    int i;
    int j;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nparams; i++) {
            int p = block->params[i];

            for (j = 0; j < block->npreds && is_value(f, p); j++) {
                int b = block->preds[j];
                int last = lv->pos[b] + f->blocks[b].nops;

                if (f->rpo_index[b] >= 0) {
                    lv->start[p] = last < lv->start[p] ? last : lv->start[p];
                    lv->end[p] = last + 1 > lv->end[p] ? last + 1 : lv->end[p];
                }
            }
        }
    }
}

int ssa_live_compute(SsaFunc *f)
{
    size_t n = (size_t)f->nops + 1;
    int words = f->nops / 32 + 1;
    int sets = ssa_table_count((uint32_t)f->nblocks, (uint32_t)words, sizeof(uint32_t));
    int stack_count = ssa_table_count((uint32_t)n, 3, sizeof(int));
    char *cross;
    int *stack;
    uint32_t *live;
    int changed = 1;
    int k;

    if (sets < 0 || stack_count < 0) {
        return 0;
    }
    cross = arena_alloc(&f->arena, n);
    stack = arena_alloc(&f->arena, sizeof *stack * (size_t)stack_count);
    alloc_live(f, words, sets);
    live = arena_alloc(&f->arena, sizeof *live * (size_t)f->live->words);
    memset(cross, 0, n);
    define(f, f->live);
    count_uses(f, cross, stack);
    while (changed) {
        changed = 0;
        for (k = f->nrpo - 1; k >= 0; k--) {
            changed |= flow(f, f->rpo[k], live);
        }
    }
    widen(f);
    cover_copies(f);
    return 1;
}

int ssa_live_in(const SsaFunc *f, int b, int v)
{
    return v >= 0 && v < f->nops && has(f->live->in + (size_t)b * (size_t)f->live->words, v);
}

int ssa_live_out(const SsaFunc *f, int b, int v)
{
    return v >= 0 && v < f->nops && has(f->live->out + (size_t)b * (size_t)f->live->words, v);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
