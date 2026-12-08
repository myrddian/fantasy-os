/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_locals.h"

/* Which word locals move onto the data stack. A slot qualifies when every reachable access to
 * its four bytes is an LDL or STL of exactly its offset, so its address is never formed. The
 * parameters popped last by the prologue, the bottom of the caller's words, stay where the
 * caller pushed them as long as each one qualifies. The other qualifying locals that the
 * function uses follow, the most used first, weighted by loop depth, up to STACK_LOCALS_MAX
 * slots and as long as every access stays within the near depth. */

int stack_locals_access(const Insn *in, int32_t offset)
{
    if ((in->op != OP_LDL && in->op != OP_STL && in->op != OP_LEAL) ||
        in->imm - (uint32_t)offset >= 4u) {
        return 0;
    }
    return in->op != OP_LEAL && in->imm == (uint32_t)offset ? 1 : -1;
}

static StackSlot *slot_at(StackFunction *f, uint32_t offset)
{
    int s;

    for (s = 0; s < f->slot_count; s++) {
        uint32_t first = (uint32_t)f->slots[s].offset;

        if (offset - first < 4u) {
            return &f->slots[s];
        }
    }
    return NULL;
}

static void count_uses(StackFunction *f)
{
    const Insn *code = f->image->code;
    int i;

    for (i = f->begin + 1; i < f->end; i++) {
        const Insn *in = &code[i];
        StackSlot *slot;

        if (f->depth[i - f->begin] < 0 || (in->op != OP_LDL && in->op != OP_STL && in->op != OP_LEAL)) {
            continue;
        }
        slot = slot_at(f, in->imm);
        if (slot == NULL) {
            continue;
        }
        if (stack_locals_access(in, slot->offset) < 0) {
            slot->ok = 0;
        }
        slot->weight += f->loop[i - f->begin];
    }
}

/* The prologue is one STL per argument word, the top word first. Returns 0 when it is not. */
static int mark_params(StackFunction *f)
{
    const Insn *code = f->image->code;
    int q;

    for (q = 0; q < f->arg_words; q++) {
        const Insn *in = &code[f->begin + f->arg_words - q];

        if (in->op != OP_STL || in->kind != OPND_IMM || in->fixed) {
            return 0;
        }
    }
    f->params = 0;
    for (q = 0; q < f->arg_words; q++) {
        StackSlot *slot = slot_at(f, code[f->begin + f->arg_words - q].imm);

        if (slot != NULL) {
            slot->param = q;
        }
        if (slot != NULL && slot->ok && slot->param == q && f->params == q &&
            code[f->begin + f->arg_words - q].imm == (uint32_t)slot->offset) {
            slot->position = q;
            f->params = q + 1;
        }
    }
    return 1;
}

/* The unchosen local with the highest weight, or NULL. */
static StackSlot *best_local(StackFunction *f)
{
    StackSlot *best = NULL;
    int s;

    for (s = 0; s < f->slot_count; s++) {
        StackSlot *slot = &f->slots[s];

        if (slot->ok && slot->param < 0 && slot->position < 0 && slot->weight > 0 &&
            (best == NULL || slot->weight > best->weight)) {
            best = slot;
        }
    }
    return best;
}

int stack_locals_choose(StackFunction *f)
{
    int s;

    for (s = 0; s < f->slot_count; s++) {
        f->slots[s].ok = 1;
        f->slots[s].param = -1;
        f->slots[s].weight = 0;
        f->slots[s].position = -1;
    }
    count_uses(f);
    if (!mark_params(f) || f->params - 1 + f->peak > STACK_LOCALS_NEAR) {
        return 0;
    }
    f->locals = f->params;
    while (f->locals < STACK_LOCALS_MAX && f->locals + f->peak <= STACK_LOCALS_NEAR) {
        StackSlot *slot = best_local(f);

        if (slot == NULL) {
            break;
        }
        slot->position = f->locals;
        f->locals++;
    }
    return f->locals;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
