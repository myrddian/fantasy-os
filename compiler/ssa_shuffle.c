/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"
#include "stack_locals.h"

/* Work on the checked emission buffer before it is spliced into the image. Only adjacent
 * generated entries can match; labels, table data and pinned instructions are boundaries. */
static int copy_index(const Insn *in)
{
    if (in->op == OP_DUP || in->op == OP_OVER) {
        return in->op == OP_DUP ? 0 : 1;
    }
    return in->op == OP_PICK && in->kind == OPND_IMM && in->imm <= STACK_LOCALS_NEAR
               ? (int)in->imm : -1;
}

static int exchange(const Insn *in)
{
    return in->op == OP_SWAP || (in->op == OP_XCH && in->kind == OPND_IMM && in->imm == 1);
}

static Op reversed(Op op)
{
    switch (op) {
    case OP_LT: return OP_GT;
    case OP_GT: return OP_LT;
    case OP_ADD: case OP_MUL: case OP_AND: case OP_OR: case OP_XOR: case OP_EQ: return op;
    default: return OP_LABEL;
    }
}

/* DUP; LIT k; ADD; PUT 1 updates the original top word. With an immediate addend the
 * same addition can consume that word directly, without opening a second copy of it. */
static int add_in_place(const Insn *ops, const Insn *put)
{
    return put->op == OP_PUT && put->kind == OPND_IMM && put->imm == 1 &&
           ops[0].op == OP_DUP && ops[1].op == OP_LIT && ops[1].kind == OPND_IMM &&
           ops[2].op == OP_ADD && !ops[0].fixed && !ops[1].fixed && !ops[2].fixed &&
           !put->fixed && !ops[0].effect && !ops[1].effect && !ops[2].effect && !put->effect;
}

int ssa_shuffle(Insn *code, int count)
{
    int out = 0;
    int i;

    for (i = 0; i < count; i++) {
        Insn in = code[i];
        int consumed = 0;

        if (out >= 3 && add_in_place(&code[out - 3], &in)) {
            code[out - 3] = code[out - 2];
            code[out - 2] = code[out - 1];
            out--;
            continue;
        }
        while (out > 0 && !in.fixed && !code[out - 1].fixed) {
            const Insn *before = &code[out - 1];
            int depth = copy_index(before);
            Op op = reversed(in.op);

            if (depth >= 0 && (in.op == OP_DROP ||
                (in.op == OP_PUT && in.kind == OPND_IMM && in.imm <= STACK_LOCALS_NEAR &&
                 in.imm == (uint32_t)depth + 1u))) {
                out--;
                consumed = 1;
                break;
            }
            if (exchange(before) && op != OP_LABEL) {
                in.op = op;
                out--;
                continue;
            }
            break;
        }
        if (!consumed) {
            code[out++] = in;
        }
    }
    return out;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
