/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <stdlib.h>

/*
 * Skipping one whole statement without parsing it, after "statement nested too deeply". It
 * follows the statement grammar with an explicit stack instead of recursion, so the rest of
 * the over-deep statement produces no further diagnostics and costs no host stack.
 */

typedef enum Pending {
    NEED_STMT,  /* a statement */
    MAYBE_ELSE, /* an optional "else statement" after an if's branch */
    NEED_WHILE  /* "while (...) ;" after a do body */
} Pending;

typedef struct SkipStack {
    Pending *items;
    int count;
    int cap;
} SkipStack;

static void push(SkipStack *s, Pending p)
{
    if (s->count == s->cap) {
        s->cap = s->cap == 0 ? 32 : s->cap * 2;
        s->items = realloc(s->items, sizeof *s->items * (size_t)s->cap);
        if (s->items == NULL) {
            abort();
        }
    }
    s->items[s->count++] = p;
}

static void skip_parens(Parser *ps)
{
    if (ps_at(ps, "(")) {
        ps_skip_balanced(ps);
    }
}

/* An expression statement, declaration or jump: up to and past ';' at bracket depth 0. A '}'
 * that closes an enclosing block ends it without being consumed. */
static void skip_simple(Parser *ps)
{
    int depth = 0;

    while (ps->tok->kind != TK_EOF) {
        if (ps_at(ps, "(") || ps_at(ps, "[") || ps_at(ps, "{")) {
            depth++;
        } else if (ps_at(ps, ")") || ps_at(ps, "]") || ps_at(ps, "}")) {
            if (depth == 0) {
                return;
            }
            depth--;
        } else if (ps_at(ps, ";") && depth == 0) {
            ps_advance(ps);
            return;
        }
        ps_advance(ps);
    }
}

/* case and default labels: up to and past the ':' at bracket depth 0. */
static void skip_case_label(Parser *ps)
{
    int depth = 0;

    while (ps->tok->kind != TK_EOF) {
        if (ps_at(ps, "(")) {
            depth++;
        } else if (ps_at(ps, ")")) {
            depth--;
        } else if (ps_at(ps, ":") && depth == 0) {
            ps_advance(ps);
            return;
        }
        ps_advance(ps);
    }
}

static void skip_one(Parser *ps, SkipStack *s)
{
    const Token *t = ps->tok;

    if (ps_at(ps, "{")) {
        ps_skip_braces(ps);
    } else if (ps_accept_keyword(ps, "if")) {
        skip_parens(ps);
        push(s, MAYBE_ELSE);
        push(s, NEED_STMT);
    } else if (ps_accept_keyword(ps, "while") || ps_accept_keyword(ps, "for") ||
               ps_accept_keyword(ps, "switch")) {
        skip_parens(ps);
        push(s, NEED_STMT);
    } else if (ps_accept_keyword(ps, "do")) {
        push(s, NEED_WHILE);
        push(s, NEED_STMT);
    } else if (ps_at_keyword(ps, "case") || ps_at_keyword(ps, "default")) {
        skip_case_label(ps);
        push(s, NEED_STMT);
    } else if (t->kind == TK_IDENT && token_is(t->next, ":") && !ps_is_keyword(t)) {
        ps_advance(ps);
        ps_advance(ps);
        push(s, NEED_STMT);
    } else {
        skip_simple(ps);
    }
}

void ps_skip_statement(Parser *ps)
{
    SkipStack s = {NULL, 0, 0};

    push(&s, NEED_STMT);
    while (s.count > 0 && ps->tok->kind != TK_EOF) {
        Pending p = s.items[--s.count];

        if (p == MAYBE_ELSE) {
            if (ps_accept_keyword(ps, "else")) {
                push(&s, NEED_STMT);
            }
        } else if (p == NEED_WHILE) {
            if (ps_accept_keyword(ps, "while")) {
                skip_parens(ps);
                ps_accept(ps, ";");
            }
        } else {
            skip_one(ps, &s);
        }
    }
    free(s.items);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
