/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_color.h"

#include <string.h>

/*
 * Colouring for step 4's allocation (ssa_color.h), group by group after coalescing
 * (ssa_coalesce.c). A group takes one position that no coloured neighbour of any member holds, so
 * any two values that share a position never interfere (ssa_interfere.c).
 */

int ssa_color_arg(const SsaFunc *f, int v)
{
    return f->ops[v].code == SSA_PARAM && f->ops[v].block == 0 ? (int)f->ops[v].imm : -1;
}

/* Marks in taken the positions of the coloured SLOT neighbours of candidate c. */
static void mark_taken(const SsaAlloc *a, const SsaGraph *g, int c, char *taken)
{
    int k;

    for (k = 0; k < g->n; k++) {
        int v = g->value[k];

        if (a->home[v] == SSA_HOME_SLOT && a->where[v] >= 0 && ssa_interferes(g, c, k)) {
            taken[a->where[v]] = 1;
        }
    }
}

/* 1 when candidate x is c, or with lead >= 0 in the group of lead. */
static int member(const SsaGroups *gr, int x, int c, int lead)
{
    return lead >= 0 ? gr->leader[x] == lead : x == c;
}

/* The lowest position under the budget not taken, a coloured partner's first, for candidate c,
 * or with lead >= 0 for the group of lead; -1 when there is none. */
static int free_position(const SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr, int c, int lead,
                         const char *taken)
{
    int i;

    for (i = 0; i < g->npairs; i++) {
        int x = g->pair[2 * i];
        int y = g->pair[2 * i + 1];
        int other = member(gr, x, c, lead) ? y : member(gr, y, c, lead) ? x : -1;
        int at = other >= 0 && !member(gr, other, c, lead) && a->home[g->value[other]] == SSA_HOME_SLOT ?
                     a->where[g->value[other]] :
                     -1;

        if (at >= 0 && at < a->budget && !taken[at]) {
            return at;
        }
    }
    for (i = 0; i < a->budget; i++) {
        if (!taken[i]) {
            return i;
        }
    }
    return -1;
}

/* Colours the uncoloured SLOT member m alone. */
static void color_alone(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr, int m)
{
    char taken[SSA_SLOTS_MAX];
    int v = g->value[m];

    memset(taken, 0, sizeof taken);
    mark_taken(a, g, m, taken);
    a->where[v] = free_position(a, g, gr, m, -1, taken);
    if (a->where[v] < 0) {
        a->home[v] = (char)ssa_cost_spill_home(f, v);
    }
}

/* Colours the SLOT members of the group of lead: all at one position when one fits, else alone. */
static void color_group(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr, int lead)
{
    char taken[SSA_SLOTS_MAX];
    int fixed = -1;
    int todo = 0;
    int at;
    int m = lead;

    memset(taken, 0, sizeof taken);
    do {
        int v = g->value[m];

        if (a->home[v] == SSA_HOME_SLOT && a->where[v] >= 0) {
            fixed = a->where[v];
        } else if (a->home[v] == SSA_HOME_SLOT) {
            todo++;
            mark_taken(a, g, m, taken);
        }
        m = gr->next[m];
    } while (m != lead);
    if (todo == 0) {
        return;
    }
    at = fixed >= 0 ? fixed : free_position(a, g, gr, lead, lead, taken);
    do {
        int v = g->value[m];

        if (a->home[v] == SSA_HOME_SLOT && a->where[v] < 0) {
            if (at >= 0 && !taken[at]) {
                a->where[v] = at;
            } else {
                color_alone(f, a, g, gr, m);
            }
        }
        m = gr->next[m];
    } while (m != lead);
}

int ssa_color_slots(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr)
{
    int top = f->arg_words;
    int i;

    for (i = 0; i < g->n; i++) {
        int v = g->value[i];

        a->where[v] = a->home[v] == SSA_HOME_SLOT ? ssa_color_arg(f, v) : -1;
    }
    for (i = 0; i < gr->n; i++) {
        if (gr->arg[gr->order[i]]) {
            color_group(f, a, g, gr, gr->order[i]);
        }
    }
    for (i = 0; i < gr->n; i++) {
        color_group(f, a, g, gr, gr->order[i]);
    }
    for (i = 0; i < g->n; i++) {
        int v = g->value[i];

        if (a->home[v] == SSA_HOME_SLOT && a->where[v] + 1 > top) {
            top = a->where[v] + 1;
        }
    }
    return top;
}

void ssa_color_frames(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr)
{
    char *taken = arena_alloc(&f->arena, (size_t)g->n + 1);
    int i;
    int k;

    for (i = 0; i < gr->n; i++) {
        int lead = gr->order[i];
        int word = -1;
        int m = lead;

        do {
            int v = g->value[m];
            int w = 0;

            if (a->home[v] == SSA_HOME_FRAME) {
                memset(taken, 0, (size_t)g->n + 1);
                for (k = 0; k < g->n; k++) {
                    int u = g->value[k];

                    if (a->home[u] == SSA_HOME_FRAME && a->where[u] >= 0 && ssa_interferes(g, m, k)) {
                        taken[a->where[u]] = 1;
                    }
                }
                while (taken[w]) {
                    w++;
                }
                a->where[v] = word >= 0 && !taken[word] ? word : w;
                word = word >= 0 ? word : w;
                a->nframe = a->where[v] + 1 > a->nframe ? a->where[v] + 1 : a->nframe;
            }
            m = gr->next[m];
        } while (m != lead);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
