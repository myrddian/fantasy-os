/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/* Bound the search from any one call block. Long tails keep their existing slot layout. */
#define TAIL_LIMIT 32

static int step_slots(const SsaEmit *e, const SsaStep *step)
{
    int opens = -1;
    int value = -1;
    int used = ssa_open_reaches(e, step, &opens, &value);

    return (used > opens ? used : opens) + 1;
}

static int call_step(const SsaEmit *e, const SsaStep *step)
{
    int code = e->f->ops[step->op].code;

    return step->emit && (code == OP_CALL || code == OP_CALLI);
}

/* Walk the resolved schedule backwards from the depth needed by the successors. Close before
 * argument evaluation if the call itself has temporaries. A write needs its position too. */
static int plan_block(const SsaEmit *e, const SsaSched *sc, int keep)
{
    int pending = 0;
    int changed = 0;
    int i;

    for (i = sc->n - 1; i >= 0; i--) {
        SsaStep *step = &sc->steps[i];
        int need = step_slots(e, step);

        keep = need > keep ? need : keep;
        pending |= call_step(e, step);
        if (pending && e->a->temps[step->op] == 0) {
            step->close = (char)(e->a->nslots - keep);
            changed |= step->close > 0;
            pending = 0;
        }
    }
    return changed;
}

static int terminal(const SsaEmit *e, const SsaSched *sc)
{
    return sc->n > 0 && e->f->ops[sc->steps[sc->n - 1].op].code == OP_RET;
}

static int needs_edge_copy(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    int i;

    for (i = 0; i < block->nparams; i++) {
        if (ssa_lower_is_var_param(&f->ops[block->params[i]])) {
            return 1;
        }
    }
    return 0;
}

/* All paths enter at the root. Check the incoming edges after finding the whole tail so
 * a join may be reached by any of its branches. The same cap bounds predecessor scans. */
static int single_entry(const SsaFunc *f, const int *seen, const int *tail, int n)
{
    int tag = tail[0] + 1;
    int i;

    for (i = 1; i < n; i++) {
        const SsaBlock *block = &f->blocks[tail[i]];
        int j;

        if (block->npreds > TAIL_LIMIT) {
            return 0;
        }
        for (j = 0; j < block->npreds; j++) {
            if (seen[block->preds[j]] != tag) {
                return 0;
            }
        }
    }
    return 1;
}

/* Every edge goes forward and each leaf returns. The opening region and edge copies
 * assume their own depths, so stop at either. Memory parameters have no slots. */
static int find_tail(const SsaEmit *e, int root, int *seen, int *tail)
{
    const SsaFunc *f = e->f;
    int n = 1;
    int i;

    tail[0] = root;
    seen[root] = root + 1;
    for (i = 0; i < n; i++) {
        int b = tail[i];
        const SsaBlock *block = &f->blocks[b];
        int j;

        if (e->a->split[b] || block->nsuccs > TAIL_LIMIT ||
            (block->nops > 0 && f->ops[block->ops[block->nops - 1]].code == OP_JMPI) ||
            (block->nsuccs == 0 && !terminal(e, &e->a->sched[b]))) {
            return 0;
        }
        for (j = 0; j < block->nsuccs; j++) {
            int next = block->succs[j];

            if (next <= b) {
                return 0;
            }
            if (seen[next] == root + 1) {
                continue;
            }
            if (n == TAIL_LIMIT || e->region[next] || e->close_from[next] ||
                needs_edge_copy(f, next)) {
                return 0;
            }
            seen[next] = root + 1;
            tail[n++] = next;
        }
    }
    return single_entry(f, seen, tail, n) ? n : 0;
}

static void plan_tail(SsaEmit *e, int root, int *seen)
{
    const SsaSched *sc = &e->a->sched[root];
    int tail[TAIL_LIMIT];
    int keep = 0;
    int n;
    int i;

    for (i = 0; i < sc->n && !call_step(e, &sc->steps[i]); i++) {
    }
    if (i == sc->n) {
        return;
    }
    n = find_tail(e, root, seen, tail);
    if (n == 0) {
        return;
    }
    for (i = 1; i < n; i++) {
        const SsaSched *part = &e->a->sched[tail[i]];
        int j;

        for (j = 0; j < part->n && keep < e->a->nslots; j++) {
            int need = step_slots(e, &part->steps[j]);

            keep = need > keep ? need : keep;
        }
    }
    if (keep < e->a->nslots && plan_block(e, sc, keep)) {
        for (i = 0; i < n; i++) {
            e->close_from[tail[i]] = root + 1;
        }
    }
}

void ssa_close_plan(SsaEmit *e)
{
    const SsaFunc *f = e->f;
    size_t bytes = sizeof *e->close_from * (size_t)f->nblocks;
    int *seen;
    int b;

    e->close_from = arena_alloc(&e->f->arena, bytes);
    memset(e->close_from, 0, bytes);
    if (e->a->nslots == 0) {
        return;
    }
    seen = arena_alloc(&e->f->arena, bytes);
    memset(seen, 0, bytes);
    for (b = 0; b < f->nblocks; b++) {
        if (f->rpo_index[b] < 0) {
            continue;
        }
        if (f->blocks[b].nsuccs == 0 && terminal(e, &e->a->sched[b])) {
            plan_block(e, &e->a->sched[b], 0);
        } else if (!e->region[b] && !e->close_from[b] && f->blocks[b].nsuccs > 0) {
            plan_tail(e, b, seen);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
