/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Assignment, compound assignment, increment and decrement, ?: and the comma operator
 * (C99 6.5.2.4, 6.5.3.1, 6.5.15 to 6.5.17). */

static int has_const_member(const Type *t)
{
    const Member *m;

    while (t->kind == TY_ARRAY) {
        t = t->base;
    }
    if (t->is_const) {
        return 1;
    }
    if (!type_is_record(t)) {
        return 0;
    }
    for (m = t->fields; m != NULL; m = m->next) {
        if (has_const_member(m->type)) {
            return 1;
        }
    }
    return 0;
}

/* Checks that n is a modifiable lvalue (6.3.2.1p1). verb is "assign to" or "modify". */
int sema_check_modifiable(Parser *ps, Node *n, const Token *tok, const char *verb)
{
    if (!node_is_lvalue(n)) {
        ps_error(ps, tok, "expression is not assignable");
        return 0;
    }
    if (n->type->kind == TY_ARRAY) {
        ps_error(ps, tok, "array type is not assignable");
        return 0;
    }
    if (!type_is_complete(n->type)) {
        ps_error(ps, tok, "incomplete type is not assignable");
        return 0;
    }
    if (has_const_member(n->type)) {
        if (n->kind == ND_VAR && n->obj->name != NULL) {
            ps_error(ps, tok, "cannot %s read-only variable '%s'", verb, n->obj->name);
        } else {
            ps_error(ps, tok, "cannot %s read-only location", verb);
        }
        return 0;
    }
    return 1;
}

static Node *assignment(Parser *ps, NodeKind kind, Type *t, Node *lhs, Node *rhs,
                        const Token *tok)
{
    Node *n = node_new(ps->arena, kind, tok);

    n->type = t;
    n->lhs = lhs;
    n->rhs = rhs;
    return n;
}

Node *sema_assign(Parser *ps, Node *lhs, Node *rhs, const Token *tok)
{
    if (sema_is_error(lhs) || sema_is_error(rhs)) {
        return sema_error_node(ps, tok);
    }
    if (!sema_check_modifiable(ps, lhs, tok, "assign to")) {
        return sema_error_node(ps, tok);
    }
    rhs = sema_convert_assign(ps, lhs->type, rhs, tok, "assignment");
    if (sema_is_error(rhs)) {
        return rhs;
    }
    return assignment(ps, ND_ASSIGN, type_unqualified(lhs->type), lhs, rhs, tok);
}

/* x op= y, ++x, --x (kind ND_ASSIGN_OP) and x++, x-- (kind ND_POST_OP). The operation is
 * done in op_type and the result converted back to the type of x. */
Node *sema_assign_op(Parser *ps, NodeKind kind, NodeKind binop, Node *lhs, Node *rhs,
                     const Token *tok)
{
    int is_step = token_is(tok, "++") || token_is(tok, "--");
    Type *lt;
    Type *op_type;
    Node *n;

    if (sema_is_error(lhs) || sema_is_error(rhs)) {
        return sema_error_node(ps, tok);
    }
    if (!sema_check_modifiable(ps, lhs, tok, is_step ? "modify" : "assign to")) {
        return sema_error_node(ps, tok);
    }
    rhs = sema_rvalue(ps, rhs);
    lt = type_unqualified(lhs->type);
    if (lt->kind == TY_PTR && (binop == ND_ADD || binop == ND_SUB) && type_is_integer(rhs->type)) {
        if (!type_is_complete(lt->base)) {
            ps_error(ps, tok, "arithmetic on a pointer to an incomplete type");
            return sema_error_node(ps, tok);
        }
        op_type = lt;
        rhs = sema_cast_to(ps, sema_promote(ps, rhs), ty_int);
        if (lt->base->size != 1) {
            rhs = assignment(ps, ND_MUL, ty_int, rhs,
                             node_num(ps->arena, (uint32_t)lt->base->size, ty_int, tok), tok);
        }
    } else if (!type_is_integer(lt) || !type_is_integer(rhs->type)) {
        ps_error(ps, tok, "invalid operands to '%s'", tok->text);
        return sema_error_node(ps, tok);
    } else if (binop == ND_SHL || binop == ND_SHR) {
        op_type = type_promote(lt);
        rhs = sema_promote(ps, rhs);
    } else {
        op_type = type_common(lt, rhs->type);
        rhs = sema_cast_to(ps, rhs, op_type);
    }
    n = assignment(ps, kind, lt, lhs, rhs, tok);
    n->binop = binop;
    n->op_type = op_type;
    return n;
}

static Type *pointer_result(Parser *ps, Type *a, Type *b)
{
    Type *base = a->base->kind == TY_VOID ? a->base : b->base;
    int is_const = a->base->is_const || b->base->is_const;
    int is_volatile = a->base->is_volatile | b->base->is_volatile;

    if (a->base->kind != TY_VOID && b->base->kind != TY_VOID &&
        !type_compatible(type_unqualified(a->base), type_unqualified(b->base))) {
        return NULL;
    }
    base = type_qualify(ps->arena, type_unqualified(base), is_const, is_volatile);
    return type_pointer(ps->arena, base);
}

static Type *conditional_type(Parser *ps, Node **a, Node **b)
{
    Type *ta = (*a)->type;
    Type *tb = (*b)->type;

    if (type_is_integer(ta) && type_is_integer(tb)) {
        return type_common(ta, tb);
    }
    if (ta->kind == TY_VOID && tb->kind == TY_VOID) {
        return ty_void;
    }
    if (type_same_record(ta, tb)) {
        return type_unqualified(ta);
    }
    if (ta->kind == TY_PTR && sema_is_null_pointer(*b)) {
        return type_unqualified(ta);
    }
    if (tb->kind == TY_PTR && sema_is_null_pointer(*a)) {
        return type_unqualified(tb);
    }
    if (ta->kind == TY_PTR && tb->kind == TY_PTR) {
        return pointer_result(ps, ta, tb);
    }
    return NULL;
}

Node *sema_conditional(Parser *ps, Node *c, Node *a, Node *b, const Token *tok)
{
    Node *n;
    Type *t;

    if (sema_is_error(c) || sema_is_error(a) || sema_is_error(b)) {
        return sema_error_node(ps, tok);
    }
    c = sema_condition(ps, c, "conditional operator");
    a = sema_rvalue(ps, a);
    b = sema_rvalue(ps, b);
    t = conditional_type(ps, &a, &b);
    if (t == NULL) {
        ps_error(ps, tok, "incompatible operand types in conditional expression");
        return sema_error_node(ps, tok);
    }
    n = node_new(ps->arena, ND_COND, tok);
    n->type = t;
    n->cond = c;
    n->then = t->kind == TY_VOID ? a : sema_cast_to(ps, a, t);
    n->els = t->kind == TY_VOID ? b : sema_cast_to(ps, b, t);
    return n;
}

Node *sema_comma(Parser *ps, Node *lhs, Node *rhs, const Token *tok)
{
    Node *n;

    if (sema_is_error(lhs) || sema_is_error(rhs)) {
        return sema_error_node(ps, tok);
    }
    lhs = sema_rvalue(ps, lhs);
    rhs = sema_rvalue(ps, rhs);
    n = assignment(ps, ND_COMMA, rhs->type, lhs, rhs, tok);
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
