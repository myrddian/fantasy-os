/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Binary, conditional, assignment and comma expressions (C99 6.5.5 to 6.5.17). */

typedef struct BinaryOp {
    const char *punct;
    NodeKind kind;
    int prec;
} BinaryOp;

static const BinaryOp binary_ops[] = {
    {"||", ND_LOGOR, 1}, {"&&", ND_LOGAND, 2}, {"|", ND_BITOR, 3},  {"^", ND_BITXOR, 4},
    {"&", ND_BITAND, 5}, {"==", ND_EQ, 6},     {"!=", ND_NE, 6},     {"<", ND_LT, 7},
    {">", ND_GT, 7},     {"<=", ND_LE, 7},     {">=", ND_GE, 7},     {"<<", ND_SHL, 8},
    {">>", ND_SHR, 8},   {"+", ND_ADD, 9},     {"-", ND_SUB, 9},     {"*", ND_MUL, 10},
    {"/", ND_DIV, 10},   {"%", ND_MOD, 10},    {NULL, ND_NUM, 0}};

static const BinaryOp assign_ops[] = {
    {"+=", ND_ADD, 0},    {"-=", ND_SUB, 0},    {"*=", ND_MUL, 0},  {"/=", ND_DIV, 0},
    {"%=", ND_MOD, 0},    {"<<=", ND_SHL, 0},   {">>=", ND_SHR, 0}, {"&=", ND_BITAND, 0},
    {"|=", ND_BITOR, 0},  {"^=", ND_BITXOR, 0}, {NULL, ND_NUM, 0}};

static const BinaryOp *find_op(const BinaryOp *table, const Token *t)
{
    int i;

    if (t->kind != TK_PUNCT) {
        return NULL;
    }
    for (i = 0; table[i].punct != NULL; i++) {
        if (strcmp(t->text, table[i].punct) == 0) {
            return &table[i];
        }
    }
    return NULL;
}

/* Precedence climbing over the left-associative binary operators. */
static Node *parse_binary(Parser *ps, int min_prec)
{
    Node *lhs = parse_cast(ps);

    for (;;) {
        const Token *tok = ps->tok;
        const BinaryOp *op = find_op(binary_ops, tok);
        Node *rhs;

        if (op == NULL || op->prec < min_prec) {
            return lhs;
        }
        ps_advance(ps);
        rhs = parse_binary(ps, op->prec + 1);
        lhs = sema_binary(ps, op->kind, lhs, rhs, tok);
    }
}

Node *parse_conditional(Parser *ps)
{
    Node *c = parse_binary(ps, 1);
    const Token *tok = ps->tok;
    Node *a;
    Node *b;

    if (!ps_accept(ps, "?")) {
        return c;
    }
    if (!ps_nest(ps, NEST_EXPR)) {
        return sema_error_node(ps, tok);
    }
    a = parse_expr(ps);
    ps_expect(ps, ":");
    b = parse_conditional(ps);
    ps_unnest(ps, NEST_EXPR);
    return sema_conditional(ps, c, a, b, tok);
}

Node *parse_assign(Parser *ps)
{
    Node *lhs = parse_conditional(ps);
    const Token *tok = ps->tok;
    const BinaryOp *op = find_op(assign_ops, tok);
    Node *rhs;

    if (!token_is(tok, "=") && op == NULL) {
        return lhs;
    }
    ps_advance(ps);
    if (!ps_nest(ps, NEST_EXPR)) {
        return sema_error_node(ps, tok);
    }
    rhs = parse_assign(ps);
    ps_unnest(ps, NEST_EXPR);
    if (op == NULL) {
        return sema_assign(ps, lhs, rhs, tok);
    }
    return sema_assign_op(ps, ND_ASSIGN_OP, op->kind, lhs, rhs, tok);
}

Node *parse_expr(Parser *ps)
{
    Node *n = parse_assign(ps);

    while (ps_at(ps, ",")) {
        const Token *tok = ps->tok;

        ps_advance(ps);
        n = sema_comma(ps, n, parse_assign(ps), tok);
    }
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
