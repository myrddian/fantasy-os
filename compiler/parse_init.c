/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse_init.h"

#include "diag.h"

/* Initializer values (C99 6.7.8): scalars, braces, string literals for char arrays, and
 * structs copied whole. The lists inside braces are in parse_init_list.c. */

InitItem *init_add_item(InitCtx *c, int offset, Type *t, Node *expr)
{
    InitItem *item = arena_alloc(c->ps->arena, sizeof *item);

    item->offset = offset;
    item->type = t;
    item->expr = expr;
    *c->tail = item;
    c->tail = &item->next;
    return item;
}

int init_is_aggregate(const Type *t)
{
    return t->kind == TY_ARRAY || type_is_record(t);
}

int init_is_designator(const Token *t)
{
    return token_is(t, "[") || token_is(t, ".");
}

static void init_string(InitCtx *c, Type *t, int offset)
{
    const Token *s = c->ps->tok;
    InitItem *item;
    int len = s->str_len;

    ps_advance(c->ps);
    if (t == c->open) {
        c->open_len = len + 1;
    } else if (len > t->array_len) {
        ps_error(c->ps, s, "initializer-string for char array is too long");
        len = t->array_len;
    }
    item = init_add_item(c, offset, t, NULL);
    item->bytes = s->str;
    item->len = len;
}

/* Skips one initializer after an error. */
void init_skip_value(InitCtx *c)
{
    if (ps_at(c->ps, "{")) {
        ps_skip_braces(c->ps);
        return;
    }
    parse_assign(c->ps);
}

static void init_braced(InitCtx *c, Type *t, int offset)
{
    Parser *ps = c->ps;

    ps_advance(ps);
    if (type_is_char_array(t) && ps->tok->kind == TK_STRING) {
        init_string(c, t, offset);
    } else if (init_is_aggregate(t)) {
        init_fill(c, t, offset, 0, 1, 1);
    } else if (ps_at(ps, "}")) {
        ps_error(ps, ps->tok, "scalar initializer cannot be empty");
    } else {
        init_value(c, t, offset);
        if (ps_at(ps, ",") && !token_is(ps->tok->next, "}")) {
            ps_advance(ps);
            ps_error(ps, ps->tok, "excess elements in scalar initializer");
            while (!ps_at(ps, "}") && ps->tok->kind != TK_EOF) {
                init_skip_value(c);
                ps_accept(ps, ",");
            }
        }
    }
    ps_accept(ps, ",");
    ps_expect(ps, "}");
}

/* A struct or union without braces is either copied from an expression of its type or,
 * by brace elision, its first members. The expression is parsed once to find out. */
static void init_record(InitCtx *c, Type *t, int offset)
{
    Parser *ps = c->ps;
    Token *start = ps->tok;
    const Token *last = ps->last;
    int errors = diag_count();
    Node *e;

    if (start->kind != TK_IDENT && start->kind != TK_PUNCT) {
        init_fill(c, t, offset, 0, 0, 1);
        return;
    }
    e = parse_assign(ps);
    if (!sema_is_error(e) && type_same_record(e->type, t)) {
        init_add_item(c, offset, t, e);
        return;
    }
    if (sema_is_error(e) || diag_count() != errors) {
        return;
    }
    ps->tok = start;
    ps->last = last;
    init_fill(c, t, offset, 0, 0, 1);
}

void init_value(InitCtx *c, Type *t, int offset)
{
    Parser *ps = c->ps;
    Node *e;

    if (ps_at(ps, "{")) {
        if (!ps_nest(ps, NEST_INIT)) {
            ps_skip_braces(ps);
            return;
        }
        init_braced(c, t, offset);
        ps_unnest(ps, NEST_INIT);
    } else if (type_is_char_array(t) && ps->tok->kind == TK_STRING) {
        init_string(c, t, offset);
    } else if (t->kind == TY_ARRAY) {
        init_fill(c, t, offset, 0, 0, 1);
    } else if (type_is_record(t)) {
        init_record(c, t, offset);
    } else {
        e = parse_assign(ps);
        init_add_item(c, offset, t, sema_convert_assign(ps, t, e, e->tok, "initialization"));
    }
}

/* Parses the initializer after '=' for an object of type *type. An array of unknown length
 * gets its length here, so *type may be replaced. */
Init *parse_initializer(Parser *ps, Type **type)
{
    Init *init = arena_alloc(ps->arena, sizeof *init);
    InitCtx c;
    Type *t = *type;

    c.ps = ps;
    c.tail = &init->items;
    c.open = t->kind == TY_ARRAY && t->array_len < 0 ? t : NULL;
    c.open_len = 0;
    init->zero_fill = ps_at(ps, "{") || init_is_aggregate(t);
    init_value(&c, t, 0);
    if (c.open != NULL) {
        if (c.open_len == 0) {
            ps_error(ps, ps->last, "array initialized with no elements");
            c.open_len = 1;
        }
        *type = type_array(ps->arena, t->base, c.open_len);
    }
    return init;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
