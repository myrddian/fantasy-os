/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include "opcode.h"

#include <string.h>

/*
 * HolyC32 statements and expressions (spec/lang/holyc32-v1.md): the bare string print
 * statement, case ranges and the intrinsics Fix, Unfix, Tag, Cons, Car, Cdr and
 * SetInterruptHandler.
 */

#define MAX_CASE_RANGE 4096u

/* Print, declared at file scope as the runtime declares it when the unit has not. */
static Obj *print_function(Parser *ps, const Token *at)
{
    Symbol *sym = scope_find(ps, "Print");
    Scope *saved = ps->scope;
    Token *name;
    Param *fmt;
    Type *ft;
    Obj *obj;

    if (sym != NULL && sym->kind == SYM_OBJ && sym->obj->is_function) {
        return sym->obj;
    }
    name = arena_alloc(ps->arena, sizeof *name);
    *name = *at;
    name->kind = TK_IDENT;
    name->text = "Print";
    name->len = 5;
    fmt = arena_alloc(ps->arena, sizeof *fmt);
    fmt->name = "fmt";
    fmt->type = type_pointer(ps->arena, type_qualify(ps->arena, ty_char, 1, 0));
    fmt->tok = at;
    ft = type_function(ps->arena, ty_int);
    ft->is_prototype = 1;
    ft->is_variadic = 1;
    ft->params = fmt;
    ft->param_count = 1;
    ps->scope = ps->file_scope;
    obj = sema_declare_global(ps, name, ft, SC_EXTERN, 0);
    ps->scope = saved;
    return obj;
}

/* "fmt", args; is Print("fmt", args); */
static Node *print_statement(Parser *ps)
{
    const Token *tok = ps->tok;
    Node *n = node_new(ps->arena, ND_EXPR_STMT, tok);
    Node *callee = ps_var_node(ps, print_function(ps, tok), tok);
    Node head;
    Node *tail = &head;
    int count = 0;

    head.next = NULL;
    do {
        tail->next = parse_assign(ps);
        tail = tail->next;
        count++;
    } while (!ps->panic && ps_accept(ps, ","));
    ps_expect(ps, ";");
    n->lhs = sema_rvalue(ps, sema_call(ps, callee, head.next, count, tok));
    return n;
}

/* The HolyC32 statement forms, or NULL when the statement is a C one. */
Node *holyc_statement(Parser *ps)
{
    if (!holyc(ps)) {
        return NULL;
    }
    if (ps->tok->kind == TK_STRING) {
        return print_statement(ps);
    }
    if (ps_at_keyword(ps, "asm") && token_is(ps->tok->next, "{")) {
        return holyc_asm(ps);
    }
    return NULL;
}

static int range_is_empty(uint32_t lo, uint32_t hi, int is_unsigned)
{
    return is_unsigned ? hi < lo : (int32_t)hi < (int32_t)lo;
}

/* case LO ... HI: with n holding LO (lo_ok when it was a constant), at the '...'. The range
 * becomes one case per value, each the body of the one before, as `case LO: case LO+1: ...`
 * would be. Returns the last, which takes the statement. */
Node *holyc_case_range(Parser *ps, Node *n, int lo_ok)
{
    int is_unsigned = ps->sw != NULL && ps->sw->cond->type->is_unsigned;
    uint32_t lo = n->value;
    uint32_t hi = 0;
    Node *last = n;
    uint32_t k;

    ps_advance(ps);
    if (parse_const_expr(ps, &hi, "case range end") == NULL || !lo_ok) {
        return n;
    }
    if (range_is_empty(lo, hi, is_unsigned) && is_unsigned) {
        ps_error(ps, n->tok, "empty case range %u ... %u", (unsigned)lo, (unsigned)hi);
        return n;
    }
    if (range_is_empty(lo, hi, is_unsigned)) {
        ps_error(ps, n->tok, "empty case range %d ... %d", (int)(int32_t)lo, (int)(int32_t)hi);
        return n;
    }
    if (hi - lo >= MAX_CASE_RANGE) {
        ps_error(ps, n->tok, "case range has more than %d values", (int)MAX_CASE_RANGE);
        return n;
    }
    if (!ps_add_case(ps, n)) {
        return n;
    }
    for (k = 1; k <= hi - lo; k++) {
        Node *c = node_new(ps->arena, ND_CASE, n->tok);

        c->value = lo + k;
        last->body = c;
        last = c;
        if (!ps_add_case(ps, c)) {
            break;
        }
    }
    return last;
}

static const Intrinsic intrinsics[] = {
    {"Fix", ND_NATIVE, OP_FIX, 1, ty_uint, {ARG_INT, ARG_INT}, 2},
    {"Unfix", ND_NATIVE, OP_UNFIX, 1, ty_int, {ARG_UINT, ARG_UINT}, 2},
    {"Tag", ND_NATIVE, OP_TAG, 1, ty_uint, {ARG_UINT, ARG_UINT}, 2},
    {"Cons", ND_NATIVE, OP_CONS, 2, ty_uint, {ARG_UINT, ARG_UINT}, 2},
    {"Car", ND_NATIVE, OP_CAR, 1, ty_uint, {ARG_UINT, ARG_UINT}, 2},
    {"Cdr", ND_NATIVE, OP_CDR, 1, ty_uint, {ARG_UINT, ARG_UINT}, 2},
    {"SetInterruptHandler", ND_NATIVE, OP_SETIVEC, 1, ty_void, {ARG_INTERRUPT, ARG_INT}, 2},
    {NULL, ND_NATIVE, OP_HALT, 0, NULL, {ARG_INT, ARG_INT}, 2}};

/* An undeclared identifier that names an intrinsic; NULL for any other. */
Node *holyc_builtin(Parser *ps, const Token *tok)
{
    int i;

    for (i = 0; intrinsics[i].name != NULL; i++) {
        if (strcmp(tok->text, intrinsics[i].name) == 0 && ps_at(ps, "(")) {
            return native_call(ps, &intrinsics[i], tok);
        }
    }
    return NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
