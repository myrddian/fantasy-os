/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"
#include "stack_locals.h"

#include <string.h>

/* The instructions step 4's lowering writes (ssa_lower.c and ssa_edges.c): a slot is reached at
 * its depth under the temporaries the emitter counts, a FRAME value at its word below the frame of
 * the function's ENTER. */

static int has_operand(Op op)
{
    return op == OP_LIT || op == OP_PICK || op == OP_PUT || op == OP_XCH || op == OP_LDL ||
           op == OP_STL || op == OP_ENTER || op == OP_JMP || op == OP_JZ;
}

Insn *ssa_emit_next(SsaEmit *e)
{
    if (e->n >= e->cap) {
        e->fault = 1;
        return &e->spare;
    }
    return &e->out[e->n++];
}

Insn *ssa_emit(SsaEmit *e, Op op, uint32_t imm)
{
    Insn *in = ssa_emit_next(e);

    memset(in, 0, sizeof *in);
    in->op = op;
    in->kind = has_operand(op) ? OPND_IMM : OPND_NONE;
    in->imm = imm;
    in->ref = -1;
    in->form = NATIVE_AUTO;
    in->access = ACCESS_UNMARKED;
    return in;
}

Insn ssa_emit_insn(const SsaFunc *f, const SsaOp *op)
{
    Insn in;

    if (op->insn >= 0) {
        return f->im->code[op->insn];
    }
    memset(&in, 0, sizeof in);
    in.op = (Op)op->code;
    in.kind = op->kind;
    in.imm = op->imm;
    in.ref = op->ref;
    in.form = NATIVE_AUTO;
    in.access = op->access;
    return in;
}

uint32_t ssa_emit_depth(SsaEmit *e, int pos)
{
    int n = e->open - 1 - pos + e->t;

    if (pos >= e->open || n < 0 || n > STACK_LOCALS_NEAR) {
        e->far = 1;
    }
    return (uint32_t)n;
}

static uint32_t frame_offset(const SsaEmit *e, int word)
{
    return (uint32_t)-(int32_t)(e->frame + 4u * (uint32_t)(word + 1));
}

void ssa_emit_pick(SsaEmit *e, int pos)
{
    uint32_t n = ssa_emit_depth(e, pos);

    if (n <= 1) {
        ssa_emit(e, n == 0 ? OP_DUP : OP_OVER, 0);
    } else {
        ssa_emit(e, OP_PICK, n);
    }
    e->t++;
}

void ssa_emit_source(SsaEmit *e, int v, int src)
{
    const SsaFunc *f = e->f;

    if (src == SSA_SRC_ZERO) {
        ssa_emit(e, OP_LIT, 0);
        e->t++;
    } else if (src == SSA_SRC_REMAKE) {
        *ssa_emit_next(e) = ssa_emit_insn(f, &f->ops[v]);
        e->t++;
    } else if (src == SSA_SRC_SLOT) {
        ssa_emit_pick(e, e->a->where[v]);
    } else if (src == SSA_SRC_FRAME) {
        ssa_emit(e, OP_LDL, frame_offset(e, e->a->where[v]));
        e->t++;
    } else {
        e->far = 1; /* no home: a value the allocator did not expect */
    }
}

void ssa_emit_load(SsaEmit *e, int v)
{
    ssa_emit_source(e, v, ssa_sched_source(e->f, e->a, v));
}

void ssa_emit_result(SsaEmit *e, int v, int res)
{
    if (res == SSA_RES_SLOT) {
        ssa_emit(e, OP_PUT, ssa_emit_depth(e, e->a->where[v]));
    } else if (res == SSA_RES_FRAME) {
        ssa_emit(e, OP_STL, frame_offset(e, e->a->where[v]));
    } else if (res == SSA_RES_DROP) {
        ssa_emit(e, OP_DROP, 0);
    } else {
        e->far = 1;
    }
    e->t--;
}

void ssa_emit_store(SsaEmit *e, int v)
{
    int res = SSA_RES_NONE;

    if (e->a->home[v] == SSA_HOME_SLOT) {
        res = SSA_RES_SLOT;
    } else if (e->a->home[v] == SSA_HOME_FRAME) {
        res = SSA_RES_FRAME;
    }
    ssa_emit_result(e, v, res);
}

void ssa_emit_exchange(SsaEmit *e, int v)
{
    uint32_t off;

    if (e->a->home[v] == SSA_HOME_SLOT) {
        ssa_emit(e, OP_XCH, ssa_emit_depth(e, e->a->where[v]));
        return;
    }
    off = frame_offset(e, e->a->where[v]);
    ssa_emit(e, OP_LDL, off);
    ssa_emit(e, OP_SWAP, 0);
    ssa_emit(e, OP_STL, off);
}

int ssa_emit_same_home(const SsaEmit *e, int a, int b)
{
    const SsaFunc *f = e->f;
    int home;

    if (a < 0 || b < 0 || a == f->undef || b == f->undef) {
        return 0;
    }
    home = e->a->home[a];
    return (home == SSA_HOME_SLOT || home == SSA_HOME_FRAME) && home == e->a->home[b] &&
           e->a->where[a] == e->a->where[b];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
