/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Address-of, indirection, members, subscripts and sizeof (C99 6.5.2.1, 6.5.2.3, 6.5.3.2,
 * 6.5.3.4). */

static Node *unary_node(Parser *ps, NodeKind kind, Type *t, Node *operand, const Token *tok)
{
    Node *n = node_new(ps->arena, kind, tok);

    n->type = t;
    n->lhs = operand;
    return n;
}

Node *sema_addr(Parser *ps, Node *n, const Token *tok)
{
    if (sema_is_error(n)) {
        return n;
    }
    if (n->type->kind != TY_FUNC && !node_is_lvalue(n)) {
        ps_error(ps, tok, "cannot take the address of an rvalue");
        return sema_error_node(ps, tok);
    }
    return unary_node(ps, ND_ADDR, type_pointer(ps->arena, n->type), n, tok);
}

/* *p. Dereferencing a function pointer gives a function designator, which decays back. *p
 * for a void * is valid (C99 6.5.3.2) and has type void: it can be cast to void or have its
 * address taken, and every use of it as a value is rejected where the value is needed. */
Node *sema_deref(Parser *ps, Node *n, const Token *tok)
{
    n = sema_rvalue(ps, n);
    if (sema_is_error(n)) {
        return n;
    }
    if (n->type->kind != TY_PTR) {
        ps_error(ps, tok, "indirection requires pointer operand");
        return sema_error_node(ps, tok);
    }
    return unary_node(ps, ND_DEREF, n->type->base, n, tok);
}

static Member *find_member(Type *t, const char *name)
{
    Member *m;

    for (m = t->fields; m != NULL; m = m->next) {
        if (strcmp(m->name, name) == 0) {
            return m;
        }
    }
    return NULL;
}

static Node *member_error(Parser *ps, Type *t, const Token *at, const Token *name)
{
    char text[80] = "";

    type_describe(t, text, (int)sizeof text);
    if (name == NULL) {
        ps_error(ps, at, "member access into incomplete type '%s'", text);
    } else {
        ps_error(ps, at, "no member named '%s' in '%s'", name->text, text);
    }
    return sema_error_node(ps, at);
}

/* s.m, or p->m when arrow is set; op is the '.' or '->' token. */
Node *sema_member(Parser *ps, Node *n, const Token *op, const Token *name, int arrow)
{
    Member *m;
    Node *result;

    if (sema_is_error(n)) {
        return n;
    }
    if (arrow) {
        n = sema_rvalue(ps, n);
        if (n->type->kind != TY_PTR || !type_is_record(n->type->base)) {
            ps_error(ps, op, "member reference type is not a pointer to a structure or union");
            return sema_error_node(ps, op);
        }
        n = unary_node(ps, ND_DEREF, n->type->base, n, op);
    } else if (!type_is_record(n->type)) {
        ps_error(ps, op, "member reference base is not a structure or union");
        return sema_error_node(ps, op);
    }
    if (!type_is_complete(n->type)) {
        return member_error(ps, n->type, op, NULL);
    }
    m = find_member(n->type, name->text);
    if (m == NULL) {
        return member_error(ps, n->type, name, name);
    }
    result = unary_node(ps, ND_MEMBER, m->type, n, name);
    result->type = type_qualify(ps->arena, m->type, n->type->is_const, n->type->is_volatile);
    result->member = m;
    return result;
}

/* a[b] is *(a + b), with either operand the pointer. */
Node *sema_subscript(Parser *ps, Node *a, Node *b, const Token *tok)
{
    Node *sum;

    if (sema_is_error(a) || sema_is_error(b)) {
        return sema_error_node(ps, tok);
    }
    a = sema_rvalue(ps, a);
    b = sema_rvalue(ps, b);
    if (a->type->kind != TY_PTR && b->type->kind != TY_PTR) {
        ps_error(ps, tok, "subscripted value is not an array or pointer");
        return sema_error_node(ps, tok);
    }
    if (!type_is_integer(a->type) && !type_is_integer(b->type)) {
        ps_error(ps, tok, "array subscript is not an integer");
        return sema_error_node(ps, tok);
    }
    sum = sema_binary(ps, ND_ADD, a, b, tok);
    return sema_deref(ps, sum, tok);
}

Node *sema_sizeof(Parser *ps, Type *t, const Token *tok)
{
    if (t->kind == TY_FUNC) {
        ps_error(ps, tok, "invalid application of 'sizeof' to a function type");
        return sema_error_node(ps, tok);
    }
    if (!type_is_complete(t)) {
        ps_error(ps, tok, "invalid application of 'sizeof' to an incomplete type");
        return sema_error_node(ps, tok);
    }
    return node_num(ps->arena, (uint32_t)t->size, TY_SIZE, tok);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
