/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/* Where the values of step 2's lowering live (ssa_lower_naive.c): their uses, which of them stay
 * on the stack, and the room the new code needs. */

int ssa_lower_is_var_param(const SsaOp *op)
{
    return op->code == SSA_PARAM || (op->code == SSA_PHI && op->imm != SSA_MEMORY_VAR);
}

/* A rematerialised literal. Repeated symbol addresses may compete for a slot in step 4. */
int ssa_lower_is_constant(const SsaOp *op)
{
    return op->code == OP_LIT && op->nargs == 0 && op->address_uses < SSA_ADDRESS_USES_MIN;
}

/* A value defined by an instruction, rather than a parameter, SSA_UNDEF or SSA_MEMORY. */
int ssa_lower_is_insn_value(const SsaOp *op)
{
    return op->code < SSA_PARAM && op->nres == 1;
}

static int pred_index(const SsaFunc *f, int s, int b)
{
    int i;

    for (i = 0; i < f->blocks[s].npreds && f->blocks[s].preds[i] != b; i++) {
    }
    return i;
}

/* The value that block b passes to parameter p of its successor s. */
int ssa_lower_passed(const SsaFunc *f, int b, int s, int p)
{
    const SsaOp *op = &f->ops[p];

    if (op->code == SSA_PARAM) {
        return f->blocks[b].exit_stack[op->imm];
    }
    return op->args[pred_index(f, s, b)];
}

static void count_use(SsaLower *lo, int v, int b, int cross)
{
    if (v < 0 || v == lo->f->undef) {
        return;
    }
    lo->uses[v]++;
    if (cross || lo->f->ops[v].block != b) {
        lo->cross[v] = 1;
    }
}

void ssa_lower_count_uses(SsaLower *lo)
{
    SsaFunc *f = lo->f;
    int k;
    int i;
    int j;

    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const SsaBlock *block = &f->blocks[b];

        for (i = 0; i < block->nops; i++) {
            const SsaOp *op = &f->ops[block->ops[i]];

            for (j = 0; j < op->nargs; j++) {
                count_use(lo, op->args[j], b, 0);
            }
        }
        for (i = 0; i < block->nsuccs; i++) {
            const SsaBlock *succ = &f->blocks[block->succs[i]];

            for (j = 0; j < succ->nparams; j++) {
                if (ssa_lower_is_var_param(&f->ops[succ->params[j]])) {
                    count_use(lo, ssa_lower_passed(f, b, block->succs[i], succ->params[j]), b, 1);
                }
            }
        }
    }
    for (i = 0; i < f->nops; i++) {
        lo->left[i] = lo->uses[i];
        lo->temp[i] = (char)(ssa_lower_is_insn_value(&f->ops[i]) && !ssa_lower_is_constant(&f->ops[i]) &&
                             lo->uses[i] == 1 && !lo->cross[i]);
    }
}

int ssa_lower_last_passed(SsaLower *lo, int b)
{
    const SsaFunc *f = lo->f;
    const SsaBlock *block = &f->blocks[b];
    int last = -1;
    int i;
    int j;

    for (i = 0; i < block->nsuccs; i++) {
        const SsaBlock *succ = &f->blocks[block->succs[i]];

        for (j = 0; j < succ->nparams; j++) {
            int p = succ->params[j];

            if (ssa_lower_is_var_param(&f->ops[p])) {
                int v = ssa_lower_passed(f, b, block->succs[i], p);

                lo->mark[v >= 0 ? v : f->nops] = b + 1;
            }
        }
    }
    for (i = 0; i < block->nops; i++) {
        last = lo->mark[block->ops[i]] == b + 1 ? i : last;
    }
    return last;
}

/* Enough entries for the new code: each operation with its loads and its store or drop, the
 * parameters' stores and copies, the arguments' stores, and every original entry. */
int ssa_lower_room(const SsaFunc *f, int image_count, int slots)
{
    /* Both the temporary buffer and the spliced image must fit the target's size_t. */
    uint32_t capacity = UINT32_MAX / sizeof(Insn);
    uint32_t keep = (uint32_t)(image_count - (f->end - f->begin));
    uint32_t n = (uint32_t)f->arg_words + 1u;
    uint32_t edge_shift = slots < 0 ? 1u : 3u;
    int b;
    int i;

    if (keep > capacity) {
        return -1;
    }
    capacity -= keep;
    if (slots >= 0) {
        n += 2u * (uint32_t)slots + 1u;
    }
    if (n > capacity) {
        return -1;
    }
    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        n += (uint32_t)(block->end - block->first);
        n += slots < 0 ? (uint32_t)(block->label >= 0) : (uint32_t)(slots + 1);
        if (n > capacity || (slots < 0 && (uint32_t)block->nparams > (capacity - n) / 2u)) {
            return -1;
        }
        if (slots < 0) {
            n += 2u * (uint32_t)block->nparams;
        }
        for (i = 0; i < block->nops; i++) {
            n += (uint32_t)f->ops[block->ops[i]].nargs + (slots < 0 ? 2u : (uint32_t)slots + 3u);
            if (n > capacity) {
                return -1;
            }
        }
        for (i = 0; i < block->nsuccs; i++) {
            uint32_t params = (uint32_t)f->blocks[block->succs[i]].nparams;

            n += slots < 0 ? 0u : 3u;
            if (n > capacity || params > (capacity - n) >> edge_shift) {
                return -1;
            }
            n += params << edge_shift;
        }
    }
    return (int)n;
}

void ssa_lower_setup(SsaLower *lo, SsaFunc *f, int room)
{
    size_t n = (size_t)f->nops + 1;
    int i;

    memset(lo, 0, sizeof *lo);
    lo->f = f;
    lo->uses = arena_alloc(&f->arena, sizeof *lo->uses * n);
    lo->left = arena_alloc(&f->arena, sizeof *lo->left * n);
    lo->cross = arena_alloc(&f->arena, n);
    lo->temp = arena_alloc(&f->arena, n);
    lo->slot = arena_alloc(&f->arena, sizeof *lo->slot * n);
    lo->pslot = arena_alloc(&f->arena, sizeof *lo->pslot * n);
    lo->mark = arena_alloc(&f->arena, sizeof *lo->mark * n);
    lo->pool = arena_alloc(&f->arena, sizeof *lo->pool * n);
    lo->stack = arena_alloc(&f->arena, sizeof *lo->stack * n);
    lo->out = arena_alloc(&f->arena, sizeof *lo->out * (size_t)room);
    lo->frame = f->im->code[f->begin].imm;
    lo->enter = -1;
    for (i = 0; i < f->nops; i++) {
        lo->slot[i] = -1;
        lo->pslot[i] = -1;
    }
}

/* A label a pass made for a block: it has a block but no place in the image. */
static int is_new_label(const SsaFunc *f, int ref)
{
    return ref >= 0 && ref < f->nsyms && f->sym_block[ref] >= 0 && f->sym_pos[ref] < 0;
}

void ssa_lower_bind_labels(SsaFunc *f, Image *im)
{
    int *real = arena_alloc(&f->arena, sizeof *real * (size_t)(f->nsyms + 1));
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        if (f->blocks[b].label >= 0) {
            real[f->blocks[b].label] = image_new_id(im);
            f->blocks[b].label = real[f->blocks[b].label];
        }
    }
    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < f->blocks[b].nops; i++) {
            SsaOp *op = &f->ops[f->blocks[b].ops[i]];

            if ((op->code == OP_JMP || op->code == OP_JZ) && op->kind == OPND_REF &&
                is_new_label(f, op->ref)) {
                op->ref = real[op->ref];
            }
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
