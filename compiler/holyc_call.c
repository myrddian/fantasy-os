/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/*
 * HolyC32 calls (spec/lang/holyc32-v1.md): default arguments in any position, calls without
 * parentheses. Direct calls of interrupt handlers are rejected by sema_check, in every dialect.
 */

/* An argument list being parsed: arg[i] is NULL for an empty position, at[i] its token. */
typedef struct Slots {
    Node **arg;
    const Token **at;
    int count;
    int cap;
} Slots;

static void push_slot(Parser *ps, Slots *s, Node *arg, const Token *at)
{
    if (s->count == s->cap) {
        int cap = s->cap == 0 ? 8 : s->cap * 2;
        Node **arg_copy = arena_alloc(ps->arena, sizeof *arg_copy * (size_t)cap);
        const Token **at_copy = arena_alloc(ps->arena, sizeof *at_copy * (size_t)cap);

        if (s->count > 0) {
            memcpy(arg_copy, s->arg, sizeof *arg_copy * (size_t)s->count);
            memcpy(at_copy, s->at, sizeof *at_copy * (size_t)s->count);
        }
        s->arg = arg_copy;
        s->at = at_copy;
        s->cap = cap;
    }
    s->arg[s->count] = arg;
    s->at[s->count] = at;
    s->count++;
}

/* A parameter's default argument, after its declarator: = followed by a constant. */
Param *holyc_default_param(Parser *ps, Param *p)
{
    Obj *sym = NULL;
    long offset = 0;
    const Token *at;
    Node *e;

    if (c_leak_default_arg(ps) || !holyc(ps) || !ps_accept(ps, "=")) {
        return p;
    }
    at = ps->tok;
    e = sema_convert_assign(ps, p->type, parse_assign(ps), at, "default argument");
    if (sema_is_error(e)) {
        return p;
    }
    if (!const_eval_reloc(e, &sym, &offset)) {
        ps_error(ps, e->tok, "default argument is not a constant");
        return p;
    }
    p->def_arg = e;
    return p;
}

int holyc_all_defaults(const Type *ft)
{
    const Param *p;

    if (ft->kind != TY_FUNC || !ft->is_prototype) {
        return 0;
    }
    for (p = ft->params; p != NULL; p = p->next) {
        if (p->def_arg == NULL) {
            return 0;
        }
    }
    return 1;
}

static const char *callee_name(const Node *callee)
{
    return callee->kind == ND_VAR && callee->obj->name != NULL ? callee->obj->name : "function";
}

static const Type *callee_type(const Node *callee)
{
    const Type *t = callee->type;

    if (t->kind == TY_PTR) {
        t = t->base;
    }
    return t->kind == TY_FUNC && t->is_prototype ? t : NULL;
}

/* Each default is shared by every call that uses it, so the call gets a copy of the top node,
 * whose next link the argument list owns. */
static Node *copy_default(Parser *ps, const Node *def)
{
    Node *n = arena_alloc(ps->arena, sizeof *n);

    *n = *def;
    n->next = NULL;
    return n;
}

/* Fills empty and missing trailing positions from the defaults, then checks the call. */
static Node *complete_call(Parser *ps, Node *callee, const Slots *s, const Token *tok)
{
    const Type *ft = callee_type(callee);
    const Param *p = ft != NULL ? ft->params : NULL;
    Node head;
    Node *tail = &head;
    int count = 0;
    int ok = 1;
    int i;

    head.next = NULL;
    for (i = 0; i < s->count || p != NULL; i++) {
        Node *a = i < s->count ? s->arg[i] : NULL;

        if (a == NULL && p != NULL && p->def_arg != NULL) {
            a = copy_default(ps, p->def_arg);
        } else if (a == NULL && i >= s->count) {
            break; /* a required trailing argument is missing: sema_call reports the count */
        } else if (a == NULL && p == NULL && ft != NULL && !ft->is_variadic) {
            ps_error(ps, s->at[i], "too many arguments: '%s' takes %d", callee_name(callee),
                     ft->param_count);
            ok = 0;
        } else if (a == NULL) {
            ps_error(ps, s->at[i], "argument %d of '%s' has no default value", i + 1,
                     callee_name(callee));
            ok = 0;
        }
        if (a != NULL) {
            tail->next = a;
            tail = a;
            count++;
        }
        p = p != NULL ? p->next : NULL;
    }
    if (!ok) {
        return sema_error_node(ps, tok);
    }
    return sema_call(ps, callee, head.next, count, tok);
}

/* Called after the '(' of a call in a HolyC32 unit. An argument may be left empty. */
Node *holyc_call(Parser *ps, Node *callee, const Token *tok)
{
    Slots s;

    memset(&s, 0, sizeof s);
    if (!ps_at(ps, ")")) {
        for (;;) {
            const Token *at = ps->tok;

            push_slot(ps, &s, ps_at(ps, ",") || ps_at(ps, ")") ? NULL : parse_assign(ps), at);
            if (ps->panic || !ps_accept(ps, ",")) {
                break;
            }
        }
    }
    ps_expect(ps, ")");
    if (sema_is_error(callee)) {
        return callee;
    }
    return complete_call(ps, callee, &s, tok);
}

/* An identifier in a HolyC32 unit: an intrinsic, or a function named without parentheses,
 * which is a call with every argument defaulted. Returns NULL to treat it as in C. */
Node *holyc_identifier(Parser *ps, const Token *tok, Symbol *sym)
{
    Slots none;
    Obj *fn;

    if (!holyc(ps)) {
        return NULL;
    }
    if (sym == NULL) {
        return holyc_builtin(ps, tok);
    }
    if (sym->kind != SYM_OBJ || !sym->obj->is_function || ps_at(ps, "(") ||
        tok == ps->addr_target || sym->obj->is_interrupt) {
        return NULL;
    }
    fn = sym->obj;
    if (!holyc_all_defaults(fn->type)) {
        ps_error(ps, tok, "'%s' needs arguments; write &%s for its address", tok->text,
                 tok->text);
        return sema_error_node(ps, tok);
    }
    memset(&none, 0, sizeof none);
    return complete_call(ps, ps_var_node(ps, fn, tok), &none, tok);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
