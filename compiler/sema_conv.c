/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Conversions (C99 6.3) and the checks of simple assignment (6.5.16.1) and casts (6.5.4). */

/* The type of a node whose error was already reported. Checks pass such nodes through
 * quietly, so one mistake gives one message. */
static Type error_type[1] = {{TY_INT, 4, 4, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL,
                              NULL}};

Node *sema_error_node(Parser *ps, const Token *tok)
{
    return node_num(ps->arena, 0, error_type, tok);
}

int sema_is_error(const Node *n)
{
    return n != NULL && n->type == error_type;
}

static Node *wrap(Parser *ps, NodeKind kind, Type *t, Node *operand)
{
    Node *n = node_new(ps->arena, kind, operand->tok);

    n->type = t;
    n->lhs = operand;
    return n;
}

/* Array-to-pointer and function-to-pointer conversion (6.3.2.1p3 and p4). */
Node *sema_rvalue(Parser *ps, Node *n)
{
    if (sema_is_error(n)) {
        return n;
    }
    if (n->type->kind == TY_ARRAY) {
        return wrap(ps, ND_ADDR, type_pointer(ps->arena, n->type->base), n);
    }
    if (n->type->kind == TY_FUNC) {
        return wrap(ps, ND_ADDR, type_pointer(ps->arena, n->type), n);
    }
    return n;
}

static int same_representation(Type *a, Type *b)
{
    a = type_unqualified(a);
    b = type_unqualified(b);
    if (a == b) {
        return 1;
    }
    if (type_is_integer(a) && type_is_integer(b)) {
        return a->kind == b->kind && a->is_unsigned == b->is_unsigned;
    }
    return type_same_record(a, b);
}

/* Converts the rvalue n to type to, adding an ND_CAST unless nothing changes. */
Node *sema_cast_to(Parser *ps, Node *n, Type *to)
{
    if (sema_is_error(n) || same_representation(n->type, to)) {
        return n;
    }
    return wrap(ps, ND_CAST, type_unqualified(to), n);
}

Node *sema_promote(Parser *ps, Node *n)
{
    n = sema_rvalue(ps, n);
    if (sema_is_error(n) || !type_is_integer(n->type)) {
        return n;
    }
    return sema_cast_to(ps, n, type_promote(n->type));
}

/* An integer constant expression with value 0, or one cast to void * (6.3.2.3p3). */
int sema_is_null_pointer(Node *n)
{
    int ok = 0;

    if (n->kind == ND_CAST && n->type->kind == TY_PTR && n->type->base->kind == TY_VOID &&
        !n->type->base->is_const && !n->type->base->is_volatile) {
        return sema_is_null_pointer(n->lhs);
    }
    return type_is_integer(n->type) && const_eval(n, &ok) == 0 && ok;
}

/* The tag that made t volatile, the most specific when it has more than one. */
static const char *volatile_name(const Type *t)
{
    if (t->is_volatile & QUAL_DEVICE) {
        return "__device";
    }
    return t->is_volatile & QUAL_SHARED ? "__shared" : "volatile";
}

/* HolyC32 treats U8 * and I8 * (char *) as interchangeable, since its strings are U8 *. */
static int holyc_char_pointers(Parser *ps, const Type *tb, const Type *fb)
{
    return holyc(ps) && tb->kind == TY_CHAR && fb->kind == TY_CHAR;
}

static Node *convert_pointer(Parser *ps, Type *to, Node *rhs, const Token *tok, const char *what)
{
    Type *tb = to->base;
    Type *fb = rhs->type->base;

    if (tb->kind != TY_VOID && fb->kind != TY_VOID &&
        !type_compatible(type_unqualified(tb), type_unqualified(fb)) &&
        !holyc_char_pointers(ps, tb, fb)) {
        ps_error(ps, tok, "incompatible pointer types in %s", what);
        return sema_error_node(ps, tok);
    }
    if ((fb->is_const && !tb->is_const) || (fb->is_volatile && !tb->is_volatile)) {
        ps_error(ps, tok, "%s discards '%s' qualifier", what,
                 fb->is_const && !tb->is_const ? "const" : volatile_name(fb));
        return sema_error_node(ps, tok);
    }
    return sema_cast_to(ps, rhs, to);
}

/* Conversion as if by assignment, used for assignment, initialization, arguments and
 * return. what names the context in messages. */
Node *sema_convert_assign(Parser *ps, Type *to, Node *rhs, const Token *tok, const char *what)
{
    Type *from;

    rhs = sema_rvalue(ps, rhs);
    if (sema_is_error(rhs)) {
        return rhs;
    }
    to = type_unqualified(to);
    from = rhs->type;
    if (type_is_integer(to) && type_is_integer(from)) {
        return sema_cast_to(ps, rhs, to);
    }
    if (to->kind == TY_BOOL && from->kind == TY_PTR) {
        return sema_cast_to(ps, rhs, to);
    }
    if (type_same_record(to, from)) {
        return rhs;
    }
    if (to->kind == TY_PTR && sema_is_null_pointer(rhs)) {
        return sema_cast_to(ps, rhs, to);
    }
    if (to->kind == TY_PTR && from->kind == TY_PTR) {
        return convert_pointer(ps, to, rhs, tok, what);
    }
    if (to->kind == TY_PTR && type_is_integer(from)) {
        ps_error(ps, tok, "incompatible integer to pointer conversion in %s", what);
    } else if (type_is_integer(to) && from->kind == TY_PTR) {
        ps_error(ps, tok, "incompatible pointer to integer conversion in %s", what);
    } else {
        ps_error(ps, tok, "incompatible types in %s", what);
    }
    return sema_error_node(ps, tok);
}

/* An explicit cast always makes a new node, so its result is never an lvalue. */
Node *sema_explicit_cast(Parser *ps, Type *to, Node *n, const Token *tok)
{
    n = sema_rvalue(ps, n);
    if (sema_is_error(n)) {
        return n;
    }
    if (to->kind != TY_VOID) {
        if (!type_is_scalar(to)) {
            ps_error(ps, tok, "cast to a type that is not a scalar");
            return sema_error_node(ps, tok);
        }
        if (!type_is_scalar(n->type)) {
            ps_error(ps, tok, "operand of a cast must have scalar type");
            return sema_error_node(ps, tok);
        }
    }
    n = wrap(ps, ND_CAST, type_unqualified(to), n);
    n->tok = tok;
    return n;
}

/* The controlling expression of if, while, do, for and ?: (6.8.4.1, 6.8.5, 6.5.15). */
Node *sema_condition(Parser *ps, Node *n, const char *what)
{
    n = sema_rvalue(ps, n);
    if (!sema_is_error(n) && !type_is_scalar(n->type)) {
        ps_error(ps, n->tok, "%s condition must have scalar type", what);
        return sema_error_node(ps, n->tok);
    }
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
