/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <string.h>

/* Edits of the graph of a lifted function, for the passes of step 3. A variable's parameter
 * (SSA_PHI) holds its values by predecessor index, so it loses the value from a predecessor that
 * goes; a stack parameter (SSA_PARAM) takes each predecessor's exit stack and needs no change.
 * The lowering writes the blocks in index order, so a block falls through into the next index: a
 * new block is made in place, and the blocks after it move up. */

/* Removes the entry at index k of the n entries of list. */
static void cut(int *list, int n, int k)
{
    int i;

    for (i = k; i + 1 < n; i++) {
        list[i] = list[i + 1];
    }
}

void ssa_cfg_remove_edge(SsaFunc *f, int b, int s)
{
    SsaBlock *from = &f->blocks[b];
    SsaBlock *to = &f->blocks[s];
    int k;
    int i;

    for (k = 0; k < from->nsuccs && from->succs[k] != s; k++) {
    }
    if (k < from->nsuccs) {
        cut(from->succs, from->nsuccs--, k);
    }
    for (k = 0; k < to->npreds && to->preds[k] != b; k++) {
    }
    if (k == to->npreds) {
        return;
    }
    cut(to->preds, to->npreds--, k);
    for (i = 0; i < to->nparams; i++) {
        SsaOp *phi = &f->ops[to->params[i]];

        if (phi->code == SSA_PHI && k < phi->nargs) {
            cut(phi->args, phi->nargs--, k);
        }
    }
}

void ssa_cfg_refresh(SsaFunc *f)
{
    int b;

    ssa_cfg_number(f);
    for (b = 0; b < f->nblocks; b++) {
        if (f->rpo_index[b] >= 0) {
            continue;
        }
        while (f->blocks[b].nsuccs > 0) {
            ssa_cfg_remove_edge(f, b, f->blocks[b].succs[0]);
        }
        while (f->blocks[b].npreds > 0) {
            ssa_cfg_remove_edge(f, f->blocks[b].preds[0], b);
        }
    }
    ssa_dom_compute(f);
    ssa_loops_find(f);
}

/* The index of block b once a block is made at index at. */
static int shifted(int b, int at)
{
    return b >= at ? b + 1 : b;
}

/* Gives block at a label of its own, numbered after the image's symbols and those of other new
 * blocks. It is no symbol of the image until the lowering makes it one (ssa_lower_bind_labels), so
 * a function that is not lowered leaves the image's numbering as it was. */
static int new_label(SsaFunc *f, int at)
{
    int n = f->nsyms + 1;
    int *pos = arena_alloc(&f->arena, sizeof *pos * (size_t)n);
    int *block = arena_alloc(&f->arena, sizeof *block * (size_t)n);
    int i;

    for (i = 0; i + 1 < n; i++) {
        pos[i] = f->sym_pos[i];
        block[i] = f->sym_block[i] >= 0 ? shifted(f->sym_block[i], at) : -1;
    }
    pos[n - 1] = -1;
    block[n - 1] = at;
    f->sym_pos = pos;
    f->sym_block = block;
    f->nsyms = n;
    return n - 1;
}

int ssa_cfg_insert_block(SsaFunc *f, int at)
{
    SsaBlock *blocks = arena_alloc(&f->arena, sizeof *blocks * (size_t)(f->nblocks + 1));
    SsaBlock *fresh = &blocks[at];
    int b;
    int i;

    memcpy(blocks, f->blocks, sizeof *blocks * (size_t)at);
    memcpy(blocks + at + 1, f->blocks + at, sizeof *blocks * (size_t)(f->nblocks - at));
    fresh->first = at < f->nblocks ? f->blocks[at].first : f->end;
    fresh->end = fresh->first;
    fresh->idom = -1;
    fresh->loop_header = -1;
    f->blocks = blocks;
    f->nblocks++;
    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < blocks[b].npreds; i++) {
            blocks[b].preds[i] = shifted(blocks[b].preds[i], at);
        }
        for (i = 0; i < blocks[b].nsuccs; i++) {
            blocks[b].succs[i] = shifted(blocks[b].succs[i], at);
        }
    }
    for (i = 0; i < f->nops; i++) {
        f->ops[i].block = shifted(f->ops[i].block, at);
    }
    fresh->label = new_label(f, at);
    return at;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
