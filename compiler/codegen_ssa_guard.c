/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"
#include "native_pack.h"

#include <stdlib.h>
#include <string.h>

/* Make the normal candidate from the original prologue and body. Keep its symbol table
 * private: either allocator can create labels, mark loop heads or record a callee's need. */
void gen_guard_normal(Gen *g, Image *candidate, const Insn *raw, int count, int marker)
{
    Image *saved = g->im;

    candidate->syms = gen_grow(NULL, &candidate->sym_cap, saved->sym_count, sizeof *saved->syms);
    candidate->sym_count = saved->sym_count;
    memcpy(candidate->syms, saved->syms, (size_t)saved->sym_count * sizeof *saved->syms);
    g->im = candidate;
    gen_set_tail(g, 0, raw, count);
    if (!gen_stack_locals(g, 0, marker) && g->frameless_leaves) {
        gen_omit_leaf_frame(g, 0);
    }
    g->im = saved;
}

/* Approximate dispatch costs from the opcode groups in the SSA study. Dynamic block moves,
 * calls and divisions use their fixed dispatch cost here; neither candidate changes their
 * payload. A symbolic literal always needs room for a relocation before placement. */
static int clocks(const Insn *in)
{
    uint8_t extension;

    switch (in->op) {
    case OP_LABEL: case OP_WORD: return 0;
    case OP_LIT:
        return in->kind == OPND_IMM && packed_short(OP_LIT, in->imm, 0, &extension)
                   ? ssa_cost_lit_short : ssa_cost_lit_long;
    case OP_ENTER: return 13;
    case OP_LEAVE: return 9;
    case OP_CALL: case OP_CALLI: return 8;
    case OP_RET: return 6;
    case OP_LDL: case OP_LOAD: case OP_LOADB: case OP_LOADBS:
    case OP_LOADH: case OP_LOADHS: case OP_JMP: return 4;
    case OP_STL: case OP_STORE: case OP_STOREB: case OP_STOREH: return 5;
    case OP_JZ: case OP_LT: case OP_GT: case OP_LE: case OP_ULT: return 3;
    default: return 1;
    }
}

typedef struct GuardCost {
    uint32_t clocks;
    int loop_frame_ops;
    int conditional_call;
    int frame_call;
} GuardCost;

/* The loop weight includes its continuation test. Each additional dominating exit test
 * discounts the remaining body by half: a chain of retry tests is less likely to reach
 * its inner call than the first test is to execute. RPO puts each idom before its child. */
static uint32_t loop_weight(const SsaFunc *f, int b, int *tests)
{
    const SsaBlock *block = &f->blocks[b];
    int p = block->idom;
    uint32_t weight = ssa_block_weight(f, b);
    int shift;

    tests[b] = 0;
    if (p >= 0 && block->loop_header >= 0 && f->blocks[p].loop_header == block->loop_header) {
        const SsaBlock *parent = &f->blocks[p];

        tests[b] = tests[p];
        if (parent->nsuccs == 2 &&
            (f->blocks[parent->succs[0]].loop_depth < block->loop_depth ||
             f->blocks[parent->succs[1]].loop_depth < block->loop_depth)) {
            tests[b]++;
        }
    }
    shift = tests[b] > 1 ? tests[b] - 1 : 0;
    weight = shift < 32 ? weight >> shift : 0;
    return weight > 0 ? weight : 1;
}

/* Price reachable instructions after peephole folding. Layout can still change fetch costs. */
static void score(Image *im, GuardCost *cost)
{
    SsaFunc f;
    uint32_t total = 0;
    int k;
    int *tests;

    if (!ssa_cfg_build(&f, im, 0, im->count)) {
        ssa_func_free(&f);
        return;
    }
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    tests = arena_alloc(&f.arena, sizeof *tests * (size_t)(f.nblocks + 1));
    for (k = 0; k < f.nrpo; k++) {
        int b = f.rpo[k];
        uint32_t weight = loop_weight(&f, b, tests);
        int has_call = 0;
        int frame_ops = 0;
        int i;

        for (i = f.blocks[b].first; i < f.blocks[b].end; i++) {
            const Insn *in = &im->code[i];
            uint32_t clocks_here = weight * (uint32_t)clocks(in);

            if (f.blocks[b].loop_depth > 0 && (in->op == OP_LDL || in->op == OP_STL)) {
                frame_ops++;
            }
            if (in->op == OP_CALL || in->op == OP_CALLI) {
                has_call = 1;
            }
            total = clocks_here > 0xffffffffu - total ? 0xffffffffu : total + clocks_here;
        }
        cost->loop_frame_ops += frame_ops;
        if (has_call && f.blocks[b].loop_depth > 1 && tests[b] >= 2) {
            cost->conditional_call = 1;
        }
        if (has_call && frame_ops >= 2) {
            cost->frame_call = 1;
        }
    }
    ssa_func_free(&f);
    cost->clocks = total;
}

static void price(const Image *im, int begin, GuardCost *cost)
{
    Image slice = *im;

    slice.count -= begin;
    slice.code = malloc((size_t)(slice.count + 1) * sizeof *slice.code);
    if (slice.code == NULL) {
        abort();
    }
    memcpy(slice.code, im->code + begin, (size_t)slice.count * sizeof *slice.code);
    peephole(&slice, NULL);
    score(&slice, cost);
    free(slice.code);
}

int gen_guard_choose(Gen *g, Image *normal, int enter)
{
    Image *im = g->im;
    GuardCost old = {0};
    GuardCost ssa = {0};
    uint32_t margin;

    price(im, enter, &ssa);
    /* A repeated call spills locals in its loop, while a nested call behind multiple exit
     * tests can inflate the plain loop-depth estimate. Other shapes keep the SSA placement. */
    if (ssa.loop_frame_ops < 4 || !ssa.conditional_call || !ssa.frame_call) {
        return 0;
    }
    price(normal, 0, &old);

    /* Within the study's 1.5 percent matching band, retain the SSA register allocation. */
    margin = old.clocks / 1000u * 15u + old.clocks % 1000u * 15u / 1000u;
    if (old.loop_frame_ops || old.clocks == 0 || old.clocks >= ssa.clocks ||
        ssa.clocks - old.clocks <= margin) {
        return 0;
    }
    gen_set_tail(g, enter, normal->code, normal->count);
    free(im->syms);
    im->syms = normal->syms;
    im->sym_count = normal->sym_count;
    im->sym_cap = normal->sym_cap;
    normal->syms = NULL;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
