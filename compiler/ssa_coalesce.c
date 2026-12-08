/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_color.h"

#include <string.h>

/*
 * Coalescing for step 4's colouring (ssa_color.h). Coloured one at a time, heaviest first, a heavy
 * loop value could take a dead argument's position before the loop parameter that should inherit
 * it, and the entry then needed a copy. So the partners that never interfere are joined first,
 * the copies of the heaviest blocks first, and each group is coloured as one. Two candidates of
 * one group share a position only because no member interferes with any other (ssa_interfere.c),
 * the same rule as for any two values, so the exit copies and the split copies stay sound.
 */

typedef struct Copy {
    int p;      /* the parameter's candidate */
    int v;      /* the candidate passed to it */
    uint32_t w; /* the weight of the predecessor, where the copy runs */
} Copy;

static int root(int *leader, int c)
{
    while (leader[c] != c) {
        leader[c] = leader[leader[c]];
        c = leader[c];
    }
    return c;
}

/* Appends the copy p <- v of weight w to list[0, n), keeping it heaviest first, in order. */
static int insert(Copy *list, int n, int p, int v, uint32_t w)
{
    int j;

    for (j = n; j > 0 && list[j - 1].w < w; j--) {
        list[j] = list[j - 1];
    }
    list[j].p = p;
    list[j].v = v;
    list[j].w = w;
    return n + 1;
}

/* The copies between candidates, one per reachable predecessor and parameter, heaviest first. */
static int copies(SsaFunc *f, const SsaGraph *g, Copy **out)
{
    Copy *list;
    int n = 0;
    int k;
    int i;
    int j;

    if (ssa_table_count(1, (uint32_t)g->pair_cap, sizeof *list) < 0) {
        *out = NULL;
        return 0;
    }
    list = arena_alloc(&f->arena, sizeof *list * (size_t)g->pair_cap);
    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (j = 0; j < block->nparams; j++) {
            int p = block->params[j];

            for (i = 0; i < block->npreds && g->index[p] >= 0; i++) {
                int b = block->preds[i];
                int v = f->rpo_index[b] >= 0 ? ssa_lower_passed(f, b, f->rpo[k], p) : -1;

                if (v >= 0 && v < f->nops && g->index[v] >= 0) {
                    n = insert(list, n, g->index[p], g->index[v], ssa_block_weight(f, b));
                }
            }
        }
    }
    *out = list;
    return n;
}

/* 1 when a member of the group of a interferes with a member of the group of b. */
static int clash(const SsaGraph *g, const SsaGroups *gr, int a, int b)
{
    int x = a;
    int y;

    do {
        y = b;
        do {
            if (ssa_interferes(g, x, y)) {
                return 1;
            }
            y = gr->next[y];
        } while (y != b);
        x = gr->next[x];
    } while (x != a);
    return 0;
}

/* 1 when the group of c has an argument. */
static int has_arg(const SsaFunc *f, const SsaGraph *g, const SsaGroups *gr, int c)
{
    int m = c;

    do {
        if (ssa_color_arg(f, g->value[m]) >= 0) {
            return 1;
        }
        m = gr->next[m];
    } while (m != c);
    return 0;
}

/* The leaders, by the weighted uses of their groups, heaviest first. */
static void order_groups(SsaFunc *f, const SsaGraph *g, SsaGroups *gr)
{
    uint32_t *w = arena_alloc(&f->arena, sizeof *w * (size_t)(g->n + 1));
    int c;
    int j;

    memset(w, 0, sizeof *w * (size_t)(g->n + 1));
    for (c = 0; c < g->n; c++) {
        uint32_t add = f->live->weight[g->value[c]];
        int l = root(gr->leader, c);

        gr->leader[c] = l;
        w[l] = w[l] > 0x40000000u - add ? 0x40000000u : w[l] + add;
    }
    gr->n = 0;
    for (c = 0; c < g->n; c++) {
        if (gr->leader[c] != c) {
            continue;
        }
        for (j = gr->n; j > 0 && w[gr->order[j - 1]] < w[c]; j--) {
            gr->order[j] = gr->order[j - 1];
        }
        gr->order[j] = c;
        gr->n++;
    }
}

void ssa_coalesce(SsaFunc *f, const SsaGraph *g, SsaGroups *gr)
{
    size_t n = (size_t)g->n + 1;
    Copy *list;
    int count;
    int c;
    int i;

    gr->leader = arena_alloc(&f->arena, sizeof *gr->leader * n);
    gr->next = arena_alloc(&f->arena, sizeof *gr->next * n);
    gr->order = arena_alloc(&f->arena, sizeof *gr->order * n);
    gr->arg = arena_alloc(&f->arena, n);
    for (c = 0; c < g->n; c++) {
        gr->leader[c] = c;
        gr->next[c] = c;
    }
    count = copies(f, g, &list);
    for (i = 0; i < count; i++) {
        int a = root(gr->leader, list[i].p);
        int b = root(gr->leader, list[i].v);
        int t;

        if (a == b || (has_arg(f, g, gr, a) && has_arg(f, g, gr, b)) || clash(g, gr, a, b)) {
            continue;
        }
        gr->leader[b] = a;
        t = gr->next[a];
        gr->next[a] = gr->next[b];
        gr->next[b] = t;
    }
    order_groups(f, g, gr);
    for (c = 0; c < g->n; c++) {
        gr->arg[c] = (char)(gr->leader[c] == c && has_arg(f, g, gr, c));
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
