/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/*
 * Scopes and objects. Each scope holds ordinary identifiers and tags (C99 6.2.3). Objects and
 * functions with external linkage are also kept in one program-wide table, so declarations
 * in different files and block-scope extern declarations name the same Obj.
 */

static const char *const type_keywords[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "_Bool",
    "_Complex", "_Imaginary", "struct", "union", "enum", "const", "volatile", "restrict",
    "__shared", "__device", "__builtin_va_list", NULL};

void scope_push(Parser *ps)
{
    Scope *s = arena_alloc(ps->arena, sizeof *s);

    s->parent = ps->scope;
    ps->scope = s;
}

void scope_pop(Parser *ps)
{
    ps->scope = ps->scope->parent;
}

static Symbol *find_in(Symbol *list, const char *name)
{
    for (; list != NULL; list = list->next) {
        if (strcmp(list->name, name) == 0) {
            return list;
        }
    }
    return NULL;
}

Symbol *scope_find(Parser *ps, const char *name)
{
    Scope *s;

    for (s = ps->scope; s != NULL; s = s->parent) {
        Symbol *sym = find_in(s->idents, name);

        if (sym != NULL) {
            return sym;
        }
    }
    return NULL;
}

Symbol *scope_find_local(Parser *ps, const char *name)
{
    return find_in(ps->scope->idents, name);
}

static Symbol *new_symbol(Parser *ps, const char *name, Symbol **list)
{
    Symbol *sym = arena_alloc(ps->arena, sizeof *sym);

    sym->name = name;
    sym->next = *list;
    *list = sym;
    return sym;
}

Symbol *scope_add(Parser *ps, const char *name, SymKind kind)
{
    Symbol *sym = new_symbol(ps, name, &ps->scope->idents);

    sym->kind = kind;
    return sym;
}

Symbol *scope_find_tag(Parser *ps, const char *name, int local_only)
{
    Scope *s;

    for (s = ps->scope; s != NULL; s = local_only ? NULL : s->parent) {
        Symbol *sym = find_in(s->tags, name);

        if (sym != NULL) {
            return sym;
        }
    }
    return NULL;
}

Symbol *scope_add_tag(Parser *ps, const char *name, Type *t)
{
    Symbol *sym = new_symbol(ps, name, &ps->scope->tags);

    sym->type = t;
    return sym;
}

Symbol *scope_find_external(Parser *ps, const char *name)
{
    return find_in(*ps->externals, name);
}

void scope_add_external(Parser *ps, Obj *obj)
{
    Symbol *sym = new_symbol(ps, obj->name, ps->externals);

    sym->kind = SYM_OBJ;
    sym->obj = obj;
}

Obj *obj_new(Parser *ps, const char *name, Type *t, const Token *tok)
{
    Obj *obj = arena_alloc(ps->arena, sizeof *obj);

    obj->name = name;
    obj->type = t;
    obj->tok = tok;
    obj->id = ps->prog->next_id;
    ps->prog->next_id++;
    return obj;
}

Obj *obj_static(Parser *ps, const char *name, Type *t, const Token *tok)
{
    Obj *obj = obj_new(ps, name, t, tok);

    if (ps->objects_tail == NULL) {
        ps->prog->objects = obj;
    } else {
        ps->objects_tail->next = obj;
    }
    ps->objects_tail = obj;
    return obj;
}

Obj *obj_local(Parser *ps, const char *name, Type *t, const Token *tok)
{
    Obj *obj = obj_new(ps, name, t, tok);

    obj->is_local = 1;
    obj->is_defined = 1;
    if (ps->locals_tail == NULL) {
        ps->fn->locals = obj;
    } else {
        ps->locals_tail->next = obj;
    }
    ps->locals_tail = obj;
    return obj;
}

/* A string literal is an anonymous static char array holding its bytes and a final NUL. */
Obj *obj_string(Parser *ps, const Token *tok)
{
    Type *t = type_array(ps->arena, ty_char, tok->str_len + 1);
    Obj *obj = obj_static(ps, NULL, t, tok);
    InitItem *item = arena_alloc(ps->arena, sizeof *item);

    obj->is_string = 1;
    obj->is_defined = 1;
    obj->has_init = 1;
    item->type = t;
    item->bytes = tok->str;
    item->len = tok->str_len;
    obj->init.items = item;
    obj->init.zero_fill = 1;
    return obj;
}

int ps_is_typename(Parser *ps, const Token *t)
{
    Symbol *sym;
    int i;

    if (t->kind != TK_IDENT) {
        return 0;
    }
    if (holyc_is_typename(ps, t)) {
        return 1;
    }
    for (i = 0; type_keywords[i] != NULL; i++) {
        if (strcmp(t->text, type_keywords[i]) == 0) {
            return 1;
        }
    }
    sym = scope_find(ps, t->text);
    return sym != NULL && sym->kind == SYM_TYPEDEF;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
