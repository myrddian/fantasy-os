/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_locals.h"

/* The function with its chosen slots on the data stack. Bottom-up, the stack then holds the
 * parameters that stayed where the caller pushed them, the other chosen locals, opened by their
 * first store or with LIT 0 (stack_locals_open.c), and the expression temporaries above them. A slot at position p is
 * at depth L - 1 - p + t below a top with t temporaries, so LDL becomes PICK and STL becomes PUT
 * of that depth. A return stores its result over the bottom slot and drops the others; when the
 * function has a shared cleanup, the other returns jump to the one at its last return, whose
 * depth is the same. When no frame access is left, ENTER and LEAVE go too. Unreachable entries
 * are dropped. */

static int reachable(const StackFunction *f, int i)
{
    return f->depth[i - f->begin] >= 0;
}

/* The prologue STL at i pops a parameter that stays on the stack. */
static int kept_param(const StackFunction *f, int i)
{
    return i > f->begin && i <= f->begin + f->arg_words && f->begin + f->arg_words - i < f->params;
}

static int needs_frame(const StackFunction *f)
{
    const Insn *code = f->image->code;
    int i;

    for (i = f->begin + 1; i < f->end; i++) {
        const Insn *in = &code[i];

        if (reachable(f, i) && (in->op == OP_LDL || in->op == OP_STL || in->op == OP_LEAL) &&
            stack_locals_slot(f, in) == NULL) {
            return 1;
        }
    }
    return 0;
}

int stack_locals_returns(const StackFunction *f, int *last)
{
    int count = 0;
    int i;

    for (i = f->begin + 1; i < f->end; i++) {
        if (f->image->code[i].op == OP_LEAVE && reachable(f, i)) {
            *last = i;
            count++;
        }
    }
    return count;
}

int stack_locals_room(const StackFunction *f)
{
    const Insn *code = f->image->code;
    int room = f->end - f->begin + f->locals + 1;
    int i;

    for (i = f->begin; i < f->end; i++) {
        if (code[i].op == OP_LEAVE) {
            room += f->locals;
        }
    }
    return room;
}

static Insn plain(Op op, OperandKind kind, uint32_t imm)
{
    Insn in = {0};

    in.op = op;
    in.kind = kind;
    in.imm = imm;
    in.ref = -1;
    return in;
}

static Insn access(const Insn *in, const StackSlot *slot, int open, int depth)
{
    uint32_t n = (uint32_t)(open - 1 - slot->position + depth);

    if (in->op == OP_STL) {
        return plain(OP_PUT, OPND_IMM, n);
    }
    if (n <= 1u) {
        return plain(n == 0 ? OP_DUP : OP_OVER, OPND_NONE, 0);
    }
    return plain(OP_PICK, OPND_IMM, n);
}

/* The result, if any, over the bottom slot, then the others dropped. */
static int cleanup(const StackFunction *f, Insn *out)
{
    int n = 0;
    int k;

    if (f->result_words != 0) {
        out[n++] = plain(OP_PUT, OPND_IMM, (uint32_t)f->locals);
    }
    for (k = f->result_words; k < f->locals; k++) {
        out[n++] = plain(OP_DROP, OPND_NONE, 0);
    }
    return n;
}

int stack_locals_rewrite(const StackFunction *f, Insn *out)
{
    const Insn *code = f->image->code;
    int frame = needs_frame(f);
    int open = f->params; /* the slots on the stack so far */
    int n = 0;
    int i;

    if (frame || f->keep_frame) {
        out[n] = code[f->begin];
        if (!frame) {
            out[n].imm = 0;
        }
        n++;
    }
    for (i = f->begin + 1; i < f->end; i++) {
        const Insn *in = &code[i];
        const StackSlot *slot = stack_locals_slot(f, in);

        if (i == f->open_at) {
            for (; open < f->locals; open++) {
                out[n++] = plain(OP_LIT, OPND_IMM, 0);
            }
        }
        if ((!reachable(f, i) && in->op != OP_LABEL && in->op != OP_WORD) || kept_param(f, i)) {
            continue;
        }
        if (slot != NULL && slot->opens == i) {
            open++; /* the value stays as the slot */
        } else if (slot != NULL) {
            out[n++] = access(in, slot, open, f->depth[i - f->begin]);
        } else if (in->op == OP_LEAVE && f->cleanup >= 0 && i != f->last_return) {
            out[n] = plain(OP_JMP, OPND_REF, 0);
            out[n++].ref = f->cleanup;
            i++; /* the RET */
        } else if (in->op == OP_LEAVE) {
            if (f->cleanup >= 0) {
                out[n] = plain(OP_LABEL, OPND_NONE, 0);
                out[n++].ref = f->cleanup;
            }
            n += cleanup(f, out + n);
            if (frame || f->keep_frame) {
                out[n++] = *in;
            }
        } else {
            out[n++] = *in;
        }
    }
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
