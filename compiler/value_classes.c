/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "value_state.h"

/* The storage classes and their kill rules (docs/adr/0035-value-model.md#storage-classes).
 *
 * An address is a symbol plus an offset (LIT of a reference), a frame offset (LEAL), either of
 * those with an integer added or subtracted, or anything else. An address formed from a symbol
 * stays inside that symbol's object, as C 6.5.6 requires of pointer arithmetic, and one formed
 * from a frame offset stays in the frame. A load through it is a frame, global or pointer value.
 *
 *   a store to a symbol      kills that symbol's loads that may overlap it, and pointer loads
 *   a store to the frame     kills frame loads that may overlap it, and pointer loads
 *   a store through anything else, a call, an unmodelled effect or a fresh or device access
 *                            kills every memory value
 *
 * A local whose address is never formed changes only by its own STL, which gives it a new
 * version (value_state.c), and constants and addresses never go stale. */

static int is_constant(const Value *v)
{
    return v->cls == VALUE_CONSTANT;
}

/* Memory value v is valid on this path: a value taken up again after no path killed it was not. */
static void record_memory(Scan *s, int index)
{
    s->values[index].valid = 1;
    s->memory[s->memory_count++] = index;
}

/* A kill on this path ends the value everywhere: no path may take it up again. */
static void kill_value(Value *v)
{
    v->valid = 0;
    v->dead = 1;
    v->avail = 0;
}

/* The address facts of base plus or minus the constant other, or of an unknown offset. */
static void offset_address(Value *v, const Value *base, const Value *other, int negate)
{
    v->base = base->base;
    v->target = base->target;
    v->known = base->known && is_constant(other);
    v->offset = 0;
    if (v->known) { /* wraps like the target's 32-bit address arithmetic */
        v->offset = (int32_t)((uint32_t)base->offset + (negate ? 0u - other->imm : other->imm));
    }
    v->cls = is_constant(other) && base->cls == VALUE_ADDRESS ? VALUE_ADDRESS : VALUE_COMPUTED;
}

static void classify_sum(Scan *s, Value *v, int negate)
{
    const Value *x = &s->values[v->a];
    const Value *y = &s->values[v->b];

    if (x->base != BASE_NONE && y->base == BASE_NONE) {
        offset_address(v, x, y, negate);
    } else if (!negate && y->base != BASE_NONE && x->base == BASE_NONE) {
        offset_address(v, y, x, 0);
    }
}

void value_classify(Scan *s, int index, const Insn *in)
{
    Value *v = &s->values[index];

    if (in->op == OP_LIT && in->kind == OPND_REF) {
        v->cls = VALUE_ADDRESS;
        v->base = BASE_SYMBOL;
        v->target = in->ref;
        v->known = 1;
        v->offset = (int32_t)in->imm;
    } else if (in->op == OP_LIT) {
        v->cls = VALUE_CONSTANT;
    } else if (in->op == OP_LEAL) {
        v->cls = VALUE_ADDRESS;
        v->base = BASE_FRAME;
        v->known = 1;
        v->offset = (int32_t)in->imm;
    } else if (in->op == OP_LDL && value_aliased(s, in->imm)) {
        if (v->width == 0) {
            v->cls = VALUE_FRAME;
            v->base = BASE_FRAME;
            v->known = 1;
            v->offset = (int32_t)in->imm;
            v->width = 4;
            record_memory(s, index);
        } else if (!v->valid) {
            record_memory(s, index); /* taken up again */
        }
    } else if (in->op == OP_LDL) {
        v->cls = VALUE_LOCAL;
    } else if (in->op == OP_ADD || in->op == OP_SUB) {
        classify_sum(s, v, in->op == OP_SUB);
    }
}

void value_classify_load(Scan *s, int index, int addr, int width)
{
    Value *v = &s->values[index];
    const Value *a = &s->values[addr];

    if (v->width != 0) {
        if (!v->valid) {
            record_memory(s, index); /* taken up again */
        }
        return;
    }
    v->cls = VALUE_POINTER;
    if (a->base == BASE_SYMBOL) {
        v->cls = VALUE_GLOBAL;
    } else if (a->base == BASE_FRAME) {
        v->cls = VALUE_FRAME;
    }
    v->base = a->base;
    v->target = a->target;
    v->known = a->known;
    v->offset = a->offset;
    v->width = (uint8_t)width;
    record_memory(s, index);
}

/* Whether memory value v may overlap width bytes at the store's address facts. */
static int overlaps(const Value *v, const Value *store, int width)
{
    if (v->cls == VALUE_POINTER || store->base == BASE_NONE) {
        return 1;
    }
    if (v->base != store->base || (v->base == BASE_SYMBOL && v->target != store->target)) {
        return 0;
    }
    if (!v->known || !store->known) {
        return 1;
    }
    return v->offset < store->offset + width && store->offset < v->offset + v->width;
}

static void kill_overlapping(Scan *s, const Value *store, int width)
{
    int kept = 0;
    int k;

    for (k = 0; k < s->memory_count; k++) {
        Value *v = &s->values[s->memory[k]];

        if (overlaps(v, store, width)) {
            kill_value(v);
        } else {
            s->memory[kept++] = s->memory[k];
        }
    }
    s->memory_count = kept;
}

void value_kill_store(Scan *s, int addr, int width)
{
    kill_overlapping(s, &s->values[addr], width);
}

void value_kill_frame_word(Scan *s, int32_t offset)
{
    Value word = {0};

    word.base = BASE_FRAME;
    word.known = 1;
    word.offset = offset;
    kill_overlapping(s, &word, 4);
}

void value_kill_memory(Scan *s)
{
    int k;

    for (k = 0; k < s->memory_count; k++) {
        kill_value(&s->values[s->memory[k]]);
    }
    s->memory_count = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
