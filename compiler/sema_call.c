/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Function calls (C99 6.5.2.2). Arguments matching prototype parameters are converted as if
 * by assignment; the others get the default argument promotions. */

static int check_count(Parser *ps, const Type *ft, int count, const Token *tok)
{
    int want = ft->param_count;

    if (!ft->is_prototype || count == want || (ft->is_variadic && count > want)) {
        return 1;
    }
    ps_error(ps, tok, ft->is_variadic ? "expected at least %d argument%s, got %d"
                                      : "expected %d argument%s, got %d",
             want, want == 1 ? "" : "s", count);
    return 0;
}

/* Converts each argument in place and relinks the list. Returns 0 when one is in error. */
static int convert_args(Parser *ps, const Type *ft, Node **args)
{
    Node **link = args;
    Param *p = ft->is_prototype ? ft->params : NULL;
    int ok = 1;

    while (*link != NULL) {
        Node *arg = *link;
        Node *next = arg->next;

        if (p != NULL) {
            arg = sema_convert_assign(ps, p->type, arg, arg->tok, "argument");
            p = p->next;
        } else {
            arg = sema_promote(ps, arg);
        }
        if (sema_is_error(arg)) {
            ok = 0;
        }
        arg->next = next;
        *link = arg;
        link = &arg->next;
    }
    return ok;
}

/* A call of a named function is kept for sema_check, which rejects calls of interrupt
 * handlers once every unit has been parsed (a handler may be defined after a call to it). */
static void record_direct_call(Parser *ps, Node *call)
{
    const Node *f = call->lhs;
    CallSite *site;

    /* (*F)(), (**F)(), (&F)() and casts of F still name F: look through them. */
    while (f->kind == ND_ADDR || f->kind == ND_DEREF || f->kind == ND_CAST) {
        f = f->lhs;
    }
    if (f->kind != ND_VAR || !f->obj->is_function) {
        return;
    }
    site = arena_alloc(ps->arena, sizeof *site);
    site->call = call;
    site->callee = f->obj;
    site->caller = ps->fn;
    site->at = f->tok;
    site->next = ps->prog->direct_calls;
    ps->prog->direct_calls = site;
}

Node *sema_call(Parser *ps, Node *callee, Node *args, int count, const Token *tok)
{
    Type *ft;
    Type *ret;
    Node *n;

    callee = sema_rvalue(ps, callee);
    if (sema_is_error(callee)) {
        return callee;
    }
    if (callee->type->kind != TY_PTR || callee->type->base->kind != TY_FUNC) {
        ps_error(ps, tok, "called object is not a function or function pointer");
        return sema_error_node(ps, tok);
    }
    ft = callee->type->base;
    if (!check_count(ps, ft, count, tok) || !convert_args(ps, ft, &args)) {
        return sema_error_node(ps, tok);
    }
    ret = type_unqualified(ft->base);
    if (ret->kind != TY_VOID && !type_is_complete(ret)) {
        ps_error(ps, tok, "calling a function with an incomplete return type");
        return sema_error_node(ps, tok);
    }
    n = node_new(ps->arena, ND_CALL, tok);
    n->type = ret;
    n->lhs = callee;
    n->args = args;
    n->arg_count = count;
    n->func_type = ft;
    if (type_is_record(ret) && ps->fn != NULL) {
        n->obj = obj_local(ps, NULL, ret, tok);
    }
    record_direct_call(ps, n);
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
