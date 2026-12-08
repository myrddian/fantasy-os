/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* The runtime's sources follow the user's files, so a user function that shares a runtime name
 * is found when the runtime's definition is parsed. Say so, and point at the user's. The units
 * main added are flagged, so the test does not depend on any path. */
static void report_redefinition(Parser *ps, const Obj *first, const Token *name)
{
    if (ps->unit->is_runtime && !first->def_runtime && first->def_tok != NULL) {
        ps_error(ps, first->def_tok, "redefinition of '%s' (also defined by the runtime)",
                 name->text);
        return;
    }
    ps_error(ps, name, "redefinition of '%s'", name->text);
}

/* Function definitions (C99 6.9.1) and the translation-unit loop. */

static void declare_params(Parser *ps, Obj *fn, Type *type)
{
    Obj **tail = &fn->params;
    Param *p;

    for (p = type->params; p != NULL; p = p->next) {
        Obj *obj;

        if (p->name == NULL) {
            ps_error(ps, p->tok, "parameter name omitted");
            continue;
        }
        if (!type_is_complete(p->type)) {
            ps_error(ps, p->tok, "parameter '%s' has incomplete type", p->name);
        }
        if (scope_find_local(ps, p->name) != NULL) {
            ps_error(ps, p->tok, "redefinition of parameter '%s'", p->name);
        }
        obj = obj_local(ps, p->name, p->type, p->tok);
        obj->is_param = 1;
        scope_add(ps, p->name, SYM_OBJ)->obj = obj;
        *tail = obj;
        tail = &obj->next_param;
    }
}

void ps_check_labels(Parser *ps, Obj *fn)
{
    Label *l;

    for (l = fn->labels; l != NULL; l = l->next) {
        if (!l->defined) {
            ps_error(ps, l->tok, "use of undeclared label '%s'", l->name);
        }
    }
}

/* Called with the declarator parsed and the current token at the body's '{'. */
void parse_function(Parser *ps, const DeclSpec *ds, const Token *name, Type *type)
{
    Obj *fn;
    Type *ret = type->base;

    if (ds->storage == SC_TYPEDEF || ds->storage == SC_AUTO || ds->storage == SC_REGISTER) {
        ps_error(ps, ds->tok, "invalid storage class for a function definition");
    }
    fn = sema_declare_global(ps, name, type, ds->storage == SC_STATIC ? SC_STATIC : SC_NONE, 0);
    if (!fn->is_function || fn->type->kind != TY_FUNC) {
        /* The name is an object, already reported: check the body against a detached Obj. */
        fn = obj_new(ps, name->text, type, name);
        fn->is_function = 1;
    }
    if (fn->body != NULL) {
        report_redefinition(ps, fn, name);
    } else {
        holyc_mark_interrupt(ps, fn, name, ds->is_interrupt);
    }
    parse_inline_policy(ps, &fn->inline_policy, ds->inline_policy, name);
    fn->def_tok = name;
    fn->def_runtime = ps->unit->is_runtime;
    if (ret->kind != TY_VOID && !type_is_complete(ret)) {
        ps_error(ps, name, "function '%s' has incomplete return type", name->text);
    }
    fn->is_defined = 1;
    fn->params = NULL;
    fn->locals = NULL;
    fn->labels = NULL;
    ps->fn = fn;
    ps->fn_name = NULL;
    ps->locals_tail = NULL;
    scope_push(ps);
    declare_params(ps, fn, type);
    fn->body = parse_compound(ps, 0);
    scope_pop(ps);
    ps_check_labels(ps, fn);
    ps->fn = NULL;
}

static void parse_unit(Parser *ps)
{
    scope_push(ps);
    ps->file_scope = ps->scope;
    while (ps->tok->kind != TK_EOF) {
        const Token *before = ps->tok;

        if (ps_accept(ps, ";")) {
            continue;
        }
        if (c_leak_statement(ps, 1)) {
            /* reported: resynchronized below */
        } else if (holyc(ps) && !ps_at_declaration(ps)) {
            holyc_toplevel_statement(ps); /* a HolyC32 top-level statement */
        } else {
            parse_declaration(ps, 1);
        }
        ps_sync(ps);
        if (ps->tok == before) {
            ps_advance(ps);
        }
    }
    holyc_finish_unit(ps);
    scope_pop(ps);
}

Program *parse_program(TokenList **files, int count, int isa)
{
    static Arena arena;
    Program *prog = arena_alloc(&arena, sizeof *prog);
    Symbol *externals = NULL;
    Obj *tail = NULL;
    int i;

    prog->units = arena_alloc(&arena, sizeof *prog->units * (size_t)(count > 0 ? count : 1));
    prog->unit_count = count;
    prog->isa = isa;
    for (i = 0; i < count; i++) {
        Parser ps;

        memset(&ps, 0, sizeof ps);
        ps.arena = &arena;
        ps.prog = prog;
        ps.unit = &prog->units[i];
        ps.unit->path = files[i]->path;
        ps.unit->dialect = files[i]->dialect;
        ps.unit->is_runtime = files[i]->is_runtime;
        ps.dialect = files[i]->dialect;
        ps.tok = files[i]->tokens;
        ps.externals = &externals;
        ps.objects_tail = tail;
        parse_unit(&ps);
        tail = ps.objects_tail;
    }
    return prog;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
