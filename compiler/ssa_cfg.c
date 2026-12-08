/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <stddef.h>
#include <string.h>

/* Blocks start at the function's first entry, at a label that follows other code, and after a
 * transfer. A switch's table words form a block of data that no edge reaches. */

static int is_transfer(Op op)
{
    return op == OP_JMP || op == OP_JZ || op == OP_RET || op == OP_IRET || op == OP_JMPI ||
           op == OP_HALT;
}

static int is_leader(const SsaFunc *f, int i)
{
    const Insn *code = f->im->code;

    if (i == f->begin || is_transfer(code[i - 1].op)) {
        return 1;
    }
    return code[i].op == OP_LABEL && code[i - 1].op != OP_LABEL;
}

static void make_blocks(SsaFunc *f)
{
    int i;
    int n = 0;

    for (i = f->begin; i < f->end; i++) {
        n += is_leader(f, i);
    }
    f->nblocks = n;
    f->blocks = arena_alloc(&f->arena, sizeof *f->blocks * (size_t)(n > 0 ? n : 1));
    n = -1;
    for (i = f->begin; i < f->end; i++) {
        if (is_leader(f, i)) {
            n++;
            f->blocks[n].first = i;
            f->blocks[n].idom = -1;
            f->blocks[n].loop_header = -1;
            f->blocks[n].label = -1;
        }
        f->blocks[n].end = i + 1;
    }
}

/* Maps each label in range to its entry and block. */
static void map_labels(SsaFunc *f)
{
    size_t n = (size_t)(f->im->sym_count > 0 ? f->im->sym_count : 1);
    int b;
    int i;

    f->sym_pos = arena_alloc(&f->arena, sizeof *f->sym_pos * n);
    f->sym_block = arena_alloc(&f->arena, sizeof *f->sym_block * n);
    f->nsyms = f->im->sym_count;
    for (i = 0; i < f->im->sym_count; i++) {
        f->sym_pos[i] = -1;
        f->sym_block[i] = -1;
    }
    for (b = 0; b < f->nblocks; b++) {
        for (i = f->blocks[b].first; i < f->blocks[b].end; i++) {
            const Insn *in = &f->im->code[i];

            if (in->op == OP_LABEL && in->ref >= 0 && in->ref < f->im->sym_count) {
                f->sym_pos[in->ref] = i;
                f->sym_block[in->ref] = b;
            }
        }
    }
}

static int label_block(const SsaFunc *f, int sym)
{
    return sym >= 0 && sym < f->im->sym_count ? f->sym_block[sym] : -1;
}

/* Appends block target to the scratch successor list unless it is absent or already there. */
static void add_succ(int *list, int *count, int target)
{
    int i;

    if (target < 0) {
        return;
    }
    for (i = 0; i < *count; i++) {
        if (list[i] == target) {
            return;
        }
    }
    list[(*count)++] = target;
}

/* The jump-table words of a JMPI at entry i: LIT table; ADD; LOAD; JMPI. */
static int table_start(const SsaFunc *f, int i)
{
    const Insn *code = f->im->code;
    int j;

    if (i - 3 < f->begin || code[i - 1].op != OP_LOAD || code[i - 2].op != OP_ADD ||
        code[i - 3].op != OP_LIT || code[i - 3].kind != OPND_REF) {
        return -1;
    }
    j = code[i - 3].ref;
    return j >= 0 && j < f->im->sym_count && f->sym_pos[j] >= 0 ? f->sym_pos[j] + 1 : -1;
}

static int jump_table(const SsaFunc *f, int jmpi, int *list, int *count)
{
    const Insn *code = f->im->code;
    int j = table_start(f, jmpi);

    if (j < 0) {
        return 0;
    }
    while (j < f->end && code[j].op == OP_LABEL) {
        j++;
    }
    for (; j < f->end && code[j].op == OP_WORD; j++) {
        int target = code[j].kind == OPND_REF ? label_block(f, code[j].ref) : -1;

        if (target < 0) {
            return 0;
        }
        add_succ(list, count, target);
    }
    return *count > 0;
}

/* Fills list with the successors of block b. Returns 0 for an unresolved target. */
static int block_succs(SsaFunc *f, int b, int *list, int *count)
{
    const Insn *last = &f->im->code[f->blocks[b].end - 1];
    int fall = b + 1 < f->nblocks ? b + 1 : -1;

    *count = 0;
    if (last->op == OP_JMP || last->op == OP_JZ) {
        int target = last->kind == OPND_REF ? label_block(f, last->ref) : -1;

        if (target < 0) {
            f->bad_branch = 1;
            return 0;
        }
        add_succ(list, count, target);
        if (last->op == OP_JZ) {
            add_succ(list, count, fall);
        }
    } else if (last->op == OP_JMPI) {
        return jump_table(f, f->blocks[b].end - 1, list, count);
    } else if (!is_transfer(last->op) && last->op != OP_WORD) {
        add_succ(list, count, fall);
    }
    return 1;
}

static void add_preds(SsaFunc *f)
{
    int *fill = arena_alloc(&f->arena, sizeof *fill * (size_t)(f->nblocks > 0 ? f->nblocks : 1));
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < f->blocks[b].nsuccs; i++) {
            f->blocks[f->blocks[b].succs[i]].npreds++;
        }
    }
    for (b = 0; b < f->nblocks; b++) {
        f->blocks[b].preds = arena_alloc(&f->arena, sizeof(int) * (size_t)(f->blocks[b].npreds + 1));
    }
    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < f->blocks[b].nsuccs; i++) {
            int s = f->blocks[b].succs[i];

            f->blocks[s].preds[fill[s]++] = b;
        }
    }
}

/* Post-order by an explicit stack, then reversed into rpo. */
void ssa_cfg_number(SsaFunc *f)
{
    size_t n = (size_t)(f->nblocks > 0 ? f->nblocks : 1);
    int *stack = arena_alloc(&f->arena, sizeof *stack * n);
    int *next = arena_alloc(&f->arena, sizeof *next * n);
    char *seen = arena_alloc(&f->arena, n);
    int depth = 0;
    int count = 0;
    int b;

    f->rpo = arena_alloc(&f->arena, sizeof *f->rpo * n);
    f->rpo_index = arena_alloc(&f->arena, sizeof *f->rpo_index * n);
    for (b = 0; b < f->nblocks; b++) {
        f->rpo_index[b] = -1;
    }
    if (f->nblocks > 0) {
        stack[depth++] = 0;
        seen[0] = 1;
    }
    while (depth > 0) {
        int top = stack[depth - 1];

        if (next[top] < f->blocks[top].nsuccs) {
            int s = f->blocks[top].succs[next[top]++];

            if (!seen[s]) {
                seen[s] = 1;
                stack[depth++] = s;
            }
        } else {
            f->rpo[count++] = top;
            depth--;
        }
    }
    f->nrpo = count;
    for (b = 0; b < count / 2; b++) {
        int t = f->rpo[b];

        f->rpo[b] = f->rpo[count - 1 - b];
        f->rpo[count - 1 - b] = t;
    }
    for (b = 0; b < count; b++) {
        f->rpo_index[f->rpo[b]] = b;
    }
}

int ssa_cfg_build(SsaFunc *f, Image *im, int begin, int end)
{
    int *scratch;
    int b;
    int ok = 1;

    memset(f, 0, sizeof *f);
    arena_init(&f->arena);
    f->im = im;
    f->self = -1;
    f->begin = begin;
    f->end = end;
    if (end <= begin) {
        return 1;
    }
    make_blocks(f);
    map_labels(f);
    scratch = arena_alloc(&f->arena, sizeof *scratch * (size_t)(f->nblocks + 1));
    for (b = 0; b < f->nblocks; b++) {
        int count;

        if (!block_succs(f, b, scratch, &count)) {
            ok = 0;
            count = 0;
        }
        f->blocks[b].succs = arena_alloc(&f->arena, sizeof(int) * (size_t)(count + 1));
        f->blocks[b].nsuccs = count;
        while (count-- > 0) {
            f->blocks[b].succs[count] = scratch[count];
        }
    }
    add_preds(f);
    ssa_cfg_number(f);
    return ok;
}

void ssa_func_free(SsaFunc *f)
{
    arena_free(&f->arena);
    f->blocks = NULL;
    f->nblocks = 0;
    f->rpo = NULL;
    f->rpo_index = NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
