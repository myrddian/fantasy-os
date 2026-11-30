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
 * interrupt handlers, callees and task switches. A call adds the callee's own words on top: its
 * Symbol.stack_need when step 4 has lowered it already, else VALUE_CALLEE_DEPTH. Where that passes
 * the buffer, each word the caller holds there costs a spill and a fill, so a value live across
 * the call is charged for it, and the cost model weighs that against the frame's LDL and STL.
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

/* The words a call adds, its arguments included. */
static int callee_need(const SsaFunc *f, const SsaOp *op)
{
    const Image *im = f->im;

    if (op->code == OP_CALL && op->kind == OPND_REF && op->ref >= 0 && op->ref < im->sym_count &&
        im->syms[op->ref].stack_need > 0) {
        return im->syms[op->ref].stack_need;
    }
    return VALUE_CALLEE_DEPTH;
}

/* The function's words on the stack at the deepest point of call k, with nslots positions: its
 * positions and the temporaries under the call's arguments, as its step has them, then the
 * callee's words. */
static int call_depth(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int k, int nslots)
{
    const SsaOp *op = &f->ops[g->call[k]];

    return nslots + a->temps[op->id] - ssa_sched_stacked(ssa_sched_find(f, a, op->id)) +
           callee_need(f, op);
}

void ssa_alloc_call_charges(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int nslots,
                            int32_t *charge)
{
    int words = f->live->words;
    int k;
    int c;

    memset(charge, 0, sizeof *charge * (size_t)(g->n + 1));
    for (k = 0; k < g->ncalls; k++) {
        int depth = call_depth(f, a, g, k, nslots);
        int32_t spill = guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 0) -
                        guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth - 1, 0);
        const uint32_t *across = g->across + (size_t)k * (size_t)words;
        uint32_t weight = ssa_block_weight(f, f->ops[g->call[k]].block);

        if (spill <= 0) {
            continue;
        }
        for (c = 0; c < g->n; c++) {
            int v = g->value[c];

            if ((across[v >> 5] >> (v & 31)) & 1u) {
                charge[c] = guide_add(charge[c], spill * (int32_t)weight);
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
