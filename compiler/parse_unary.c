/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Cast and unary expressions, sizeof and compound literals (C99 6.5.2.5, 6.5.3, 6.5.4). */

/* Called after "(type-name)" with the current token at '{'. */
static Node *compound_literal(Parser *ps, Type *t, const Token *tok)
{
    Node *n;
    Obj *obj;

    if (t->kind == TY_FUNC) {
        ps_error(ps, tok, "compound literal has function type");
        t = ty_int;
    }
    if (ps->fn == NULL) {
        obj = obj_static(ps, NULL, t, tok);
        obj->is_defined = 1;
        obj->has_init = 1;
        obj->init = *parse_initializer(ps, &obj->type);
        sema_check_static_init(ps, &obj->init);
        n = node_new(ps->arena, ND_VAR, tok);
        n->obj = obj;
        n->type = obj->type;
        return n;
    }
    obj = obj_local(ps, NULL, t, tok);
    n = node_new(ps->arena, ND_COMPOUND_LIT, tok);
    n->obj = obj;
    n->init = parse_initializer(ps, &obj->type);
    n->type = obj->type;
    return n;
}

static int at_type_in_parens(Parser *ps)
{
    return ps_at(ps, "(") && ps_is_typename(ps, ps->tok->next);
}

Node *parse_cast(Parser *ps)
{
    const Token *tok = ps->tok;
    Type *t;
    Node *n;

    if (!at_type_in_parens(ps)) {
        return parse_unary(ps);
    }
    ps_advance(ps);
    t = parse_type_name(ps);
    ps_expect(ps, ")");
    if (ps_at(ps, "{")) {
        return parse_postfix_tail(ps, compound_literal(ps, t, tok));
    }
    if (!ps_nest(ps, NEST_EXPR)) {
        return sema_error_node(ps, tok);
    }
    n = parse_cast(ps);
    ps_unnest(ps, NEST_EXPR);
    return sema_explicit_cast(ps, t, n, tok);
}

static Node *parse_sizeof(Parser *ps, const Token *tok)
{
    Node *e;

    if (at_type_in_parens(ps)) {
        const Token *open = ps->tok;
        Type *t;

        ps_advance(ps);
        t = parse_type_name(ps);
        ps_expect(ps, ")");
        if (!ps_at(ps, "{")) {
            return sema_sizeof(ps, t, tok);
        }
        ps->in_sizeof++;
        e = parse_postfix_tail(ps, compound_literal(ps, t, open));
        ps->in_sizeof--;
    } else {
        ps->in_sizeof++;
        e = parse_unary(ps);
        ps->in_sizeof--;
    }
    if (sema_is_error(e)) {
        return e;
    }
    return sema_sizeof(ps, e->type, tok);
}

typedef struct UnaryOp {
    const char *punct;
    NodeKind kind;
} UnaryOp;

/* ND_CAST stands for unary plus, which only promotes its operand. */
static const UnaryOp unary_ops[] = {
    {"-", ND_NEG}, {"~", ND_BITNOT}, {"!", ND_NOT}, {"+", ND_CAST}, {NULL, ND_NUM}};

static Node *unary(Parser *ps)
{
    const Token *tok = ps->tok;
    int i;

    if (ps_accept(ps, "++") || ps_accept(ps, "--")) {
        Node *operand = parse_unary(ps);

        return sema_assign_op(ps, ND_ASSIGN_OP, tok->text[0] == '+' ? ND_ADD : ND_SUB, operand,
                              node_num(ps->arena, 1, ty_int, tok), tok);
    }
    if (ps_accept(ps, "&")) {
        ps->addr_target = ps->tok; /* HolyC32: &F names F without calling it */
        return sema_addr(ps, parse_cast(ps), tok);
    }
    if (ps_accept(ps, "*")) {
        return sema_deref(ps, parse_cast(ps), tok);
    }
    for (i = 0; unary_ops[i].punct != NULL; i++) {
        if (ps_accept(ps, unary_ops[i].punct)) {
            return sema_unary(ps, unary_ops[i].kind, parse_cast(ps), tok);
        }
    }
    if (ps_accept_keyword(ps, "sizeof")) {
        return parse_sizeof(ps, tok);
    }
    return parse_postfix(ps);
}

/* Every level of parentheses, unary operators, casts and sizeof passes through here. */
Node *parse_unary(Parser *ps)
{
    Node *n;

    if (!ps_nest(ps, NEST_EXPR)) {
        return sema_error_node(ps, ps->tok);
    }
    n = unary(ps);
    ps_unnest(ps, NEST_EXPR);
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
