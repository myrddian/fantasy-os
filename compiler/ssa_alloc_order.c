/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/*
 * The order of the slot positions above the arguments. The colouring (ssa_color.c) numbers them
 * heaviest first, but which value takes which position changes no interference, so any order of
 * them is as correct. The entry opens positions bottom-up as their first values are made
 * (ssa_open.c), so positions are renumbered in the order their first values are made: the
 * operations of the blocks in reverse post-order, a block's parameters before its operations.
 * Then each value made at entry, and each loop-carried value set before its loop, can open its
 * own position. The renumbering is kept only when every access stays within the near reach.
 */

/* The rank of the place where v is made: its block's place in reverse post-order, then its
 * place in the block, a parameter before every operation. */
static int rank_of(const SsaFunc *f, int v)
{
    const SsaBlock *block;
    int i;

    if (f->ops[v].block < 0 || f->rpo_index[f->ops[v].block] < 0) {
        return 0x7fffffff;
    }
    block = &f->blocks[f->ops[v].block];
    for (i = 0; i < block->nops && block->ops[i] != v; i++) {
    }
    return f->rpo_index[f->ops[v].block] * (SSA_ALLOC_VALUES_MAX + 1) + (i < block->nops ? i + 1 : 0);
}

/* 1 when every slot candidate's deepest access stays near with the positions renumbered by map. */
static int near_enough(const SsaAlloc *a, const SsaGraph *g, const int *map)
{
    int c;

    for (c = 0; c < g->n; c++) {
        int v = g->value[c];

        if (a->home[v] == SSA_HOME_SLOT && a->nslots - 1 - map[a->where[v]] + g->reach[v] > STACK_LOCALS_NEAR) {
            return 0;
        }
    }
    return 1;
}

void ssa_alloc_order(SsaFunc *f, SsaAlloc *a, const SsaGraph *g)
{
    int first[SSA_SLOTS_MAX];
    int map[SSA_SLOTS_MAX];
    int p;
    int q;
    int c;

    for (p = 0; p < a->nslots; p++) {
        first[p] = 0x7fffffff;
        map[p] = p;
    }
    for (c = 0; c < g->n; c++) {
        int v = g->value[c];
        int r;

        if (a->home[v] != SSA_HOME_SLOT || a->where[v] < f->arg_words) {
            continue;
        }
        r = rank_of(f, v);
        first[a->where[v]] = r < first[a->where[v]] ? r : first[a->where[v]];
    }
    for (p = f->arg_words; p < a->nslots; p++) {
        int below = 0;

        for (q = f->arg_words; q < a->nslots; q++) {
            below += first[q] < first[p] || (first[q] == first[p] && q < p);
        }
        map[p] = f->arg_words + below;
    }
    if (!near_enough(a, g, map)) {
        return;
    }
    for (c = 0; c < g->n; c++) {
        int v = g->value[c];

        if (a->home[v] == SSA_HOME_SLOT) {
            a->where[v] = map[a->where[v]];
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
