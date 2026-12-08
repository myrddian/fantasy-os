/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/*
 * HolyC32 declarations (spec/lang/holyc32-v1.md): the built-in type names, device objects,
 * the checks on interrupt handlers, and top-level statements. Every entry point does nothing
 * outside a HolyC32 unit, so C files never accept this syntax.
 */

typedef struct HolycType {
    const char *name;
    Type *type;
} HolycType;

static const HolycType holyc_types[] = {
    {"U0", ty_void},     {"U8", ty_uchar}, {"I8", ty_char}, {"U16", ty_ushort},
    {"I16", ty_short},   {"U32", ty_uint}, {"I32", ty_int}, {"Bool", ty_bool},
    {NULL, NULL}};

int holyc(const Parser *ps)
{
    return ps->dialect == DIALECT_HOLYC;
}

static Type *find_type(const Token *t)
{
    int i;

    for (i = 0; t->kind == TK_IDENT && holyc_types[i].name != NULL; i++) {
        if (strcmp(t->text, holyc_types[i].name) == 0) {
            return holyc_types[i].type;
        }
    }
    return NULL;
}

/* Takes a built-in type name such as U8 and returns its type. */
Type *holyc_type_name(Parser *ps)
{
    Type *t = holyc(ps) ? find_type(ps->tok) : NULL;

    if (t != NULL) {
        ps_advance(ps);
    }
    return t;
}

int holyc_is_typename(Parser *ps, const Token *t)
{
    return holyc(ps) && t->kind == TK_IDENT &&
           (find_type(t) != NULL || strcmp(t->text, "class") == 0);
}

int holyc_at_declaration(Parser *ps)
{
    return holyc(ps) && (ps_at_keyword(ps, "device") || ps_at_keyword(ps, "interrupt"));
}

/* The address after '@': a word-aligned integer constant for a word, and so on. */
static int device_address(Parser *ps, const Type *t, uint32_t *addr)
{
    const Token *at = ps->tok;

    if (parse_const_expr(ps, addr, "device address") == NULL) {
        return 0;
    }
    if (t->align > 1 && *addr % (uint32_t)t->align != 0) {
        ps_error(ps, at, "device address 0x%x is not aligned for its type", (unsigned)*addr);
        return 0;
    }
    return 1;
}

static void declare_device(Parser *ps, const Token *name, Type *t, uint32_t addr)
{
    Obj *obj = obj_static(ps, name->text, type_qualify(ps->arena, t, 0, QUAL_DEVICE), name);

    obj->is_device = 1;
    obj->is_defined = 1;
    obj->device_addr = addr;
    if (scope_find_local(ps, name->text) != NULL) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
        return;
    }
    scope_add(ps, name->text, SYM_OBJ)->obj = obj;
}

/* device T NAME @ ADDR; at file or block scope. The object is volatile and never emitted. */
static void parse_device(Parser *ps)
{
    const Token *name = NULL;
    DeclSpec ds;
    Type *t;
    uint32_t addr = 0;

    ps_advance(ps);
    if (!parse_declspec(ps, &ds, 0)) {
        ps_syntax_error(ps, "expected a type name", NULL);
        return;
    }
    t = parse_declarator(ps, ds.type, &name);
    if (name == NULL) {
        ps_syntax_error(ps, "expected identifier", NULL);
        return;
    }
    if (ps_accept(ps, "=")) {
        ps_error(ps, name, "device '%s' cannot have an initializer", name->text);
        parse_assign(ps);
    }
    if (t->kind == TY_FUNC) {
        ps_error(ps, name, "device '%s' cannot be a function", name->text);
    } else if (!type_is_complete(t)) {
        ps_error(ps, name, "device '%s' has incomplete type", name->text);
    }
    if (!ps_accept(ps, "@")) {
        ps_error(ps, name, "device '%s' needs an address: device T NAME @ ADDR;", name->text);
    } else {
        device_address(ps, t, &addr);
    }
    if (t->kind != TY_FUNC) {
        declare_device(ps, name, t, addr);
    }
    ps_expect(ps, ";");
}

/* Handles a declaration that starts with a HolyC32 keyword other than interrupt. */
int holyc_declaration(Parser *ps, int file_scope)
{
    (void)file_scope;
    if (!holyc(ps) || !ps_at_keyword(ps, "device")) {
        return 0;
    }
    parse_device(ps);
    return 1;
}

/* at is the 'interrupt' keyword or the __interrupt specifier of a declaration of name with type
 * t: a definition, or a prototype so that the handler can be installed before it is defined. */
void holyc_check_interrupt(Parser *ps, const Token *at, const Token *name, Type *t,
                           int file_scope)
{
    if (t->kind != TY_FUNC) {
        ps_error(ps, at, "'%s' applies only to functions", at->text);
        return;
    }
    if (!file_scope) {
        ps_error(ps, at, "interrupt handler '%s' must be %s at file scope", name->text,
                 ps_at(ps, "{") ? "defined" : "declared");
        return;
    }
    if (t->params != NULL || t->is_variadic) {
        ps_error(ps, t->params != NULL ? t->params->tok : name,
                 "interrupt handler '%s' cannot take parameters", name->text);
    }
    if (t->base->kind != TY_VOID) {
        ps_error(ps, name, "interrupt handler '%s' must return %s", name->text,
                 holyc(ps) ? "U0" : "void");
    }
}

/* Records whether a declaration of function fn says 'interrupt' or __interrupt. Every HolyC32
 * declaration, every C declaration with __interrupt and every definition, in either dialect,
 * must agree: a C definition without __interrupt is "without interrupt". Other C prototypes
 * are not compared, so a C file can declare a HolyC32 handler to take its address. */
void holyc_mark_interrupt(Parser *ps, Obj *fn, const Token *name, int is_interrupt)
{
    int kind = is_interrupt ? 1 : -1;

    if (fn == NULL || !fn->is_function) {
        return;
    }
    if (fn->interrupt_decl != 0 && fn->interrupt_decl != kind) {
        ps_error(ps, name, "conflicting declarations of '%s': %s", name->text,
                 is_interrupt ? "declared earlier without 'interrupt'"
                              : "declared earlier as an interrupt handler");
        return;
    }
    fn->interrupt_decl = kind;
    fn->is_interrupt = is_interrupt;
}

/* After a declaration (not a definition) of name with type t in a HolyC32 unit, or with
 * __interrupt in a C unit. */
void holyc_declared(Parser *ps, const DeclSpec *ds, const Token *name, Type *t)
{
    Symbol *sym;

    if ((!holyc(ps) && !ds->is_interrupt) || t->kind != TY_FUNC || ds->storage == SC_TYPEDEF) {
        return;
    }
    sym = scope_find(ps, name->text);
    if (sym != NULL && sym->kind == SYM_OBJ) {
        holyc_mark_interrupt(ps, sym->obj, name, ds->is_interrupt);
    }
}

/* The unit's routine for its top-level statements, created on first use. */
static Obj *toplevel_routine(Parser *ps)
{
    Obj *fn = ps->unit->toplevel;
    Type *t;

    if (fn != NULL) {
        return fn;
    }
    t = type_function(ps->arena, ty_void);
    t->is_prototype = 1;
    fn = obj_static(ps, "__cc_unit_toplevel", t, ps->tok);
    fn->linkage = LINK_INTERNAL;
    fn->is_function = 1;
    fn->is_defined = 1;
    fn->body = node_new(ps->arena, ND_BLOCK, ps->tok);
    ps->unit->toplevel = fn;
    return fn;
}

/* Parses one top-level statement into the unit's routine. Declarations between statements
 * stay file-scope declarations, so the routine's locals are only those of its statements. */
void holyc_toplevel_statement(Parser *ps)
{
    Obj *fn = toplevel_routine(ps);
    Node *s;

    ps->fn = fn;
    ps->fn_name = ps->tl_fn_name;
    ps->locals_tail = ps->tl_locals_tail;
    s = parse_stmt(ps);
    ps->tl_fn_name = ps->fn_name;
    ps->tl_locals_tail = ps->locals_tail;
    ps->fn = NULL;
    ps->fn_name = NULL;
    ps->locals_tail = NULL;
    if (ps->tl_last == NULL) {
        fn->body->body = s;
    } else {
        ps->tl_last->next = s;
    }
    ps->tl_last = s;
}

void holyc_finish_unit(Parser *ps)
{
    if (ps->unit->toplevel != NULL) {
        ps_check_labels(ps, ps->unit->toplevel);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
