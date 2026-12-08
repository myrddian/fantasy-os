/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"
#include "value_guides.h"

#include <string.h>

/*
 * The on-chip data stack as a register file (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md, step 4; owner's direction of 2026-12-01). Its 64 entries hold, bottom-up, the words
 * the function's callers left, its own positions and its temporaries. Whatever passes the 64 is
 * spilled to RAM and filled back, a hidden RAM transaction each way (SPILL_CLOCKS for the pair),
 * so a function takes as many positions as fit above VALUE_SSA_ENTRY_DEPTH callers' words and its
 * own peak of temporaries, and never more than the soft cap SSA_REG_CAP, which leaves headroom for
 * interrupt handlers, callees and task switches.
 *
 * A call adds the callee's own words on top: its Symbol.stack_need when step 4 has lowered it
 * already, else VALUE_CALLEE_DEPTH. The buffer is a window that slides with the stack
 * (spec/microarchitecture/processor-v1.md): a push spills its bottom entry only when it is full,
 * and an entry comes back only when a pop needs it. A word held across a call is charged a spill
 * and a fill at the call's weight when the call is known to pass the 64 entries: its words and
 * the function's alone, or with the callers' VALUE_SSA_ENTRY_DEPTH words under a callee whose need
 * is recorded, or a call of the function to itself, whose depth has no bound. A callee whose need
 * is not known is charged only SSA_CALL_SPILL_EIGHTHS eighths of that where its assumed words would
 * pass, since the window it may slide often stays slid for the later calls of a loop. The cost
 * model weighs the charge against the frame's LDL and STL.
 */

/* The most temporaries on the stack at any point of the function: an operation's peak, or an exit
 * copy's, which moves one word at a time over the temporaries there. */
static int peak_temps(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g)
{
    int peak = 0;
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        if (block->nsuccs > 0 && a->exit_temps[f->rpo[k]] + 1 > peak) {
            peak = a->exit_temps[f->rpo[k]] + 1;
        }
        for (i = 0; i < block->nops; i++) {
            if (g->peak[block->ops[i]] > peak) {
                peak = g->peak[block->ops[i]];
            }
        }
    }
    return peak;
}

int ssa_alloc_budget(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g)
{
    int budget = VALUE_STACK_ENTRIES - VALUE_SSA_ENTRY_DEPTH - peak_temps(f, a, g);

    if (budget > SSA_REG_CAP) {
        budget = SSA_REG_CAP;
    }
    if (budget > SSA_SLOTS_MAX) {
        budget = SSA_SLOTS_MAX;
    }
    return budget < f->arg_words ? f->arg_words : budget;
}

/* 1 when step 4 has lowered the callee of op already, so that its Symbol.stack_need is known. */
static int callee_known(const SsaFunc *f, const SsaOp *op)
{
    const Image *im = f->im;

    return op->code == OP_CALL && op->kind == OPND_REF && op->ref >= 0 && op->ref < im->sym_count &&
           im->syms[op->ref].stack_need > 0;
}

/* 1 when op calls the function itself. */
static int calls_self(const SsaFunc *f, const SsaOp *op)
{
    return op->code == OP_CALL && op->kind == OPND_REF && f->self >= 0 && op->ref == f->self;
}

/* The words a call adds, its arguments included. */
static int callee_need(const SsaFunc *f, const SsaOp *op)
{
    return callee_known(f, op) ? f->im->syms[op->ref].stack_need : VALUE_CALLEE_DEPTH;
}

/* The function's words on the stack at the deepest point of call k, with nslots positions: its
 * positions and the temporaries under the call's arguments, as its step has them with the leaves
 * pushed early there, then the callee's words. */
static int call_depth(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int k, int nslots)
{
    const SsaOp *op = &f->ops[g->call[k]];
    const SsaStep *s = ssa_sched_find(f, a, op->id);

    return nslots + (s != NULL ? ssa_sched_under(a, s) : a->temps[op->id]) + callee_need(f, op);
}

/* The spill charge, in weighted clocks, of one word held across call k with nslots positions: in
 * full when the call's words and the function's pass the buffer, when they pass it above the
 * callers' expected words under a callee whose need is known, or when the function calls itself;
 * SSA_CALL_SPILL_EIGHTHS eighths of it when an unknown callee's assumed words pass it there. */
static int32_t call_charge(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int k,
                           int nslots)
{
    const SsaOp *op = &f->ops[g->call[k]];
    int depth = call_depth(f, a, g, k, nslots);
    int32_t weight = (int32_t)ssa_block_weight(f, op->block);
    int32_t full = guide_depth_charge(0, VALUE_STACK_ENTRIES, 1) * weight;
    int own = guide_depth_charge(0, depth, 0) > 0;
    int slides = guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 0) > 0;

    if (own || calls_self(f, op) || (slides && callee_known(f, op))) {
        return full;
    }
    return slides ? full * SSA_CALL_SPILL_EIGHTHS / 8 : 0;
}

void ssa_alloc_call_charges(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int nslots,
                            int32_t *charge)
{
    int words = f->live->words;
    int k;
    int c;

    memset(charge, 0, sizeof *charge * (size_t)(g->n + 1));
    for (k = 0; k < g->ncalls; k++) {
        int32_t spill = call_charge(f, a, g, k, nslots);
        const uint32_t *across = g->across + (size_t)k * (size_t)words;

        if (spill <= 0) {
            continue;
        }
        for (c = 0; c < g->n; c++) {
            int v = g->value[c];

            if ((across[v >> 5] >> (v & 31)) & 1u) {
                charge[c] = guide_add(charge[c], spill);
            }
        }
    }
}

int ssa_alloc_need(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g)
{
    int need = a->nslots + peak_temps(f, a, g);
    int k;

    for (k = 0; k < g->ncalls; k++) {
        int depth = call_depth(f, a, g, k, a->nslots);

        need = depth > need ? depth : need;
    }
    return need;
}

int ssa_alloc_frame_ops(const SsaFunc *f)
{
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nops; i++) {
            int code = f->ops[block->ops[i]].code;

            if (code == OP_LDL || code == OP_STL || code == OP_LEAL) {
                return 1;
            }
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
