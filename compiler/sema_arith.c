/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Unary and binary operators (C99 6.5.3.3, 6.5.5 to 6.5.14). Operands are converted to a
 * common type, and pointer arithmetic is scaled by the size of the pointed-to type. */

static Node *binop(Parser *ps, NodeKind kind, Type *t, Node *lhs, Node *rhs, const Token *tok)
{
    Node *n = node_new(ps->arena, kind, tok);

    n->type = t;
    n->lhs = lhs;
    n->rhs = rhs;
    return n;
}

static Node *invalid(Parser *ps, const Token *tok)
{
    ps_error(ps, tok, "invalid operands to binary '%s'", tok->text);
    return sema_error_node(ps, tok);
}

static Node *arith(Parser *ps, NodeKind kind, Node *lhs, Node *rhs, const Token *tok)
{
    Type *t;

    if (!type_is_integer(lhs->type) || !type_is_integer(rhs->type)) {
        return invalid(ps, tok);
    }
    t = type_common(lhs->type, rhs->type);
    return binop(ps, kind, t, sema_cast_to(ps, lhs, t), sema_cast_to(ps, rhs, t), tok);
}

static int object_pointer(Parser *ps, const Type *t, const Token *tok)
{
    if (!type_is_complete(t->base)) {
        ps_error(ps, tok, "arithmetic on a pointer to an incomplete type");
        return 0;
    }
    return 1;
}

/* An integer scaled to bytes for adding to a pointer to an object of the given size. */
static Node *scaled(Parser *ps, Node *index, int size, const Token *tok)
{
    index = sema_cast_to(ps, sema_promote(ps, index), ty_int);
    if (size == 1) {
        return index;
    }
    return binop(ps, ND_MUL, ty_int, index, node_num(ps->arena, (uint32_t)size, ty_int, tok), tok);
}

static Node *pointer_offset(Parser *ps, NodeKind kind, Node *ptr, Node *index, const Token *tok)
{
    if (!object_pointer(ps, ptr->type, tok)) {
        return sema_error_node(ps, tok);
    }
    return binop(ps, kind, type_unqualified(ptr->type), ptr,
                 scaled(ps, index, ptr->type->base->size, tok), tok);
}

static Node *add(Parser *ps, Node *lhs, Node *rhs, const Token *tok)
{
    if (lhs->type->kind == TY_PTR && type_is_integer(rhs->type)) {
        return pointer_offset(ps, ND_ADD, lhs, rhs, tok);
    }
    if (type_is_integer(lhs->type) && rhs->type->kind == TY_PTR) {
        return pointer_offset(ps, ND_ADD, rhs, lhs, tok);
    }
    return arith(ps, ND_ADD, lhs, rhs, tok);
}

static Node *sub(Parser *ps, Node *lhs, Node *rhs, const Token *tok)
{
    Node *diff;
    int size;

    if (lhs->type->kind == TY_PTR && type_is_integer(rhs->type)) {
        return pointer_offset(ps, ND_SUB, lhs, rhs, tok);
    }
    if (lhs->type->kind != TY_PTR || rhs->type->kind != TY_PTR) {
        return arith(ps, ND_SUB, lhs, rhs, tok);
    }
    if (!type_compatible(type_unqualified(lhs->type->base), type_unqualified(rhs->type->base))) {
        ps_error(ps, tok, "subtraction of incompatible pointer types");
        return sema_error_node(ps, tok);
    }
    if (!object_pointer(ps, lhs->type, tok)) {
        return sema_error_node(ps, tok);
    }
    diff = binop(ps, ND_SUB, TY_PTRDIFF, lhs, rhs, tok);
    size = lhs->type->base->size;
    if (size == 1) {
        return diff;
    }
    return binop(ps, ND_DIV, TY_PTRDIFF, diff, node_num(ps->arena, (uint32_t)size, ty_int, tok),
                 tok);
}

static Node *shift(Parser *ps, NodeKind kind, Node *lhs, Node *rhs, const Token *tok)
{
    if (!type_is_integer(lhs->type) || !type_is_integer(rhs->type)) {
        return invalid(ps, tok);
    }
    lhs = sema_promote(ps, lhs);
    return binop(ps, kind, lhs->type, lhs, sema_promote(ps, rhs), tok);
}

static int pointers_comparable(const Type *a, const Type *b, NodeKind kind)
{
    int is_void = a->base->kind == TY_VOID || b->base->kind == TY_VOID;

    if ((kind == ND_EQ || kind == ND_NE) && is_void) {
        return 1;
    }
    return type_compatible(type_unqualified(a->base), type_unqualified(b->base));
}

static Node *compare(Parser *ps, NodeKind kind, Node *lhs, Node *rhs, const Token *tok)
{
    Type *lt = lhs->type;
    Type *rt = rhs->type;
    Node *n;

    if (type_is_integer(lt) && type_is_integer(rt)) {
        n = arith(ps, kind, lhs, rhs, tok);
        n->type = ty_int;
        return n;
    }
    if (lt->kind == TY_PTR && rt->kind == TY_PTR) {
        if (!pointers_comparable(lt, rt, kind)) {
            ps_error(ps, tok, "comparison of distinct pointer types");
            return sema_error_node(ps, tok);
        }
        return binop(ps, kind, ty_int, lhs, rhs, tok);
    }
    if (kind == ND_EQ || kind == ND_NE) {
        if (lt->kind == TY_PTR && sema_is_null_pointer(rhs)) {
            return binop(ps, kind, ty_int, lhs, sema_cast_to(ps, rhs, lt), tok);
        }
        if (rt->kind == TY_PTR && sema_is_null_pointer(lhs)) {
            return binop(ps, kind, ty_int, sema_cast_to(ps, lhs, rt), rhs, tok);
        }
    }
    if (lt->kind == TY_PTR || rt->kind == TY_PTR) {
        ps_error(ps, tok, "comparison between pointer and integer");
        return sema_error_node(ps, tok);
    }
    return invalid(ps, tok);
}

Node *sema_binary(Parser *ps, NodeKind kind, Node *lhs, Node *rhs, const Token *tok)
{
    if (sema_is_error(lhs) || sema_is_error(rhs)) {
        return sema_error_node(ps, tok);
    }
    lhs = sema_rvalue(ps, lhs);
    rhs = sema_rvalue(ps, rhs);
    switch (kind) {
    case ND_ADD: return add(ps, lhs, rhs, tok);
    case ND_SUB: return sub(ps, lhs, rhs, tok);
    case ND_SHL:
    case ND_SHR: return shift(ps, kind, lhs, rhs, tok);
    case ND_EQ:
    case ND_NE:
    case ND_LT:
    case ND_LE:
    case ND_GT:
    case ND_GE: return compare(ps, kind, lhs, rhs, tok);
    case ND_LOGAND:
    case ND_LOGOR:
        if (!type_is_scalar(lhs->type) || !type_is_scalar(rhs->type)) {
            return invalid(ps, tok);
        }
        return binop(ps, kind, ty_int, lhs, rhs, tok);
    default: return arith(ps, kind, lhs, rhs, tok);
    }
}

/* kind is ND_NEG, ND_BITNOT, ND_NOT, or ND_CAST for unary plus. */
Node *sema_unary(Parser *ps, NodeKind kind, Node *operand, const Token *tok)
{
    Node *n;

    operand = sema_rvalue(ps, operand);
    if (sema_is_error(operand)) {
        return operand;
    }
    if (kind == ND_NOT) {
        if (!type_is_scalar(operand->type)) {
            ps_error(ps, tok, "invalid argument type to unary '!'");
            return sema_error_node(ps, tok);
        }
        return binop(ps, ND_NOT, ty_int, operand, NULL, tok);
    }
    if (!type_is_integer(operand->type)) {
        ps_error(ps, tok, "invalid argument type to unary '%s'", tok->text);
        return sema_error_node(ps, tok);
    }
    n = sema_promote(ps, operand);
    if (kind == ND_CAST && n != operand) {
        return n;
    }
    return binop(ps, kind, n->type, n, NULL, tok);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
