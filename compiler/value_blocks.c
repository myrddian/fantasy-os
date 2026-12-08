/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"
#include "value_state.h"

#include <stdlib.h>

/* Walks the blocks of the function's control-flow graph (ssa.h) in order and gives each its
 * starting state (docs/adr/0035-value-model.md#3-the-value-state-table):
 *
 *   after a conditional branch, with no label   the state of the branch, stack and all
 *   a join or a branch target                   the meet of its predecessors' exit states
 *   the entry, a loop head, a block on an irreducible cycle, a block reached by a jump back,
 *   an unreachable block, and every block when the graph is unknown   nothing known
 *
 * A value is held in a temporary that lives in a slot, not at a stack position, so every path
 * into a join can write the same temporary. A jump back is a predecessor that is not earlier in
 * the code than the block, which keeps every path forward through the code, so a temporary's
 * span from its first copy to its last use holds it on every path. */

typedef struct Blocks {
    SsaFunc cfg;
    int known;         /* the graph is complete: ssa_cfg_build found every jump */
    ValueSaved **saved; /* each block's exit state while a later block may start from it */
    int *refs;         /* the later blocks that have yet to start from it */
} Blocks;

/* Consecutive labels may share a block even when only a later label is reached.
 * The CFG includes all its entries, unlike the stack depth of its first instruction. */
static int reachable(const Blocks *bl, int b)
{
    return bl->cfg.rpo_index[b] >= 0;
}

/* Whether block b only continues the conditional branch before it. */
static int continues(const Scan *s, const Blocks *bl, int b)
{
    const Insn *code = s->f->image->code;

    return b > 0 && code[bl->cfg.blocks[b - 1].end - 1].op == OP_JZ &&
           code[bl->cfg.blocks[b].first].op != OP_LABEL;
}

/* Whether block b meets its predecessors: every one that runs is earlier in the code and has
 * left its state. */
static int meets(const Blocks *bl, int b)
{
    const SsaBlock *blk = &bl->cfg.blocks[b];
    int running = 0;
    int k;

    if (!bl->known || b == 0 || blk->irreducible || !reachable(bl, b)) {
        return 0;
    }
    for (k = 0; k < blk->npreds; k++) {
        int p = blk->preds[k];

        if (reachable(bl, p)) {
            if (p >= b || bl->saved[p] == NULL) {
                return 0;
            }
            running++;
        }
    }
    return running > 0;
}

/* The later blocks that will start from block b's exit state. */
static int consumers(const Scan *s, const Blocks *bl, int b)
{
    const SsaBlock *blk = &bl->cfg.blocks[b];
    int n = 0;
    int k;

    for (k = 0; bl->known && k < blk->nsuccs; k++) {
        int to = blk->succs[k];

        n += to > b && !(to == b + 1 && continues(s, bl, to));
    }
    return n;
}

static void release(Blocks *bl, int p)
{
    if (bl->refs[p] > 0 && --bl->refs[p] == 0) {
        value_saved_free(bl->saved[p]);
        bl->saved[p] = NULL;
    }
}

static void enter(Scan *s, Blocks *bl, int b)
{
    const SsaBlock *blk = &bl->cfg.blocks[b];
    ValueSaved **ins;
    int n = 0;
    int k;

    if (continues(s, bl, b)) {
        return;
    }
    if (!meets(bl, b)) {
        value_forget(s);
    } else {
        ins = value_allocate((size_t)blk->npreds, sizeof *ins);
        for (k = 0; k < blk->npreds; k++) {
            if (reachable(bl, blk->preds[k])) {
                ins[n++] = bl->saved[blk->preds[k]];
            }
        }
        value_meet(s, ins, n);
        free(ins);
    }
    for (k = 0; k < blk->npreds; k++) {
        if (blk->preds[k] < b) {
            release(bl, blk->preds[k]);
        }
    }
}

static void run_block(Scan *s, Blocks *bl, int b)
{
    const SsaBlock *blk = &bl->cfg.blocks[b];
    int i;

    enter(s, bl, b);
    for (i = blk->first > s->f->begin ? blk->first : s->f->begin + 1; i < blk->end; i++) {
        if (s->f->depth[i - s->f->begin] < 0) {
            value_forget(s);
        } else {
            value_step(s, i);
        }
    }
    bl->refs[b] = consumers(s, bl, b);
    if (bl->refs[b] > 0) {
        bl->saved[b] = value_save(s);
    }
}

/* When the graph is unknown every block but one that continues a branch starts with nothing. */
void value_blocks(Scan *s)
{
    Blocks bl;
    int b;

    bl.known = ssa_cfg_build(&bl.cfg, (Image *)s->f->image, s->f->begin, s->f->end);
    if (bl.known) {
        ssa_dom_compute(&bl.cfg);
        ssa_loops_find(&bl.cfg);
    }
    bl.saved = value_allocate((size_t)bl.cfg.nblocks, sizeof *bl.saved);
    bl.refs = value_allocate((size_t)bl.cfg.nblocks, sizeof *bl.refs);
    for (b = 0; b < bl.cfg.nblocks; b++) {
        bl.saved[b] = NULL;
        bl.refs[b] = 0;
    }
    for (b = 0; b < bl.cfg.nblocks; b++) {
        run_block(s, &bl, b);
    }
    for (b = 0; b < bl.cfg.nblocks; b++) {
        value_saved_free(bl.saved[b]);
    }
    free(bl.saved);
    free(bl.refs);
    ssa_func_free(&bl.cfg);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
