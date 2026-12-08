/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_gvn.h"

/* The scoped hash table of global value numbering (ssa_gvn.h): open addressing with linear
 * probing. Entries leave in the reverse of the order they came, so clearing a slot never breaks
 * the probe sequence of an entry still in the table: each one probed past it came later and has
 * gone already. */

static int commutes(int code)
{
    return code == OP_ADD || code == OP_AND || code == OP_OR || code == OP_XOR || code == OP_MUL ||
           code == OP_EQ;
}

static uint32_t mix(uint32_t h, uint32_t v)
{
    return (h ^ v) * 16777619u;
}

/* The leader of operand k of op. */
static int arg(const SsaGvnTable *t, const SsaOp *op, int k)
{
    return op->args[k] >= 0 ? t->leader[op->args[k]] : -1;
}

static uint32_t hash(const SsaGvnTable *t, const SsaOp *op, int state)
{
    uint32_t h = 2166136261u;
    int k;

    h = mix(h, (uint32_t)op->code);
    h = mix(h, op->imm);
    h = mix(h, (uint32_t)op->kind);
    h = mix(h, (uint32_t)op->ref);
    h = mix(h, op->access);
    h = mix(h, (uint32_t)state);
    if (commutes(op->code) && op->nargs == 2) {
        int a = arg(t, op, 0);
        int b = arg(t, op, 1);

        h = mix(h, (uint32_t)(a < b ? a : b));
        return mix(h, (uint32_t)(a < b ? b : a));
    }
    for (k = 0; k < op->nargs; k++) {
        h = mix(h, (uint32_t)arg(t, op, k));
    }
    return h;
}

static int same(const SsaGvnTable *t, const SsaOp *x, const SsaOp *y)
{
    int k;

    if (x->code != y->code || x->imm != y->imm || x->kind != y->kind || x->ref != y->ref ||
        x->access != y->access || x->nargs != y->nargs) {
        return 0;
    }
    if (commutes(x->code) && x->nargs == 2 && arg(t, x, 0) == arg(t, y, 1) &&
        arg(t, x, 1) == arg(t, y, 0)) {
        return 1;
    }
    for (k = 0; k < x->nargs; k++) {
        if (arg(t, x, k) != arg(t, y, k)) {
            return 0;
        }
    }
    return 1;
}

void ssa_gvn_table_init(SsaGvnTable *t, SsaFunc *f, const int *leader)
{
    uint32_t size = 16;
    uint32_t i;

    while (size < 2u * (uint32_t)f->nops + 2u) {
        size *= 2u;
    }
    t->f = f;
    t->leader = leader;
    t->value = arena_alloc(&f->arena, sizeof *t->value * size);
    t->state = arena_alloc(&f->arena, sizeof *t->state * size);
    t->undo = arena_alloc(&f->arena, sizeof *t->undo * ((size_t)f->nops + 1));
    t->mask = size - 1u;
    t->nundo = 0;
    for (i = 0; i < size; i++) {
        t->value[i] = -1;
    }
}

int ssa_gvn_table_find(SsaGvnTable *t, int id, int state)
{
    const SsaOp *op = &t->f->ops[id];
    uint32_t slot = hash(t, op, state) & t->mask;

    while (t->value[slot] >= 0) {
        if (t->state[slot] == state && same(t, &t->f->ops[t->value[slot]], op)) {
            return t->value[slot];
        }
        slot = (slot + 1u) & t->mask;
    }
    t->value[slot] = id;
    t->state[slot] = state;
    t->undo[t->nundo++] = (int)slot;
    return -1;
}

void ssa_gvn_table_pop(SsaGvnTable *t, int mark)
{
    while (t->nundo > mark) {
        t->value[t->undo[--t->nundo]] = -1;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
