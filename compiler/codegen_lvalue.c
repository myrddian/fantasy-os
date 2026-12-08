/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Addresses, loads and stores, assignment and the read-modify-write operators. */

int gen_is_word(const Type *t)
{
    return t->size == 4 && type_is_scalar(t);
}

/* Marks the load or store just generated with how it reaches an object of type t, for the value
 * model (docs/adr/0035-value-model.md). */
static void mark_access(Gen *g, const Type *t)
{
    InsnAccess access = ACCESS_TRACKED;

    if (t->is_volatile & QUAL_DEVICE) {
        access = ACCESS_DEVICE;
    } else if (t->is_volatile) {
        access = ACCESS_FRESH;
    }
    g->im->code[g->im->count - 1].access = (uint8_t)access;
}

void gen_load(Gen *g, const Type *t)
{
    if (g->loop_stack != NULL && t->is_volatile) {
        loop_stack_unsafe_memory(g->loop_stack);
    }
    if (t->kind == TY_BOOL || (t->kind == TY_CHAR && t->is_unsigned)) {
        gen_op(g, OP_LOADB);
    } else if (t->kind == TY_CHAR) {
        gen_op(g, OP_LOADBS);
    } else if (t->kind == TY_SHORT) {
        gen_op(g, t->is_unsigned ? OP_LOADH : OP_LOADHS);
    } else {
        gen_op(g, OP_LOAD);
    }
    mark_access(g, t);
}

/* value addr -> (nothing) */
void gen_store(Gen *g, const Type *t)
{
    if (g->loop_stack != NULL && t->is_volatile) {
        loop_stack_unsafe_memory(g->loop_stack);
    }
    if (t->size == 1) {
        gen_op(g, OP_STOREB);
    } else if (t->size == 2) {
        gen_op(g, OP_STOREH);
    } else {
        gen_op(g, OP_STORE);
    }
    mark_access(g, t);
}

/* Resolve a direct automatic object or a chain of members within it. */
int gen_frame_offset(Gen *g, const Node *n, int32_t *slot)
{
    int32_t offset = 0;

    while (n->kind == ND_MEMBER) {
        offset += n->member->offset;
        n = n->lhs;
    }
    if (n->kind != ND_VAR || !n->obj->is_local) {
        return 0;
    }
    *slot = gen_slot(g, n->obj) + offset;
    return 1;
}

/* Volatile scalar reads and updates stay on the address path, outside the LDL/STL peepholes. */
int gen_frame_word(Gen *g, const Node *n, int32_t *slot)
{
    return gen_is_word(n->type) && !n->type->is_volatile &&
           gen_frame_offset(g, n, slot) && *slot % 4 == 0;
}

static void gen_addr_cond(Gen *g, Node *n)
{
    int els = gen_new_label(g);
    int end = gen_new_label(g);

    gen_branch_false(g, n->cond, els);
    gen_addr(g, n->then);
    gen_jump(g, OP_JMP, end);
    gen_label(g, els);
    gen_addr(g, n->els);
    gen_label(g, end);
}

void gen_addr(Gen *g, Node *n)
{
    switch (n->kind) {
    case ND_VAR:
        if (g->loop_stack != NULL && n->obj->is_device) {
            loop_stack_unsafe_memory(g->loop_stack);
        }
        if (n->obj->is_local) {
            gen_imm(g, OP_LEAL, (uint32_t)gen_slot(g, n->obj));
        } else {
            emit_ref(g->im, OP_LIT, gen_obj_ref(g, n->obj), 0);
        }
        return;
    case ND_DEREF:
        if (g->loop_stack != NULL && g->loop_stack->active >= 0 &&
            !loop_stack_declared_pointer(n->lhs)) {
            loop_stack_unsafe_memory(g->loop_stack);
        }
        gen_expr(g, n->lhs);
        return;
    case ND_MEMBER: {
        int32_t slot;

        if (gen_frame_offset(g, n, &slot)) {
            gen_imm(g, OP_LEAL, (uint32_t)slot);
        } else {
            gen_addr(g, n->lhs);
            gen_add_const(g, (uint32_t)n->member->offset);
        }
        return;
    }
    case ND_COMPOUND_LIT:
        gen_local_init(g, n->obj, n->init);
        gen_imm(g, OP_LEAL, (uint32_t)gen_slot(g, n->obj));
        return;
    case ND_CALL: gen_call(g, n); return;
    case ND_ASSIGN: gen_assign(g, n, 1); return;
    case ND_COND: gen_addr_cond(g, n); return;
    case ND_COMMA:
        gen_discard(g, n->lhs);
        gen_addr(g, n->rhs);
        return;
    case ND_VA_ARG: gen_va_arg(g, n); return;
    default: gen_internal_error(n, "this address"); return;
    }
}

/* A store of fewer than four bytes keeps only the low bytes of its value, so integer
 * conversions to a type at least that wide, and a mask that keeps those bytes, need no code
 * before it. */
static Node *stored_value(Node *value, const Type *target)
{
    uint32_t low = target->size == 1 ? 0xFFu : 0xFFFFu;

    if (target->size >= 4 || target->kind == TY_BOOL) {
        return value;
    }
    for (;;) {
        if (value->kind == ND_CAST && type_is_integer(value->type) &&
            value->type->kind != TY_BOOL && value->type->size >= target->size &&
            type_is_scalar(value->lhs->type)) {
            value = value->lhs;
        } else if (value->kind == ND_BITAND && value->rhs->kind == ND_NUM &&
                   (value->rhs->value & low) == low) {
            value = value->lhs;
        } else {
            return value;
        }
    }
}

void gen_assign(Gen *g, Node *n, int want)
{
    int32_t slot;

    if (type_is_record(n->type)) {
        gen_addr(g, n->lhs);
        gen_copy_value(g, n->rhs, n->type);
        if (!want) {
            gen_op(g, OP_DROP);
        }
        return;
    }
    gen_expr(g, want ? n->rhs : stored_value(n->rhs, n->lhs->type));
    if (want) {
        gen_op(g, OP_DUP);
    }
    if (gen_frame_word(g, n->lhs, &slot)) {
        gen_imm(g, OP_STL, (uint32_t)slot);
        return;
    }
    gen_addr(g, n->lhs);
    gen_store(g, n->lhs->type);
}

/* The operation itself: old value on top, converted to the computation type and back. When
 * the new value is only stored (stored_only), a narrow integer store drops the high bits. */
static void gen_operate(Gen *g, Node *n, int stored_only)
{
    const Type *lt = n->lhs->type;

    gen_convert(g, lt, n->op_type);
    if (!gen_divide_rhs(g, n->binop, n->op_type, n->rhs)) {
        gen_expr(g, n->rhs);
        gen_binop(g, n->binop, n->op_type);
    }
    if (!stored_only || lt->size >= 4 || lt->kind == TY_BOOL || !type_is_integer(n->op_type)) {
        gen_convert(g, n->op_type, lt);
    }
}

/* An address that is a single LIT or LEAL: a static object or an automatic one, or a member of
 * one. Computing it again is cheaper than keeping it under the value with DUP and SWAP. */
static int gen_simple_address(Gen *g, const Node *n)
{
    int32_t slot;

    if (gen_frame_offset(g, n, &slot)) {
        return 1;
    }
    while (n->kind == ND_MEMBER) {
        n = n->lhs;
    }
    return n->kind == ND_VAR && !n->obj->is_local;
}

/* gen_update for an lvalue with a simple address: the value before the address. */
static void gen_update_simple(Gen *g, Node *n, int want)
{
    int post = n->kind == ND_POST_OP;

    gen_addr(g, n->lhs);
    gen_load(g, n->lhs->type);
    if (post && want) {
        gen_op(g, OP_DUP);
    }
    gen_operate(g, n, post || !want);
    if (!post && want) {
        gen_op(g, OP_DUP);
    }
    gen_addr(g, n->lhs);
    gen_store(g, n->lhs->type);
}

/* x op= y, ++x and --x yield the new value; x++ and x-- (ND_POST_OP) the old one. */
void gen_update(Gen *g, Node *n, int want)
{
    int post = n->kind == ND_POST_OP;
    const Type *lt = n->lhs->type;
    int32_t slot;

    if (gen_frame_word(g, n->lhs, &slot)) {
        gen_imm(g, OP_LDL, (uint32_t)slot);
        if (post && want) {
            gen_op(g, OP_DUP);
        }
        gen_operate(g, n, 0);
        if (!post && want) {
            gen_op(g, OP_DUP);
        }
        gen_imm(g, OP_STL, (uint32_t)slot);
        return;
    }
    if (gen_simple_address(g, n->lhs)) {
        gen_update_simple(g, n, want);
        return;
    }
    gen_addr(g, n->lhs);
    gen_op(g, OP_DUP);
    gen_load(g, lt);
    if (post && want) {
        gen_op(g, OP_SWAP);
        gen_op(g, OP_OVER);
    }
    gen_operate(g, n, post || !want);
    if (!post && want) {
        gen_op(g, OP_DUP);
        gen_op(g, OP_ROT);
    } else {
        gen_op(g, OP_SWAP);
    }
    gen_store(g, lt);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
