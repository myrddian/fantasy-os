/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/*
 * __builtin_switch_context(save, load) (spec/lang/c-builtins-v1.md#context-switch). A context
 * block starts with DSP, RSP, FP, DS_LIMIT, DS_BASE, RS_LIMIT, RS_BASE, IE. The v5 builtin
 * appends the three pair words, and v5.1 adds four refusal fields and the clock latch. The call is
 *
 *         <save> <load> CALL Ls; JMP La
 *     Ls: the switch body
 *     La:
 *
 * so the RSP that the body saves includes the address of `JMP La`, where a context saved here
 * resumes. Every instruction is pinned against the peephole pass, which must not reorder the
 * register reads and writes or remove code after IRET and RET.
 */

/* The RDCTX and WRCTX code of each word of the block, in block order. */
static const uint32_t block_codes[] = { 0, 1, 6, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 17 };

/* The block words that the load writes, in the task-switch order of native ISA v2: RS_LIMIT,
 * RS_BASE, RSP, FP, DS_LIMIT, then DS_BASE. DSP (word 0) comes last, separately. */
static const int load_order[6] = { 5, 6, 1, 2, 3, 4 };

static void pin(Gen *g, int i)
{
    g->im->code[i].fixed = 1;
}

static void op(Gen *g, Op o)
{
    pin(g, emit_op(g->im, o));
}

static void imm(Gen *g, Op o, uint32_t v)
{
    pin(g, emit_imm(g->im, o, v));
}

static void ref(Gen *g, Op o, int id, uint32_t offset)
{
    pin(g, emit_ref(g->im, o, id, offset));
}

/* Pushes the stashed save pointer, load pointer or saved IE. */
static void stashed(Gen *g, int pair, uint32_t offset)
{
    ref(g, OP_LIT, pair, offset);
    op(g, OP_LOAD);
}

/* With the block's address as TOS, replaces it by the address of word w. */
static void word_address(Gen *g, int w)
{
    if (w != 0) {
        imm(g, OP_LIT, 4u * (uint32_t)w);
        op(g, OP_ADD);
    }
}

/* If save is not 0: SPILL, then each register into its word of *save. */
static void save_registers(Gen *g, int pair, int skip, int words)
{
    int w;

    stashed(g, pair, 0);
    ref(g, OP_JZ, skip, 0);
    op(g, OP_SPILL);
    for (w = 0; w < words; w++) {
        if (words == 16 && w == 7) {
            stashed(g, pair, 8);
        } else {
            imm(g, OP_RDCTX, block_codes[w]);
        }
        stashed(g, pair, 0);
        word_address(g, w);
        op(g, OP_STORE);
    }
}

/* DI, then every register but DSP from *load. The load pointer stays on the data stack as a
 * floor below the working entries, so nothing is pushed at the DSP of the call while the new
 * DS_LIMIT is in force. The DS_BASE write discards it from the chip, which is harmless because
 * it is never read again. */
static void load_registers(Gen *g, int pair, int words)
{
    int i;

    if (words < 16) {
        op(g, OP_DI);
    }
    stashed(g, pair, 4);
    if (words >= 11) {
        /* Install the tuple on the outgoing stacks before replacing their limits. */
        op(g, OP_DUP);
        word_address(g, 8);
        op(g, OP_PAIRSET);
    }
    /* Restoring zero COUNT clears FIRST and KIND, so write those words after it. */
    for (i = 11; i < words; i++) {
        op(g, OP_DUP);
        word_address(g, i);
        op(g, OP_LOAD);
        imm(g, OP_WRCTX, block_codes[i]);
    }
    for (i = 0; i < 6; i++) {
        op(g, OP_DUP);
        word_address(g, load_order[i]);
        op(g, OP_LOAD);
        imm(g, OP_WRCTX, block_codes[load_order[i]]);
    }
}

/* DSP from *load, then the return that pops the new task's resume address. */
static void load_dsp_and_return(Gen *g, int pair, Op ret)
{
    stashed(g, pair, 4);
    op(g, OP_LOAD);
    imm(g, OP_WRCTX, 0);
    op(g, ret);
}

void gen_switch_context(Gen *g, Node *n)
{
    int pair = gen_obj_ref(g, n->obj);
    int body = gen_new_label(g);
    int after = gen_new_label(g);
    int skip = gen_new_label(g);
    int with_ret = gen_new_label(g);
    int words = (int)n->value;

    if (g->loop_stack != NULL) {
        g->loop_stack->raw_native = 1;
    }
    gen_expr(g, n->lhs);
    gen_expr(g, n->rhs);
    ref(g, OP_CALL, body, 0);
    ref(g, OP_JMP, after, 0);
    gen_label(g, body);
    if (words == 16) {
        imm(g, OP_RDCTX, 7);
        op(g, OP_DI);
        ref(g, OP_LIT, pair, 8);
        op(g, OP_STORE);
    }
    ref(g, OP_LIT, pair, 4);
    op(g, OP_STORE);
    ref(g, OP_LIT, pair, 0);
    op(g, OP_STORE);
    save_registers(g, pair, skip, words);
    gen_label(g, skip);
    load_registers(g, pair, words);
    stashed(g, pair, 4);
    word_address(g, 7);
    op(g, OP_LOAD);
    ref(g, OP_JZ, with_ret, 0);
    load_dsp_and_return(g, pair, OP_IRET);
    gen_label(g, with_ret);
    load_dsp_and_return(g, pair, OP_RET);
    gen_label(g, after);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
