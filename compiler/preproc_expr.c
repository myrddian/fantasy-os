/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_expr.h"

#include "diag.h"

#include <string.h>

/*
 * Parsing #if and #elif expressions (C99 6.10.1); preproc_eval.c does the 32-bit arithmetic.
 * Character constants have the target's value (char is signed). Identifiers left after macro
 * replacement are 0.
 */

static Value parse_conditional(Expr *e);
static Value parse_unary(Expr *e);

static int precedence(const Token *t)
{
    static const char *const ops[] = {"||", "&&", "|", "^", "&", "==", "!=", "<", ">", "<=",
                                      ">=", "<<", ">>", "+", "-", "*", "/", "%"};
    static const int levels[] = {1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 7, 8, 8, 9, 9, 10, 10, 10};
    size_t i;

    for (i = 0; i < sizeof levels / sizeof levels[0]; i++) {
        if (token_is(t, ops[i])) {
            return levels[i];
        }
    }
    return 0;
}

static Value parse_primary(Expr *e)
{
    Token *t = e->tok;
    uint32_t value = 0;
    unsigned flags = 0;

    e->tok = t->next;
    if (t->kind == TK_NUMBER) {
        if (!literal_int(t, &value, &flags)) {
            e->failed = 1;
        }
        return pp_value(value, (flags & TF_UNSIGNED) != 0 || value > 0x7FFFFFFFu);
    }
    if (t->kind == TK_CHAR) {
        if (!literal_char(t, &value)) {
            e->failed = 1;
        }
        return pp_value(value, 0);
    }
    if (t->kind == TK_IDENT) {
        return pp_value(0u, 0);
    }
    if (token_is(t, "(")) {
        Value inner = parse_conditional(e);

        if (!token_is(e->tok, ")")) {
            pp_expr_fail(e, e->tok, "expected ')' in #if, found %s");
        } else {
            e->tok = e->tok->next;
        }
        return inner;
    }
    e->tok = t;
    pp_expr_fail(e, t, t->kind == TK_EOF ? "missing expression in #if" : "unexpected '%s' in #if");
    return pp_value(0u, 0);
}

static Value unary_body(Expr *e)
{
    Token *op = e->tok;
    Value v;

    if (token_is(op, "+") || token_is(op, "-") || token_is(op, "~") || token_is(op, "!")) {
        e->tok = op->next;
        v = parse_unary(e);
        switch (op->text[0]) {
        case '-': return pp_value(0u - v.v, v.is_unsigned);
        case '~': return pp_value(~v.v, v.is_unsigned);
        case '!': return pp_value(v.v == 0u ? 1u : 0u, 0);
        default: return v;
        }
    }
    return parse_primary(e);
}

static Value parse_binary(Expr *e, int min_level)
{
    Value lhs = parse_unary(e);

    for (;;) {
        Token *op = e->tok;
        int level = precedence(op);
        int saved = e->evaluate;
        Value rhs;

        if (level == 0 || level < min_level || e->failed) {
            return lhs;
        }
        e->tok = op->next;
        if (level <= 2) {
            int truth = lhs.v != 0u;

            if (truth == (level == 1)) {
                e->evaluate = 0;
            }
            rhs = parse_binary(e, level + 1);
            e->evaluate = saved;
            truth = level == 1 ? truth || rhs.v != 0u : truth && rhs.v != 0u;
            lhs = pp_value((uint32_t)truth, 0);
        } else {
            rhs = parse_binary(e, level + 1);
            lhs = pp_apply(e, op, lhs, rhs);
        }
    }
}

static Value conditional_body(Expr *e)
{
    Value c = parse_binary(e, 1);
    int saved = e->evaluate;
    Value a;
    Value b;

    if (!token_is(e->tok, "?") || e->failed) {
        return c;
    }
    e->tok = e->tok->next;
    e->evaluate = saved && c.v != 0u;
    a = parse_conditional(e);
    if (!token_is(e->tok, ":")) {
        pp_expr_fail(e, e->tok, "expected ':' in #if, found %s");
        return c;
    }
    e->tok = e->tok->next;
    e->evaluate = saved && c.v == 0u;
    b = parse_conditional(e);
    e->evaluate = saved;
    return pp_value(c.v != 0u ? a.v : b.v, a.is_unsigned || b.is_unsigned);
}

/* Runs parse one nesting level deeper, failing once MAX_IF_DEPTH levels are open. */
static Value nested(Expr *e, Value (*parse)(Expr *))
{
    Value v;

    if (e->depth >= MAX_IF_DEPTH) {
        pp_expr_fail(e, e->tok, "#if expression nested too deeply");
        return pp_value(0u, 0);
    }
    e->depth++;
    v = parse(e);
    e->depth--;
    return v;
}

static Value parse_unary(Expr *e)
{
    return nested(e, unary_body);
}

static Value parse_conditional(Expr *e)
{
    return nested(e, conditional_body);
}

/* Replaces "defined X" and "defined ( X )" with 1 or 0 before macro replacement. */
static Token *replace_defined(Pp *pp, Token *t)
{
    Token head;
    Token *tail = &head;

    while (t->kind != TK_EOF) {
        Token *name = t->next;
        Token *after;
        int paren;

        if (t->kind != TK_IDENT || strcmp(t->text, "defined") != 0) {
            tail->next = t;
            tail = t;
            t = t->next;
            continue;
        }
        paren = token_is(name, "(");
        name = paren ? name->next : name;
        after = name->next;
        if (name->kind != TK_IDENT || (paren && !token_is(after, ")"))) {
            diag_error(t->file, t->line, t->col, "operator 'defined' requires an identifier");
            return NULL;
        }
        tail->next = pp_copy(pp, t);
        tail = tail->next;
        tail->kind = TK_NUMBER;
        tail->text = macro_find(pp, name->text) != NULL ? "1" : "0";
        tail->len = 1;
        t = paren ? after->next : after;
    }
    tail->next = t;
    return head.next;
}

int pp_eval_if(Pp *pp, const Token *directive, Token *line)
{
    Expr e;
    Value v;

    line = replace_defined(pp, line);
    if (line == NULL) {
        return 0;
    }
    line = macro_expand_all(pp, line);
    if (line->kind == TK_EOF) {
        diag_error(directive->file, directive->line, directive->col, "#%s with no expression",
                   directive->text);
        return 0;
    }
    e.pp = pp;
    e.tok = line;
    e.evaluate = 1;
    e.failed = 0;
    e.depth = 0;
    v = parse_conditional(&e);
    if (!e.failed && e.tok->kind != TK_EOF) {
        pp_expr_fail(&e, e.tok, "missing binary operator before '%s' in #if");
    }
    return !e.failed && v.v != 0u;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
