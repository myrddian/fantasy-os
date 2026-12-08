/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Parameter lists (C99 6.7.5.3). The parameters live in their own prototype scope. */

/* An old-style identifier list such as f(a, b): reported once, then skipped together with
 * the parameter declarations that follow it, up to the body. */
static void skip_old_style(Parser *ps)
{
    ps_syntax_error(ps, "old-style parameter lists are not supported", NULL);
    while (!ps_at(ps, ")") && ps->tok->kind != TK_EOF) {
        ps_advance(ps);
    }
    ps_accept(ps, ")");
    if (ps_at(ps, ";")) {
        return;
    }
    while (!ps_at(ps, "{") && ps->tok->kind != TK_EOF) {
        ps_advance(ps);
    }
}

/* Arrays and functions as parameters are adjusted to pointers (C99 6.7.5.3p7 and p8). */
static Type *adjust_param(Parser *ps, Type *t)
{
    if (t->kind == TY_ARRAY) {
        Type *p = type_pointer(ps->arena, t->base);

        return type_qualify(ps->arena, p, t->is_const, t->is_volatile);
    }
    if (t->kind == TY_FUNC) {
        return type_pointer(ps->arena, t);
    }
    return t;
}

static Param *parse_param(Parser *ps)
{
    Param *p = arena_alloc(ps->arena, sizeof *p);
    const Token *name = NULL;
    DeclSpec ds;

    p->tok = ps->tok;
    if (c_leak_param(ps)) {
        return NULL;
    }
    if (!parse_declspec(ps, &ds, 1)) {
        ps_syntax_error(ps, "expected parameter declaration", NULL);
        return NULL;
    }
    if (ds.storage != SC_NONE && ds.storage != SC_REGISTER) {
        ps_error(ps, ds.tok, "invalid storage class for a parameter");
    }
    if (ds.inline_policy != INLINE_NONE) {
        ps_error(ps, ds.tok, "inline specifier applies only to functions");
    }
    if (ds.interrupt_at != NULL) {
        ps_error(ps, ds.interrupt_at, "'__interrupt' applies only to functions");
    }
    p->type = adjust_param(ps, parse_declarator(ps, ds.type, &name));
    if (name != NULL) {
        p->name = name->text;
        p->tok = name;
    }
    if (p->type->kind == TY_VOID) {
        ps_error(ps, p->tok, "parameter has type void");
        p->type = ty_int;
    }
    return holyc_default_param(ps, p);
}

static void parse_param_list(Parser *ps, Type *fn)
{
    Param **tail = &fn->params;

    for (;;) {
        Param *p;

        if (ps_at(ps, "...")) {
            if (fn->param_count == 0) {
                ps_error(ps, ps->tok, "'...' needs a named parameter before it");
            }
            ps_advance(ps);
            fn->is_variadic = 1;
            break;
        }
        p = parse_param(ps);
        if (p == NULL) {
            break;
        }
        *tail = p;
        tail = &p->next;
        fn->param_count++;
        if (!ps_accept(ps, ",")) {
            break;
        }
    }
    ps_expect(ps, ")");
}

/* Called after the '(' of a function declarator. Returns a function type returning ret. */
Type *parse_params(Parser *ps, Type *ret)
{
    Type *fn = type_function(ps->arena, ret);

    if (ps_accept(ps, ")")) {
        fn->is_prototype = holyc(ps); /* HolyC32: () declares no parameters */
        return fn;
    }
    fn->is_prototype = 1;
    if (ps_at_keyword(ps, "void") && token_is(ps->tok->next, ")")) {
        ps_advance(ps);
        ps_advance(ps);
        return fn;
    }
    if (c_leak_param(ps)) {
        return fn; /* a HolyC32 type: reported, the rest of the declaration is skipped */
    }
    if (ps->tok->kind == TK_IDENT && !ps_is_typename(ps, ps->tok) && !ps_at_declaration(ps)) {
        fn->is_prototype = 0;
        skip_old_style(ps);
        return fn;
    }
    scope_push(ps);
    parse_param_list(ps, fn);
    scope_pop(ps);
    return fn;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
