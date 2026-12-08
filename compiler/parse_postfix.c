/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Primary and postfix expressions (C99 6.5.1, 6.5.2) and the stdarg builtins. */

/* The type of an integer constant (C99 6.4.4.1) where int and long are both 32 bits. With
 * no long long, an unsuffixed decimal constant above LONG_MAX is unsigned long, as in C90. */
static Type *constant_type(const Token *t)
{
    int is_unsigned = (t->flags & TF_UNSIGNED) != 0;
    int is_long = (t->flags & TF_LONG) != 0;
    int fits_signed = (t->value & 0x80000000u) == 0;

    if (is_long) {
        return is_unsigned || !fits_signed ? ty_ulong : ty_long;
    }
    if (is_unsigned) {
        return ty_uint;
    }
    if (fits_signed) {
        return ty_int;
    }
    return (t->flags & TF_DECIMAL) != 0 ? ty_ulong : ty_uint;
}

Node *ps_var_node(Parser *ps, Obj *obj, const Token *tok)
{
    Node *n = node_new(ps->arena, ND_VAR, tok);

    n->obj = obj;
    n->type = obj->type;
    if (ps->in_sizeof == 0) {
        obj->is_used = 1; /* a sizeof operand is not a use (C99 6.9p5) */
    }
    return n;
}

/* __func__ (C99 6.4.2.2) is a static const char array holding the function's name. */
static Node *func_name(Parser *ps, const Token *tok)
{
    if (ps->fn_name == NULL) {
        Token *name = arena_alloc(ps->arena, sizeof *name);

        *name = *tok;
        name->str = ps->fn->name;
        name->str_len = (int)strlen(ps->fn->name);
        ps->fn_name = obj_string(ps, name);
        ps->fn_name->type = type_array(ps->arena, type_qualify(ps->arena, ty_char, 1, 0),
                                       name->str_len + 1);
    }
    return ps_var_node(ps, ps->fn_name, tok);
}

static Node *identifier(Parser *ps, const Token *tok)
{
    Symbol *sym;
    Node *n;

    ps_advance(ps);
    if (ps->fn != NULL && strcmp(tok->text, "__func__") == 0) {
        return func_name(ps, tok);
    }
    sym = scope_find(ps, tok->text);
    n = sym == NULL ? c_builtin(ps, tok) : NULL;
    if (n == NULL) {
        n = holyc_identifier(ps, tok, sym); /* an intrinsic, or a call without parentheses */
    }
    if (n != NULL) {
        return n;
    }
    if (sym == NULL) {
        if (!c_leak_identifier(ps, tok)) {
            ps_error(ps, tok, "use of undeclared identifier '%s'", tok->text);
        }
        return sema_error_node(ps, tok);
    }
    if (sym->kind == SYM_ENUM_CONST) {
        return node_num(ps->arena, sym->value, ty_int, tok);
    }
    if (sym->kind == SYM_TYPEDEF) {
        ps_error(ps, tok, "unexpected type name '%s'", tok->text);
        return sema_error_node(ps, tok);
    }
    return ps_var_node(ps, sym->obj, tok);
}

static Node *va_builtin(Parser *ps, const Token *tok)
{
    Node *n = node_new(ps->arena, ND_VA_START, tok);
    Node *ap;

    ps_expect(ps, "(");
    ap = parse_assign(ps);
    if (strcmp(tok->text, "__builtin_va_copy") == 0) {
        ps_expect(ps, ",");
        n = sema_assign(ps, ap, parse_assign(ps), tok);
    } else if (strcmp(tok->text, "__builtin_va_end") == 0) {
        n = sema_explicit_cast(ps, ty_void, ap, tok);
    } else if (strcmp(tok->text, "__builtin_va_arg") == 0) {
        ps_expect(ps, ",");
        n->kind = ND_VA_ARG;
        n->lhs = ap;
        n->type = parse_type_name(ps);
    } else {
        ps_expect(ps, ",");
        parse_assign(ps);
        n->lhs = ap;
        n->type = ty_void;
        if (ps->fn == NULL || !ps->fn->type->is_variadic) {
            ps_error(ps, tok, "va_start used in a function with fixed arguments");
        }
    }
    ps_expect(ps, ")");
    if (n->lhs != NULL && !sema_is_error(n->lhs) && !node_is_lvalue(n->lhs)) {
        ps_error(ps, n->lhs->tok, "va_list argument is not an lvalue");
    }
    return n;
}

static Node *parse_primary(Parser *ps)
{
    const Token *tok = ps->tok;
    Node *n;

    if (ps_accept(ps, "(")) {
        n = parse_expr(ps);
        ps_expect(ps, ")");
        return n;
    }
    if (tok->kind == TK_NUMBER || tok->kind == TK_CHAR) {
        ps_advance(ps);
        return node_num(ps->arena, tok->value, tok->kind == TK_CHAR ? ty_int : constant_type(tok),
                        tok);
    }
    if (tok->kind == TK_STRING) {
        ps_advance(ps);
        return ps_var_node(ps, obj_string(ps, tok), tok);
    }
    if (tok->kind == TK_IDENT && strncmp(tok->text, "__builtin_va_", 13) == 0) {
        ps_advance(ps);
        return va_builtin(ps, tok);
    }
    if (tok->kind == TK_IDENT && !ps_is_keyword(tok)) {
        return identifier(ps, tok);
    }
    ps_syntax_error(ps, "expected expression", NULL);
    return sema_error_node(ps, tok);
}

/* HolyC32 calls, which allow empty arguments and defaults, are parsed by holyc_call. */
static Node *parse_call(Parser *ps, Node *callee, const Token *tok)
{
    Node head;
    Node *tail = &head;
    int count = 0;

    if (holyc(ps)) {
        return holyc_call(ps, callee, tok);
    }
    head.next = NULL;
    if (!ps_at(ps, ")")) {
        do {
            if (c_leak_empty_argument(ps, count)) {
                break;
            }
            tail->next = parse_assign(ps);
            tail = tail->next;
            count++;
        } while (!ps->panic && ps_accept(ps, ","));
    }
    ps_expect(ps, ")");
    return sema_call(ps, callee, head.next, count, tok);
}

Node *parse_postfix_tail(Parser *ps, Node *n)
{
    for (;;) {
        const Token *tok = ps->tok;

        if (ps_accept(ps, "[")) {
            Node *index = parse_expr(ps);

            ps_expect(ps, "]");
            n = sema_subscript(ps, n, index, tok);
        } else if (ps_accept(ps, "(")) {
            n = parse_call(ps, n, tok);
        } else if (ps_accept(ps, ".") || ps_accept(ps, "->")) {
            const Token *name = ps_expect_ident(ps);

            if (name == NULL) {
                return sema_error_node(ps, tok);
            }
            n = sema_member(ps, n, tok, name, tok->text[0] == '-');
        } else if (ps_accept(ps, "++") || ps_accept(ps, "--")) {
            n = sema_assign_op(ps, ND_POST_OP, tok->text[0] == '+' ? ND_ADD : ND_SUB, n,
                               node_num(ps->arena, 1, ty_int, tok), tok);
        } else {
            return n;
        }
    }
}

Node *parse_postfix(Parser *ps)
{
    return parse_postfix_tail(ps, parse_primary(ps));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
