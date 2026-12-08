/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Linkage and redeclaration rules for objects and functions with linkage (C99 6.2.2, 6.7p3,
 * 6.9.2) and the constant check for static initializers (6.6p7). */

static Linkage linkage_of(Parser *ps, const Token *name, Type *t, Storage sc, Obj **prior)
{
    Symbol *visible = scope_find(ps, name->text);

    *prior = visible != NULL && visible->kind == SYM_OBJ && visible->obj->linkage != LINK_NONE
                 ? visible->obj
                 : NULL;
    if (sc == SC_STATIC) {
        return LINK_INTERNAL;
    }
    if (sc == SC_EXTERN || t->kind == TY_FUNC) {
        return *prior != NULL ? (*prior)->linkage : LINK_EXTERNAL;
    }
    return LINK_EXTERNAL;
}

static Obj *find_prior(Parser *ps, const char *name, Linkage link, Obj *visible)
{
    Symbol *sym;

    if (visible != NULL) {
        return visible;
    }
    if (link == LINK_EXTERNAL) {
        sym = scope_find_external(ps, name);
        return sym != NULL ? sym->obj : NULL;
    }
    sym = ps->file_scope->idents;
    for (; sym != NULL; sym = sym->next) {
        if (sym->kind == SYM_OBJ && sym->obj->linkage == LINK_INTERNAL &&
            strcmp(sym->obj->name, name) == 0) {
            return sym->obj;
        }
    }
    return NULL;
}

static void merge(Parser *ps, Obj *obj, const Token *name, Type *t, Linkage link)
{
    if (obj->linkage != link) {
        if (link == LINK_INTERNAL) {
            ps_error(ps, name, "static declaration of '%s' follows non-static declaration",
                     name->text);
        } else {
            ps_error(ps, name, "non-static declaration of '%s' follows static declaration",
                     name->text);
        }
        return;
    }
    if (obj->is_function != (t->kind == TY_FUNC) || !type_compatible(obj->type, t)) {
        ps_error(ps, name, "conflicting types for '%s'", name->text);
        return;
    }
    obj->type = type_composite(ps->arena, t, obj->type);
}

static void bind_name(Parser *ps, const Token *name, Obj *obj)
{
    Symbol *sym = scope_find_local(ps, name->text);

    if (sym != NULL && sym->kind == SYM_OBJ && sym->obj == obj) {
        return;
    }
    if (sym != NULL && sym->kind == SYM_OBJ) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
    } else if (sym != NULL) {
        ps_error(ps, name, "redefinition of '%s' as a different kind of symbol", name->text);
    }
    scope_add(ps, name->text, SYM_OBJ)->obj = obj;
}

/* Declares an object or function with linkage and returns the one Obj that all its
 * declarations share. is_block is set for a block-scope declaration. */
Obj *sema_declare_global(Parser *ps, const Token *name, Type *t, Storage sc, int is_block)
{
    Obj *visible;
    Linkage link = linkage_of(ps, name, t, sc, &visible);
    Obj *obj = find_prior(ps, name->text, link, visible);

    if (link == LINK_EXTERNAL && sc == SC_NONE && t->kind != TY_FUNC && !is_block) {
        Obj *internal = find_prior(ps, name->text, LINK_INTERNAL, NULL);

        if (internal != NULL) {
            obj = internal;
        }
    }
    if (obj != NULL) {
        merge(ps, obj, name, t, link);
    } else {
        obj = obj_static(ps, name->text, t, name);
        obj->linkage = link;
        obj->is_function = t->kind == TY_FUNC;
        if (link == LINK_EXTERNAL) {
            scope_add_external(ps, obj);
        }
    }
    bind_name(ps, name, obj);
    return obj;
}

void sema_define(Parser *ps, Obj *obj, const Token *name)
{
    if (obj->has_init) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
    }
    obj->has_init = 1;
    obj->is_defined = 1;
}

static int item_is_constant(InitItem *item)
{
    Obj *sym = NULL;
    long offset;

    if (item->expr == NULL) {
        return 1;
    }
    if (!type_is_scalar(item->type) || !const_eval_reloc(item->expr, &sym, &offset)) {
        return 0;
    }
    return sym == NULL || item->type->size == 4;
}

void sema_check_static_init(Parser *ps, Init *init)
{
    InitItem *item;

    for (item = init->items; item != NULL; item = item->next) {
        if (!sema_is_error(item->expr) && !item_is_constant(item)) {
            ps_error(ps, item->expr->tok, "initializer element is not a compile-time constant");
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
