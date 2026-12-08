/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/* Dominators by Cooper, Harvey and Kennedy, "A Simple, Fast Dominance Algorithm" (2001): the
 * immediate dominators are refined over reverse post-order until nothing changes. */

static int intersect(const SsaFunc *f, const int *idom, int a, int b)
{
    while (a != b) {
        while (f->rpo_index[a] > f->rpo_index[b]) {
            a = idom[a];
        }
        while (f->rpo_index[b] > f->rpo_index[a]) {
            b = idom[b];
        }
    }
    return a;
}

/* The first predecessor of b whose dominator is already known, or -1. */
static int first_done(const SsaFunc *f, const int *idom, int b)
{
    int i;

    for (i = 0; i < f->blocks[b].npreds; i++) {
        int p = f->blocks[b].preds[i];

        if (idom[p] >= 0) {
            return p;
        }
    }
    return -1;
}

static int refine(SsaFunc *f, int *idom)
{
    int changed = 0;
    int k;

    for (k = 1; k < f->nrpo; k++) {
        int b = f->rpo[k];
        int fresh = first_done(f, idom, b);
        int i;

        for (i = 0; i < f->blocks[b].npreds; i++) {
            int p = f->blocks[b].preds[i];

            if (p != fresh && idom[p] >= 0 && f->rpo_index[p] >= 0) {
                fresh = intersect(f, idom, p, fresh);
            }
        }
        if (idom[b] != fresh) {
            idom[b] = fresh;
            changed = 1;
        }
    }
    return changed;
}

void ssa_dom_compute(SsaFunc *f)
{
    int *idom;
    int b;

    if (f->nrpo == 0) {
        return;
    }
    idom = arena_alloc(&f->arena, sizeof *idom * (size_t)f->nblocks);
    for (b = 0; b < f->nblocks; b++) {
        idom[b] = -1;
    }
    idom[0] = 0;
    while (refine(f, idom)) {
    }
    idom[0] = -1;
    for (b = 0; b < f->nblocks; b++) {
        f->blocks[b].idom = idom[b];
    }
}

int ssa_dominates(const SsaFunc *f, int a, int b)
{
    if (a < 0 || b < 0 || a >= f->nblocks || b >= f->nblocks || f->rpo_index[b] < 0) {
        return 0;
    }
    for (; b >= 0; b = f->blocks[b].idom) {
        if (a == b) {
            return 1;
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
