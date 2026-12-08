/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_color.h"
#include "stack_locals.h"

#include <string.h>

/*
 * Step 4's stack allocation (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, "Step 4:
 * stack allocation"). A dry run of the lowering's schedule (ssa_sched.c) counts the temporaries on the stack at each
 * operation and at each block's exit copy, so the depth of every PICK, PUT and XCH of a value is
 * known but for its slot's position. ssa_cost_choose then gives each value that needs a home a
 * slot or the frame, and the slots are coloured (ssa_color.c): values that interfere
 * (ssa_interfere.c) take different positions, a parameter and the values passed to it are
 * coalesced first where they never interfere and then take the same position, so the copy goes,
 * and the arguments keep the positions the caller pushed them to. A value that finds no position
 * under the register budget (ssa_alloc_calls.c) goes to the frame. Then each slot is checked again
 * at its real position and the real number of slots; one the cost model now sends to the frame
 * stays there, and the colouring is done again until none moves. FRAME values share frame words
 * the same way.
 */

int ssa_alloc_copy_at(const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];
    int code;

    if (block->nops == 0) {
        return 0;
    }
    code = f->ops[block->ops[block->nops - 1]].code;
    return code == OP_JMP || code == OP_JZ || code == OP_JMPI ? block->nops - 1 : block->nops;
}

int ssa_alloc_emitted(const SsaOp *op)
{
    return op->code != OP_ENTER && op->code != OP_LEAVE && !ssa_lower_is_constant(op);
}

static void note(SsaGraph *g, const SsaFunc *f, int v, int t)
{
    if (v >= 0 && v < f->nops && t > g->reach[v]) {
        g->reach[v] = t;
    }
}

/* Notes the reach of block b's copy into successor s, made under t temporaries. */
static void note_copy(SsaGraph *g, const SsaFunc *f, int b, int s, int t)
{
    const SsaBlock *succ = &f->blocks[s];
    int j;

    for (j = 0; j < succ->nparams; j++) {
        int p = succ->params[j];

        if (ssa_lower_is_var_param(&f->ops[p])) {
            note(g, f, p, t + 1);
            note(g, f, ssa_lower_passed(f, b, s, p), t + 1);
        }
    }
}

/* The dry run of block b's schedule: the temporaries before each step (and its leaves pushed early)
 * and at the exit copy, each step's peak and the reach of each access. A split copy runs with none
 * but its own. */
static void simulate(SsaFunc *f, SsaAlloc *a, SsaGraph *g, int b)
{
    const SsaBlock *block = &f->blocks[b];
    const SsaSched *sc = &a->sched[b];
    int t = 0;
    int i;
    int j;

    for (i = 0; i <= sc->n; i++) {
        const SsaStep *s;
        int nres;
        int peak;

        if (i == sc->copy) {
            a->exit_temps[b] = t;
            for (j = 0; j < block->nsuccs; j++) {
                int succ = block->succs[j];

                note_copy(g, f, b, succ, ssa_edges_is_split(f, a, b, succ) ? 0 : t);
            }
        }
        if (i == sc->n) {
            break;
        }
        s = &sc->steps[i];
        a->temps[s->op] = t;
        for (j = 0; j < s->npre; j++) {
            note(g, f, s->pre[j].value, t++);
        }
        g->peak[s->op] = t;
        if (!s->emit) {
            continue;
        }
        for (j = 0; j < s->nuses; j++) {
            if (s->uses[j].src != SSA_SRC_STACK) {
                note(g, f, s->uses[j].value, t++);
            }
        }
        peak = t;
        nres = f->ops[s->op].nres;
        t += nres - s->nuses;
        if (s->result != SSA_RES_NONE && s->result != SSA_RES_STACK) {
            note(g, f, s->op, t--);
        }
        g->peak[s->op] = peak > t ? peak : t;
    }
}

static void *zeroed(SsaFunc *f, size_t size)
{
    void *p = arena_alloc(&f->arena, size);

    memset(p, 0, size);
    return p;
}

static SsaAlloc *setup(SsaFunc *f, SsaGraph *g)
{
    SsaAlloc *a = zeroed(f, sizeof *a);
    size_t n = (size_t)f->nops + 1;
    int i;

    a->home = zeroed(f, n);
    a->where = arena_alloc(&f->arena, sizeof *a->where * n);
    a->temps = zeroed(f, sizeof *a->temps * n);
    a->exit_temps = zeroed(f, sizeof *a->exit_temps * (size_t)(f->nblocks + 1));
    a->split = zeroed(f, (size_t)f->nblocks + 1);
    memset(g, 0, sizeof *g);
    g->reach = zeroed(f, sizeof *g->reach * n);
    g->peak = zeroed(f, sizeof *g->peak * n);
    for (i = 0; i < f->nops; i++) {
        a->where[i] = -1;
        a->home[i] = (char)(ssa_lower_is_constant(&f->ops[i]) ? SSA_HOME_REMAKE : SSA_HOME_TEMP);
    }
    return a;
}

/* The home of candidate c with nslots slots, at its position, or at the deepest one when it has
 * none yet, with its call charge and the frame's fixed cost. */
static int home_of(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int c, int nslots,
                   const int32_t *charge, int32_t fixed)
{
    int v = g->value[c];
    int at = a->home[v] == SSA_HOME_SLOT && a->where[v] >= 0 ? a->where[v] : 0;
    int below = nslots > 0 ? nslots - 1 : 0;
    int tmax = g->tmax[c] > 0 ? g->tmax[c] : 0;

    return ssa_cost_choose(f, v, nslots - 1 - at + g->reach[v], below + tmax, g->deep[c], charge[c],
                           fixed);
}

/* What a frame would add to the function: nothing once a candidate is in the frame (or demoted
 * to it, when demoted is not NULL), else ssa_cost_frame_fixed. */
static int32_t frame_fixed(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g,
                           const char *demoted)
{
    int i;

    for (i = 0; i < g->n; i++) {
        if (demoted != NULL ? demoted[i] : a->home[g->value[i]] == SSA_HOME_FRAME) {
            return 0;
        }
    }
    return ssa_cost_frame_fixed(f);
}

/* Chooses the homes: each candidate's by the cost model, the slots colored under the budget, the
 * heaviest first, and every slot checked again at its position and the number of positions, with
 * the call charges they give. A demoted candidate stays in the frame, so the rounds end. */
static void choose(SsaFunc *f, SsaAlloc *a, const SsaGraph *g)
{
    char *demoted = zeroed(f, (size_t)g->n + 1);
    int32_t *charge = arena_alloc(&f->arena, sizeof *charge * (size_t)(g->n + 1));
    SsaGroups gr;
    int nslots = f->arg_words;
    int moved = 1;
    int i;

    a->budget = ssa_alloc_budget(f, a, g);
    ssa_coalesce(f, g, &gr);
    while (moved) {
        int32_t fixed = frame_fixed(f, a, g, demoted);

        moved = 0;
        ssa_alloc_call_charges(f, a, g, nslots, charge);
        for (i = 0; i < g->n; i++) {
            int v = g->value[i];

            a->where[v] = -1;
            a->home[v] = (char)(demoted[i] ? ssa_cost_spill_home(f, v)
                                           : home_of(f, a, g, i, nslots, charge, fixed));
        }
        nslots = ssa_color_slots(f, a, g, &gr);
        ssa_alloc_call_charges(f, a, g, nslots, charge);
        fixed = frame_fixed(f, a, g, NULL);
        for (i = 0; i < g->n; i++) {
            if (a->home[g->value[i]] == SSA_HOME_SLOT &&
                home_of(f, a, g, i, nslots, charge, fixed) != SSA_HOME_SLOT) {
                demoted[i] = 1;
                moved = 1;
            }
        }
    }
    a->nslots = nslots;
    ssa_color_frames(f, a, g, &gr);
}

int ssa_alloc(SsaFunc *f)
{
    SsaGraph g;
    SsaAlloc *a;
    int k;

    f->alloc = NULL;
    if (f->arg_words > SSA_SLOTS_MAX) {
        return -1;
    }
    a = setup(f, &g);
    ssa_sched_build(f, a);
    for (k = 0; k < f->nrpo; k++) {
        if (!ssa_edges_split(f, a, f->rpo[k])) {
            return -1;
        }
        simulate(f, a, &g, f->rpo[k]);
    }
    ssa_interfere(f, a, &g);
    if (g.n < 0) {
        return -1;
    }
    choose(f, a, &g);
    ssa_alloc_order(f, a, &g);
    ssa_sched_resolve(f, a);
    a->need = ssa_alloc_need(f, a, &g);
    f->alloc = a;
    return a->nslots;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
