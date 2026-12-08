/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Declarators and abstract declarators: pointers, arrays and functions (C99 6.7.5). */

static Type *parse_array_suffix(Parser *ps, Type *t);
static Type *parse_suffix(Parser *ps, Type *t);

static Type *suffix(Parser *ps, Type *t)
{
    const Token *open = ps->tok;
    Type *ret;

    if (ps_at(ps, "[")) {
        return parse_array_suffix(ps, t);
    }
    if (!ps_accept(ps, "(")) {
        return t;
    }
    t = parse_params(ps, t);
    ret = parse_suffix(ps, t->base);
    if (ret->kind == TY_ARRAY || ret->kind == TY_FUNC) {
        ps_error(ps, open, "function cannot return %s",
                 ret->kind == TY_ARRAY ? "an array" : "a function");
        ret = ty_int;
    }
    t->base = ret;
    return t;
}

/* Returns the length, or -1 for []. After an error the length is 1, so that the declaration
 * still has a complete type and no second message follows. */
static int parse_array_len(Parser *ps)
{
    const Token *start;
    uint32_t len;

    while (ps_accept_keyword(ps, "static") || ps_accept_keyword(ps, "const") ||
           ps_accept_keyword(ps, "volatile") || ps_accept_keyword(ps, "restrict")) {
    }
    if (ps_at(ps, "]")) {
        return -1;
    }
    if (ps_at(ps, "*") && token_is(ps->tok->next, "]")) {
        ps_error(ps, ps->tok, "variable-length arrays are not supported");
        ps_advance(ps);
        return 1;
    }
    start = ps->tok;
    if (parse_const_expr(ps, &len, "array size") == NULL) {
        return 1;
    }
    if ((len & 0x80000000u) != 0 || len == 0) {
        ps_error(ps, start, len == 0 ? "array size is zero" : "array size is negative");
        return 1;
    }
    return (int)len;
}

static Type *parse_array_suffix(Parser *ps, Type *t)
{
    const Token *open = ps->tok;
    int len;

    ps_advance(ps);
    len = parse_array_len(ps);
    ps_expect(ps, "]");
    t = parse_suffix(ps, t);
    if (t->kind == TY_FUNC) {
        ps_error(ps, open, "array of functions is not allowed");
        t = ty_int;
    } else if (!type_is_complete(t)) {
        ps_error(ps, open, "array has incomplete element type");
        t = ty_int;
    }
    if (len > 0 && t->size > 0 && len > 0x00FFFFFF / t->size) {
        ps_error(ps, open, "array is too large");
        len = 1;
    }
    return type_array(ps->arena, t, len);
}

/* The '(' at the current token groups a declarator rather than opening a parameter list. */
static int is_grouping(Parser *ps, int named)
{
    const Token *next = ps->tok->next;

    if (token_is(next, "*") || token_is(next, "(")) {
        return 1;
    }
    return named && next->kind == TK_IDENT && !ps_is_keyword(next) && !ps_is_typename(ps, next);
}

/* Every array or function suffix is one declarator level, so a type cannot be built deeper
 * than MAX_NESTING through them. */
static Type *parse_suffix(Parser *ps, Type *t)
{
    if (!ps_at(ps, "[") && !ps_at(ps, "(")) {
        return t;
    }
    if (!ps_nest(ps, NEST_DECL)) {
        return t;
    }
    t = suffix(ps, t);
    ps_unnest(ps, NEST_DECL);
    return t;
}

static Type *declarator(Parser *ps, Type *t, const Token **name);

/* Parses a declarator, or an abstract declarator when name is NULL; *name is left NULL when
 * the declarator names nothing. Each '*' and each level of grouping parentheses is one
 * declarator level. */
Type *parse_declarator(Parser *ps, Type *t, const Token **name)
{
    int levels = 0;

    while (ps_at(ps, "*") && ps_nest(ps, NEST_DECL)) {
        int is_const = 0;
        int is_volatile = 0;

        levels++;
        ps_advance(ps);
        t = type_pointer(ps->arena, t);
        while (parse_qualifier(ps, &is_const, &is_volatile)) {
        }
        t = type_qualify(ps->arena, t, is_const, is_volatile);
    }
    if (ps_at(ps, "*")) {
        int ignored = 0;

        /* Too many pointers, already reported: skip them and still bind the name. */
        while (ps_accept(ps, "*") || parse_qualifier(ps, &ignored, &ignored)) {
        }
        t = declarator(ps, t, name);
    } else if (ps_nest(ps, NEST_DECL)) {
        levels++;
        t = declarator(ps, t, name);
    }
    for (; levels > 0; levels--) {
        ps_unnest(ps, NEST_DECL);
    }
    return t;
}

/* The part after the pointers. A grouped declarator such as (*f)(int) is parsed after its
 * suffixes, which bind to the type outside the parentheses. */
static Type *declarator(Parser *ps, Type *t, const Token **name)
{
    if (ps_at(ps, "(") && is_grouping(ps, name != NULL)) {
        Token *inner = ps->tok->next;
        Token *after;
        const Token *last;

        ps_skip_balanced(ps);
        t = parse_suffix(ps, t);
        after = ps->tok;
        last = ps->last;
        ps->tok = inner;
        t = parse_declarator(ps, t, name);
        if (!ps_at(ps, ")")) {
            ps_syntax_error(ps, "expected ')'", NULL);
        }
        ps->tok = after;
        ps->last = last;
        return t;
    }
    if (name != NULL && ps->tok->kind == TK_IDENT && !ps_is_keyword(ps->tok)) {
        *name = ps->tok;
        ps_advance(ps);
    }
    return parse_suffix(ps, t);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
