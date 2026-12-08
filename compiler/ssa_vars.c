/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include "stack_locals.h"

#include <string.h>

/* Frame slots as SSA variables (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2,
 * "Lifting"), by the on-the-fly construction of Braun, Buchwald, Hack, Leißa, Mallon and
 * Zwinkau (2013), "Simple and Efficient Construction of SSA Form", which needs no dominance
 * frontiers. A slot qualifies by the rule of the stack-locals pass (ADR 0034): every reachable
 * access to its four bytes is an LDL or STL of exactly its offset (stack_locals_access).
 *
 * Each block keeps the current definition of each variable. A read the block cannot answer asks
 * its predecessor, or, at a join, makes an SSA_PHI parameter whose operands are the reads at the
 * end of each predecessor. A block is sealed once all its reachable predecessors are filled; a
 * read in an unsealed block makes an incomplete parameter that gets its operands when the block
 * is sealed. The memory state is the last variable, whose entry value is SSA_MEMORY, where a
 * frame variable's is SSA_UNDEF. Trivial parameters, whose operands are one value besides
 * themselves, are removed at the end, repeatedly, which leaves what Braun et al.'s recursive
 * removal does (ssa_vars_trivial.c). */

typedef struct SsaVars SsaVars;

struct SsaVars {
    int32_t *offsets; /* the frame offset of each frame variable */
    int nvars;        /* the frame variables; variable nvars is the memory state */
    int width;        /* nvars + 1 */
    int *defs;        /* per block and variable: the current definition, or -1 */
    int *incomplete;  /* per block and variable: the parameter waiting for sealing, or -1 */
    uint8_t *sealed;
    uint8_t *filled;
};

static int qualifies(const SsaFunc *f, int32_t offset)
{
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = block->first; i < block->end; i++) {
            if (stack_locals_access(&f->im->code[i], offset) < 0) {
                return 0;
            }
        }
    }
    return 1;
}

static int *new_cells(SsaFunc *f, int n)
{
    int *cells = arena_alloc(&f->arena, sizeof *cells * (size_t)n);
    int i;

    for (i = 0; i < n; i++) {
        cells[i] = -1;
    }
    return cells;
}

SsaRefusal ssa_vars_begin(SsaFunc *f)
{
    SsaVars *v = arena_alloc(&f->arena, sizeof *v);
    int cells;
    int s;

    if (ssa_table_count(1, (uint32_t)f->nslots, sizeof *v->offsets) < 0) {
        return SSA_REFUSE_SIZE;
    }
    f->vars = v;
    v->offsets = arena_alloc(&f->arena, sizeof *v->offsets * (size_t)f->nslots);
    for (s = 0; s < f->nslots; s++) {
        if (qualifies(f, f->slots[s])) {
            v->offsets[v->nvars++] = f->slots[s];
        }
    }
    v->width = v->nvars + 1;
    cells = ssa_table_count((uint32_t)f->nblocks, (uint32_t)v->width, sizeof *v->defs);
    if (cells < 0) {
        return SSA_REFUSE_SIZE;
    }
    v->defs = new_cells(f, cells);
    v->incomplete = new_cells(f, cells);
    v->sealed = arena_alloc(&f->arena, (size_t)f->nblocks);
    v->filled = arena_alloc(&f->arena, (size_t)f->nblocks);
    if (f->blocks[0].npreds > 0) {
        return SSA_REFUSE_EFFECT; /* the entry's value would need a parameter of its own */
    }
    v->sealed[0] = 1;
    return SSA_OK;
}

int ssa_vars_find(const SsaFunc *f, const Insn *in)
{
    const SsaVars *v = f->vars;
    int i;

    if (in->op != OP_LDL && in->op != OP_STL) {
        return -1;
    }
    for (i = 0; i < v->nvars; i++) {
        if (in->imm == (uint32_t)v->offsets[i]) {
            return i;
        }
    }
    return -1;
}

int ssa_vars_memory(const SsaFunc *f)
{
    return f->vars->nvars;
}

void ssa_vars_write(SsaFunc *f, int var, int b, int value)
{
    f->vars->defs[b * f->vars->width + var] = value;
}

int ssa_vars_entry(SsaFunc *f, int var)
{
    if (var == f->vars->nvars) {
        if (f->memory < 0) {
            f->memory = ssa_new_op(f, SSA_MEMORY, 0, 0);
        }
        return f->memory;
    }
    return ssa_vars_undef(f);
}

int ssa_vars_undef(SsaFunc *f)
{
    if (f->undef < 0) {
        f->undef = ssa_new_op(f, SSA_UNDEF, 0, 0);
        f->ops[f->undef].nres = 1;
    }
    return f->undef;
}

/* The reachable predecessors of block b: their number, and the last of them in *pred. */
static int reachable_preds(const SsaFunc *f, int b, int *pred)
{
    const SsaBlock *block = &f->blocks[b];
    int n = 0;
    int i;

    *pred = -1;
    for (i = 0; i < block->npreds; i++) {
        if (f->rpo_index[block->preds[i]] >= 0) {
            *pred = block->preds[i];
            n++;
        }
    }
    return n;
}

static int new_phi(SsaFunc *f, int var, int b)
{
    int id = ssa_add_param(f, b, SSA_PHI);

    if (var == f->vars->nvars) {
        f->ops[id].imm = SSA_MEMORY_VAR;
        f->ops[id].nres = 0;
    } else {
        f->ops[id].imm = (uint32_t)f->vars->offsets[var];
    }
    return id;
}

/* Gives parameter phi of var the value at the end of each predecessor of its block. */
static void add_operands(SsaFunc *f, int var, int phi)
{
    int b = f->ops[phi].block;
    int n = f->blocks[b].npreds;
    int *args = arena_alloc(&f->arena, sizeof *args * (size_t)(n > 0 ? n : 1));
    int i;

    for (i = 0; i < n; i++) {
        int pred = f->blocks[b].preds[i];

        args[i] = f->rpo_index[pred] < 0 ? -1 : ssa_vars_read(f, var, pred);
    }
    f->ops[phi].args = args;
    f->ops[phi].nargs = n;
}

/* The value of var at the start of block b, which does not define it and is not one of a
 * chain of sealed single-predecessor blocks. */
static int read_join(SsaFunc *f, int var, int b)
{
    SsaVars *v = f->vars;
    int pred;
    int phi;

    if (v->sealed[b] && reachable_preds(f, b, &pred) == 0) {
        ssa_vars_write(f, var, b, ssa_vars_entry(f, var));
        return v->defs[b * v->width + var];
    }
    phi = new_phi(f, var, b);
    ssa_vars_write(f, var, b, phi);
    if (!v->sealed[b]) {
        v->incomplete[b * v->width + var] = phi;
    } else {
        add_operands(f, var, phi);
    }
    return phi;
}

/* Walks up the sealed blocks of one reachable predecessor that do not define var, without
 * recursion, then gives each of them the value found. */
int ssa_vars_read(SsaFunc *f, int var, int b)
{
    SsaVars *v = f->vars;
    int at = b;
    int pred;
    int value;

    while (v->defs[at * v->width + var] < 0 && v->sealed[at] && reachable_preds(f, at, &pred) == 1) {
        at = pred;
    }
    value = v->defs[at * v->width + var];
    if (value < 0) {
        value = read_join(f, var, at);
    }
    while (b != at) {
        ssa_vars_write(f, var, b, value);
        reachable_preds(f, b, &b);
    }
    return value;
}

static void seal(SsaFunc *f, int b)
{
    SsaVars *v = f->vars;
    int var;

    for (var = 0; var < v->width; var++) {
        int phi = v->incomplete[b * v->width + var];

        if (phi >= 0) {
            v->incomplete[b * v->width + var] = -1;
            add_operands(f, var, phi);
        }
    }
    v->sealed[b] = 1;
}

void ssa_vars_filled(SsaFunc *f, int b)
{
    SsaVars *v = f->vars;
    int i;
    int j;

    v->filled[b] = 1;
    for (i = 0; i < f->blocks[b].nsuccs; i++) {
        int s = f->blocks[b].succs[i];
        int ready = !v->sealed[s];

        for (j = 0; j < f->blocks[s].npreds && ready; j++) {
            int pred = f->blocks[s].preds[j];

            ready = f->rpo_index[pred] < 0 || v->filled[pred];
        }
        if (ready) {
            seal(f, s);
        }
    }
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
