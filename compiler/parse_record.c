/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include "diag.h"

#include <string.h>

/* Struct, union and enum specifiers (C99 6.7.2.1 to 6.7.2.3) and integer constant
 * expressions. */

Node *parse_const_expr(Parser *ps, uint32_t *value, const char *what)
{
    Node *e = parse_conditional(ps);
    int ok = 0;

    if (sema_is_error(e)) {
        return NULL;
    }
    if (type_is_integer(e->type)) {
        *value = (uint32_t)const_eval(e, &ok);
    }
    if (!ok) {
        ps_error(ps, e->tok, "%s is not an integer constant", what);
        return NULL;
    }
    return e;
}

static int align_up(int n, int align)
{
    return (n + align - 1) / align * align;
}

static void layout(Record *r, TypeKind kind, Member *fields)
{
    int offset = 0;
    int size = 0;
    int align = 1;
    Member *m;

    for (m = fields; m != NULL; m = m->next) {
        if (m->type->align > align) {
            align = m->type->align;
        }
        if (kind == TY_STRUCT) {
            offset = align_up(offset, m->type->align);
            m->offset = offset;
            offset += m->type->size;
        } else if (m->type->size > size) {
            size = m->type->size;
        }
    }
    if (kind == TY_STRUCT) {
        size = offset;
    }
    type_complete_record(r, fields, align_up(size, align), align);
}

static int is_flexible(Parser *ps, const Type *t, TypeKind kind, const Member *first)
{
    return kind == TY_STRUCT && first != NULL && t->kind == TY_ARRAY && t->array_len < 0 &&
           type_is_complete(t->base) && ps_at(ps, ";") && token_is(ps->tok->next, "}");
}

static Member *find_member(Member *list, const char *name)
{
    for (; list != NULL; list = list->next) {
        if (strcmp(list->name, name) == 0) {
            return list;
        }
    }
    return NULL;
}

static Member *parse_member(Parser *ps, Type *base, TypeKind kind, Member *first)
{
    Member *m = arena_alloc(ps->arena, sizeof *m);
    const Token *name = NULL;
    Type *t = parse_declarator(ps, base, &name);

    if (ps_at(ps, ":")) {
        ps_error(ps, ps->tok, "bit-fields are not supported yet");
        ps_advance(ps);
        parse_conditional(ps);
    }
    if (name == NULL) {
        ps_syntax_error(ps, "expected member name", NULL);
        return NULL;
    }
    if (t->kind == TY_FUNC) {
        ps_error(ps, name, "member '%s' has function type", name->text);
        t = ty_int;
    } else if (!type_is_complete(t) && !is_flexible(ps, t, kind, first)) {
        ps_error(ps, name, "member '%s' has incomplete type", name->text);
        t = ty_int;
    }
    if (find_member(first, name->text) != NULL) {
        ps_error(ps, name, "duplicate member '%s'", name->text);
    }
    m->name = name->text;
    m->tok = name;
    m->type = t;
    return m;
}

static Member *parse_members(Parser *ps, TypeKind kind)
{
    Member *head = NULL;
    Member **tail = &head;

    while (!ps_at(ps, "}") && ps->tok->kind != TK_EOF) {
        DeclSpec ds;

        if (ps_at_keyword(ps, "_Static_assert")) {
            parse_static_assert(ps);
            continue;
        }
        if (c_leak_statement(ps, 0) || !parse_declspec(ps, &ds, 0)) {
            ps_syntax_error(ps, "expected member declaration", NULL);
        } else if (ps_at(ps, ";")) {
            ps_error(ps, ps->tok, "declaration does not declare anything");
        } else {
            do {
                Member *m = parse_member(ps, ds.type, kind, head);

                if (m != NULL) {
                    *tail = m;
                    tail = &m->next;
                }
            } while (!ps->panic && ps_accept(ps, ","));
        }
        ps_expect(ps, ";");
        ps_sync(ps);
    }
    return head;
}

static Type *record(Parser *ps, TypeKind kind);

/* Called after 'struct' or 'union'. Nested definitions are capped like other nesting. */
Type *parse_record(Parser *ps, TypeKind kind)
{
    Type *t;

    if (!ps_nest(ps, NEST_RECORD)) {
        if (ps->tok->kind == TK_IDENT) {
            ps_advance(ps);
        }
        if (ps_at(ps, "{")) {
            ps_skip_braces(ps);
        }
        return ty_int;
    }
    t = record(ps, kind);
    ps_unnest(ps, NEST_RECORD);
    return t;
}

static Type *record(Parser *ps, TypeKind kind)
{
    const Token *tag = NULL;
    Symbol *sym = NULL;
    Record *r;
    Type *t;
    Member *fields;
    int errors;

    if (ps->tok->kind == TK_IDENT && !ps_is_keyword(ps->tok)) {
        tag = ps->tok;
        ps_advance(ps);
        /* "struct s;" declares a new tag in this scope; other uses may name an outer one. */
        sym = scope_find_tag(ps, tag->text, ps_at(ps, ";") || ps_at(ps, "{"));
    }
    if (sym != NULL && sym->type->kind != kind) {
        ps_error(ps, tag, "'%s' is not a %s tag", tag->text,
                 kind == TY_STRUCT ? "struct" : "union");
        sym = NULL;
    }
    if (!ps_at(ps, "{")) {
        if (tag == NULL) {
            ps_syntax_error(ps, "expected '{'", NULL);
            return ty_int;
        }
        if (sym != NULL) {
            return sym->type;
        }
    } else if (sym != NULL && sym->type->record->complete) {
        ps_error(ps, tag, "redefinition of '%s %s'", kind == TY_STRUCT ? "struct" : "union",
                 tag->text);
        sym = NULL;
    }
    if (sym != NULL) {
        t = sym->type;
    } else {
        r = arena_alloc(ps->arena, sizeof *r);
        r->tag = tag != NULL ? tag->text : NULL;
        r->unit = (int)(ps->unit - ps->prog->units);
        t = type_record(ps->arena, kind, r);
        if (tag != NULL) {
            scope_add_tag(ps, tag->text, t);
        }
    }
    if (!ps_accept(ps, "{")) {
        return t;
    }
    errors = diag_count();
    fields = parse_members(ps, kind);
    if (fields == NULL && ps_at(ps, "}") && !ps->panic && diag_count() == errors) {
        ps_error(ps, ps->tok, "%s has no members", kind == TY_STRUCT ? "struct" : "union");
    }
    ps_expect(ps, "}");
    layout(t->record, kind, fields);
    return t;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
