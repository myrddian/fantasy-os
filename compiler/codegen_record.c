/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Records (structs and unions) in memory and on the data stack
 * (spec/abi/c-calling-v1.md#records-in-memory). */

#define MAX_UNROLLED 8

/* dst src -> dst, copying a record of type t in units of its alignment, capped at 4. */
static void gen_copy(Gen *g, const Type *t)
{
    uint32_t unit = t->align >= 4 ? 4u : 1u;
    uint32_t count = (uint32_t)t->size / unit;
    uint32_t k;

    if (count > MAX_UNROLLED) {
        gen_imm(g, OP_LIT, (uint32_t)t->size);
        gen_jump(g, OP_CALL, gen_helper(g, unit == 4 ? HELPER_COPY4 : HELPER_COPY1));
        gen_set_effect(g, g->im->count - 1, 3, 1); /* dst src n -> dst */
        return;
    }
    for (k = 0; k < count; k++) {
        gen_op(g, OP_DUP);
        gen_add_const(g, k * unit);
        gen_op(g, unit == 4 ? OP_LOAD : OP_LOADB);
        gen_imm(g, OP_PICK, 2);
        gen_add_const(g, k * unit);
        gen_op(g, unit == 4 ? OP_STORE : OP_STOREB);
    }
    gen_op(g, OP_DROP);
}

static int record_slot(Gen *g, const Node *value, int32_t *slot)
{
    const Type *type = value->type;

    return type->align >= 4 && type->size <= 4 * MAX_UNROLLED &&
           gen_frame_offset(g, value, slot) && *slot % 4 == 0 && !type_has_volatile_storage(type);
}

/* dst -> dst. Fixed frame reads avoid keeping a second address on the data stack. */
void gen_copy_value(Gen *g, Node *source, const Type *t)
{
    int32_t slot;
    uint32_t k;

    if (t->align < 4 || !record_slot(g, source, &slot) || type_has_volatile_storage(t)) {
        gen_addr(g, source);
        gen_copy(g, t);
        return;
    }
    for (k = 0; k < (uint32_t)t->size; k += 4u) {
        gen_imm(g, OP_LDL, (uint32_t)slot + k);
        gen_op(g, OP_OVER);
        gen_add_const(g, k);
        gen_op(g, OP_STORE);
    }
}

/* Clears a whole frame slot, padding included, in words. */
void gen_zero_slot(Gen *g, int32_t slot, int size)
{
    uint32_t bytes = ((uint32_t)size + 3u) & ~3u;
    uint32_t k;

    if (bytes / 4u > MAX_UNROLLED) {
        gen_imm(g, OP_LEAL, (uint32_t)slot);
        gen_imm(g, OP_LIT, bytes);
        gen_jump(g, OP_CALL, gen_helper(g, HELPER_ZERO4));
        gen_set_effect(g, g->im->count - 1, 2, 0); /* dst n -> */
        return;
    }
    for (k = 0; k < bytes; k += 4u) {
        gen_imm(g, OP_LIT, 0);
        gen_imm(g, OP_STL, (uint32_t)slot + k);
    }
}

/* Pushes the words of record value n, word 0 first, and returns their count. A record aligned
 * below 4 is first copied to a word-aligned temporary in the frame. */
int gen_push_record(Gen *g, Node *n)
{
    const Type *t = n->type;
    uint32_t words = ((uint32_t)t->size + 3u) / 4u;
    uint32_t k;

    int32_t slot;

    if (record_slot(g, n, &slot)) {
        for (k = 0; k < words; k++) {
            gen_imm(g, OP_LDL, (uint32_t)slot + 4u * k);
        }
        return (int)words;
    }
    gen_addr(g, n);
    if (t->align < 4) {
        gen_imm(g, OP_LEAL, (uint32_t)gen_frame_alloc(g, t->size));
        gen_op(g, OP_SWAP);
        gen_copy(g, t);
    }
    for (k = 0; k < words; k++) {
        if (k + 1u < words) {
            gen_op(g, OP_DUP);
        }
        gen_add_const(g, 4u * k);
        gen_op(g, OP_LOAD);
        if (k + 1u < words) {
            gen_op(g, OP_SWAP);
        }
    }
    return (int)words;
}

/* Pops the words of a record of size bytes into the frame slot, last word first. */
void gen_pop_record(Gen *g, int32_t slot, int size)
{
    uint32_t words = ((uint32_t)size + 3u) / 4u;

    while (words > 0) {
        words--;
        gen_imm(g, OP_STL, (uint32_t)slot + 4u * words);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
