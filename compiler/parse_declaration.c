/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Declarations at file and block scope (C99 6.7, 6.9). */

void parse_static_assert(Parser *ps)
{
    const Token *at = ps->tok;
    const Token *message;
    uint32_t value = 1;
    Node *e;

    ps_advance(ps);
    ps_expect(ps, "(");
    e = parse_const_expr(ps, &value, "static assertion expression");
    ps_expect(ps, ",");
    message = ps->tok;
    if (message->kind != TK_STRING) {
        ps_syntax_error(ps, "expected a string literal", NULL);
    } else {
        ps_advance(ps);
    }
    ps_expect(ps, ")");
    ps_expect(ps, ";");
    if (e != NULL && value == 0 && message->kind == TK_STRING) {
        ps_error(ps, at, "static assertion failed: %s", message->str);
    }
}

static void declare_typedef(Parser *ps, const Token *name, Type *t)
{
    Symbol *sym = scope_find_local(ps, name->text);

    if (sym != NULL && sym->kind == SYM_TYPEDEF) {
        if (!type_compatible(sym->type, t)) {
            ps_error(ps, name, "conflicting types for '%s'", name->text);
        }
        return;
    }
    if (sym != NULL) {
        ps_error(ps, name, "redefinition of '%s' as a different kind of symbol", name->text);
    }
    scope_add(ps, name->text, SYM_TYPEDEF)->type = t;
    if (ps_at(ps, "=")) {
        ps_error(ps, ps->tok, "typedef '%s' is initialized", name->text);
    }
}

static void check_complete(Parser *ps, const Token *name, const Type *t)
{
    char text[80] = "";

    if (!type_is_complete(t)) {
        type_describe(t, text, (int)sizeof text);
        ps_error(ps, name, "variable has incomplete type '%s'", text);
    }
}

/* A block-scope object with automatic storage. */
static Node *declare_local(Parser *ps, const Token *name, Type *t)
{
    Node *decl = node_new(ps->arena, ND_DECL, name);
    Symbol *sym = scope_find_local(ps, name->text);
    Obj *obj = obj_local(ps, name->text, t, name);

    if (sym != NULL) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
    }
    scope_add(ps, name->text, SYM_OBJ)->obj = obj;
    decl->obj = obj;
    if (ps_accept(ps, "=")) {
        decl->init = parse_initializer(ps, &obj->type);
    }
    check_complete(ps, name, obj->type);
    return decl;
}

/* A block-scope static object: static storage, no linkage. */
static void declare_local_static(Parser *ps, const Token *name, Type *t)
{
    Obj *obj = obj_static(ps, name->text, t, name);

    if (scope_find_local(ps, name->text) != NULL) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
    }
    scope_add(ps, name->text, SYM_OBJ)->obj = obj;
    obj->is_defined = 1;
    if (ps_accept(ps, "=")) {
        obj->init = *parse_initializer(ps, &obj->type);
        obj->has_init = 1;
        sema_check_static_init(ps, &obj->init);
    }
    check_complete(ps, name, obj->type);
}

/* An object or function with linkage, at file scope or declared extern in a block. */
static void declare_linked(Parser *ps, const DeclSpec *ds, const Token *name, Type *t, int block)
{
    Obj *obj = sema_declare_global(ps, name, t, ds->storage, block);

    if (obj->is_function) {
        parse_inline_policy(ps, &obj->inline_policy, ds->inline_policy, name);
    }

    if (!ps_at(ps, "=")) {
        if (!block && t->kind != TY_FUNC && ds->storage != SC_EXTERN) {
            obj->is_defined = 1;
        }
        return;
    }
    if (t->kind == TY_FUNC || block) {
        ps_error(ps, ps->tok, "'%s' cannot be initialized here", name->text);
        ps_advance(ps);
        parse_initializer(ps, &t);
        return;
    }
    ps_advance(ps);
    sema_define(ps, obj, name);
    obj->init = *parse_initializer(ps, &obj->type);
    sema_check_static_init(ps, &obj->init);
}

static Node *declare(Parser *ps, const DeclSpec *ds, const Token *name, Type *t, int file_scope)
{
    Storage sc = ds->storage;

    if (ds->inline_policy != INLINE_NONE && (sc == SC_TYPEDEF || t->kind != TY_FUNC)) {
        ps_error(ps, name, "inline specifier applies only to functions");
    }
    if (sc == SC_TYPEDEF) {
        declare_typedef(ps, name, t);
        return NULL;
    }
    if (file_scope && (sc == SC_AUTO || sc == SC_REGISTER)) {
        ps_error(ps, ds->tok, "file-scope declaration cannot be auto or register");
        sc = SC_NONE;
    }
    if (!file_scope && t->kind == TY_FUNC && sc != SC_NONE && sc != SC_EXTERN) {
        ps_error(ps, ds->tok, "invalid storage class for a block-scope function");
    }
    if (file_scope || sc == SC_EXTERN || t->kind == TY_FUNC) {
        declare_linked(ps, ds, name, t, !file_scope);
        return NULL;
    }
    if (sc == SC_STATIC) {
        declare_local_static(ps, name, t);
        return NULL;
    }
    return declare_local(ps, name, t);
}

static int declares_tag(const DeclSpec *ds)
{
    return ds->type->kind == TY_ENUM || type_is_record(ds->type);
}

/* A function definition after its declarator: parsed whole at file scope, rejected (and its
 * body skipped) in a block. */
static void define_function(Parser *ps, const DeclSpec *ds, const Token *name, Type *t,
                            int file_scope)
{
    if (file_scope) {
        parse_function(ps, ds, name, t);
        return;
    }
    if (!ds->is_interrupt) {
        ps_error(ps, name, "function definitions cannot be nested");
    }
    parse_compound(ps, 1);
}

/* The HolyC32 'interrupt' prefix of a handler definition, or NULL. */
static const Token *interrupt_prefix(Parser *ps)
{
    const Token *at = ps->tok;

    if (!holyc(ps) || !ps_at_keyword(ps, "interrupt")) {
        return NULL;
    }
    ps_advance(ps);
    return at;
}

/* Parses one declaration. At block scope it returns the ND_DECL statements of its automatic
 * objects; a function definition is parsed whole at file scope. HolyC32 adds device
 * declarations (holyc.c) and the 'interrupt' prefix of a handler definition, which the
 * __interrupt specifier gives in both dialects. */
Node *parse_declaration(Parser *ps, int file_scope)
{
    Node head;
    Node *tail = &head;
    DeclSpec ds;
    const Token *interrupt = NULL;
    int first = 1;

    head.next = NULL;
    if (ps_at_keyword(ps, "_Static_assert")) {
        parse_static_assert(ps);
        return NULL;
    }
    if (holyc_declaration(ps, file_scope)) {
        return NULL;
    }
    interrupt = interrupt_prefix(ps);
    if (!parse_declspec(ps, &ds, 1)) {
        ps_syntax_error(ps, "expected a declaration", NULL);
        return NULL;
    }
    if (interrupt == NULL) {
        interrupt = ds.interrupt_at;
    }
    if (ps_accept(ps, ";")) {
        if (!declares_tag(&ds)) {
            ps_error(ps, ds.tok, "declaration does not declare anything");
        }
        return NULL;
    }
    do {
        const Token *name = NULL;
        Type *t = parse_declarator(ps, ds.type, &name);
        Node *d;

        if (name == NULL) {
            ps_syntax_error(ps, "expected identifier", NULL);
            break;
        }
        if (interrupt != NULL) {
            holyc_check_interrupt(ps, interrupt, name, t, file_scope && first);
            ds.is_interrupt = 1;
            interrupt = NULL;
        }
        if (first && t->kind == TY_FUNC && ps_at(ps, "{")) {
            define_function(ps, &ds, name, t, file_scope);
            return NULL;
        }
        first = 0;
        d = declare(ps, &ds, name, t, file_scope);
        holyc_declared(ps, &ds, name, t);
        ds.is_interrupt = 0;
        if (d != NULL) {
            tail->next = d;
            tail = d;
        }
    } while (!ps->panic && ps_accept(ps, ","));
    ps_expect(ps, ";");
    return head.next;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
