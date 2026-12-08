/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/* Trivial parameter removal for the frame-slot variables and the memory state (ssa_vars.c). A
 * parameter is trivial when its operands are one value besides itself: it stands for that value.
 * A parameter with no such value stands for the variable's entry value. Removing one can make
 * another trivial, so the search repeats until none is left, which leaves what the recursive
 * removal of Braun et al. (2013) does; then every use is renamed. */

/* The value that x stands for once the trivial parameters are gone. */
static int resolve(const int *replace, int x)
{
    while (x >= 0 && replace[x] >= 0) {
        x = replace[x];
    }
    return x;
}

/* The one value besides itself that parameter phi takes, -1 for none, or -2 when it has two. */
static int sole_operand(const SsaOp *phi, const int *replace)
{
    int same = -1;
    int i;

    for (i = 0; i < phi->nargs; i++) {
        int a = resolve(replace, phi->args[i]);

        if (a < 0 || a == phi->id || a == same) {
            continue;
        }
        if (same >= 0) {
            return -2;
        }
        same = a;
    }
    return same;
}

/* Marks the trivial parameters in replace until none is left. */
static void find_trivial(SsaFunc *f, int *replace)
{
    int changed = 1;
    int k;
    int i;

    while (changed) {
        changed = 0;
        for (k = 0; k < f->nrpo; k++) {
            const SsaBlock *block = &f->blocks[f->rpo[k]];

            for (i = 0; i < block->nparams; i++) {
                int id = block->params[i];
                int same;

                if (f->ops[id].code != SSA_PHI || replace[id] >= 0) {
                    continue;
                }
                same = sole_operand(&f->ops[id], replace);
                if (same == -1) {
                    same = f->ops[id].imm == SSA_MEMORY_VAR ? ssa_vars_entry(f, ssa_vars_memory(f))
                                                           : ssa_vars_undef(f);
                }
                if (same >= 0) {
                    replace[id] = same;
                    changed = 1;
                }
            }
        }
    }
}

/* Renames every use of a removed parameter and drops it from its block. A removed parameter
 * stays in ops, on no list. */
static void rename_uses(SsaFunc *f, const int *replace)
{
    int b;
    int i;

    for (i = 0; i < f->nops; i++) {
        SsaOp *op = &f->ops[i];
        int a;

        for (a = 0; a < op->nargs; a++) {
            op->args[a] = resolve(replace, op->args[a]);
        }
        op->mem_in = resolve(replace, op->mem_in);
    }
    for (b = 0; b < f->nblocks; b++) {
        SsaBlock *block = &f->blocks[b];
        int n = 0;

        for (i = 0; i < block->exit_depth; i++) {
            block->exit_stack[i] = resolve(replace, block->exit_stack[i]);
        }
        for (i = 0; i < block->nparams; i++) {
            if (replace[block->params[i]] < 0) {
                block->params[n++] = block->params[i];
            }
        }
        block->nparams = n;
    }
}

void ssa_vars_finish(SsaFunc *f)
{
    /* ssa_vars_entry may add SSA_UNDEF and SSA_MEMORY, two operations at most. */
    int n = f->nops + 2;
    int *replace = arena_alloc(&f->arena, sizeof *replace * (size_t)n);
    int i;

    for (i = 0; i < n; i++) {
        replace[i] = -1;
    }

    find_trivial(f, replace);
    rename_uses(f, replace);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
