/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_locals.h"

/* Where each chosen local comes into being. The function's first statements often initialize
 * locals one at a time, `T *x = e;`: each computes its value from nothing and stores it. When the
 * value lands exactly where the next slot goes, the store can stay out and the value becomes the
 * slot. This takes such statements in order from the end of the prologue, up to the first one
 * that branches, reads or writes a local not yet open, or stores a value in any other way. The
 * locals they open take the next positions; the rest are opened there with LIT 0. */

const StackSlot *stack_locals_slot(const StackFunction *f, const Insn *in)
{
    int s;

    if ((in->op != OP_LDL && in->op != OP_STL) || in->kind != OPND_IMM) {
        return NULL;
    }
    for (s = 0; s < f->slot_count; s++) {
        if (f->slots[s].position >= 0 && (uint32_t)f->slots[s].offset == in->imm) {
            return &f->slots[s];
        }
    }
    return NULL;
}

static int straight(const Insn *in)
{
    return in->op != OP_LABEL && in->op != OP_JMP && in->op != OP_JZ && in->op != OP_JMPI &&
           in->op != OP_LEAVE && in->op != OP_RET && in->op != OP_HALT && in->op != OP_WORD;
}

/* The STL that ends the statement from from, opening a slot, or -1. */
static int opening_store(const StackFunction *f, int from)
{
    const Insn *code = f->image->code;
    int i;

    for (i = from; i < f->end && straight(&code[i]) && f->depth[i - f->begin] >= 0; i++) {
        const StackSlot *slot = stack_locals_slot(f, &code[i]);

        if (slot == NULL || slot->opens >= 0 || slot->position < f->params) {
            continue;
        }
        if (code[i].op != OP_STL || f->depth[i - f->begin] != 1) {
            return -1;
        }
        return i;
    }
    return -1;
}

/* Gives the opened locals the positions above the parameters, in order, then the others. */
static void renumber(StackFunction *f)
{
    int next = f->params + f->lazy;
    int s;

    for (s = 0; s < f->slot_count; s++) {
        StackSlot *slot = &f->slots[s];

        if (slot->position >= f->params && slot->opens < 0) {
            slot->position = next++;
        }
    }
}

void stack_locals_open(StackFunction *f)
{
    int i = f->begin + 1 + f->arg_words;
    int s;

    for (s = 0; s < f->slot_count; s++) {
        f->slots[s].opens = -1;
    }
    f->lazy = 0;
    for (;;) {
        int store = opening_store(f, i);
        StackSlot *slot = NULL;

        for (s = 0; s < f->slot_count && store >= 0; s++) {
            if ((uint32_t)f->slots[s].offset == f->image->code[store].imm) {
                slot = &f->slots[s];
            }
        }
        if (slot == NULL) {
            break;
        }
        slot->opens = store;
        slot->position = f->params + f->lazy;
        f->lazy++;
        i = store + 1;
    }
    f->open_at = i;
    renumber(f);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
