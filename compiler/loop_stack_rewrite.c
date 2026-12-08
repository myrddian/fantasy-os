/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

/* A scalar local is identified by its compiler object, and the slot is retained. A proven
 * update is an entire zero-temporary-depth statement with no internal branch target. */
int loop_stack_slot_op(const Insn *in, Op op, uint32_t slot)
{
    return in->op == op && in->kind == OPND_IMM && in->imm == slot;
}

int loop_stack_slot_update(const Insn *code, const LoopStackFlow *flow, int load, uint32_t slot)
{
    return load >= flow->begin && load + 3 < flow->end &&
           flow->depths[load - flow->begin] == 0 && loop_stack_slot_op(&code[load], OP_LDL, slot) &&
           code[load + 1].op == OP_LIT && code[load + 1].kind == OPND_IMM &&
           (code[load + 2].op == OP_ADD || code[load + 2].op == OP_SUB) &&
           loop_stack_slot_op(&code[load + 3], OP_STL, slot);
}

static Insn new_insn(Op op, OperandKind kind, uint32_t imm)
{
    Insn in = {0};

    in.op = op;
    in.kind = kind;
    in.imm = imm;
    in.ref = -1;
    return in;
}

int loop_stack_rewrite(Insn *out, const Image *in, const LoopStackFlow *flow, uint32_t slot)
{
    int i;
    int n = 0;

    out[n++] = new_insn(OP_LDL, OPND_IMM, slot);
    for (i = flow->begin; i < flow->end; i++) {
        const Insn *old = &in->code[i];
        int depth = flow->depths[i - flow->begin];

        if (loop_stack_slot_update(in->code, flow, i, slot)) {
            out[n++] = old[1];
            out[n++] = old[2];
            out[n++] = new_insn(OP_DUP, OPND_NONE, 0);
            out[n++] = old[3];
            i += 3;
        } else if (loop_stack_slot_op(old, OP_LDL, slot) && (depth == 0 || depth == 1)) {
            out[n++] = new_insn(depth == 0 ? OP_DUP : OP_OVER, OPND_NONE, 0);
        } else {
            out[n++] = *old;
        }
    }
    out[n++] = in->code[flow->end];
    out[n++] = new_insn(OP_DROP, OPND_NONE, 0);
    return n;
}

static int same_insn(const Insn *a, const Insn *b)
{
    return a->op == b->op && a->kind == b->kind && a->imm == b->imm &&
           a->ref == b->ref && a->fixed == b->fixed && a->form == b->form;
}

static int new_op(const Insn *in, Op op)
{
    return in->op == op && in->kind == OPND_NONE && in->imm == 0 && in->ref == -1 && !in->fixed;
}

/* Compare the actual proposed stream with the baseline CFG's proven operand depths.
 * Untouched instructions operate only above the live cache. A shallow read duplicates that
 * cache and a verified update replaces it, then writes the same value to its frame home. The
 * labels and transfers are identical, so this invariant holds at every original join. */
int loop_stack_check_rewrite(const Image *in, const LoopStackFlow *flow, uint32_t slot,
                             const Insn *rewritten, int count)
{
    int i;
    int n = 1;
    int replacements = 0;

    if (count < 3 || !loop_stack_slot_op(rewritten, OP_LDL, slot) || rewritten->fixed ||
        rewritten->ref != -1) {
        return 0;
    }
    for (i = flow->begin; i < flow->end && n < count - 2; i++, n++) {
        const Insn *old = &in->code[i];
        int depth = flow->depths[i - flow->begin];
        int same = same_insn(old, &rewritten[n]);

        if (loop_stack_slot_update(in->code, flow, i, slot)) {
            if (n + 3 >= count - 2 || !same_insn(&old[1], &rewritten[n]) ||
                !same_insn(&old[2], &rewritten[n + 1]) || !new_op(&rewritten[n + 2], OP_DUP) ||
                !same_insn(&old[3], &rewritten[n + 3])) {
                return 0;
            }
            replacements++;
            i += 3;
            n += 3;
        } else if (loop_stack_slot_op(old, OP_LDL, slot) && (depth == 0 || depth == 1)) {
            if (!new_op(&rewritten[n], depth == 0 ? OP_DUP : OP_OVER)) {
                return 0;
            }
            replacements++;
        } else if (loop_stack_slot_op(old, OP_STL, slot) || !same) {
            return 0;
        }
    }
    return i == flow->end && replacements > 0 && n == count - 2 &&
           same_insn(&in->code[flow->end], &rewritten[n]) && new_op(&rewritten[n + 1], OP_DROP);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
