/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

/* Enum specifiers (C99 6.7.2.2). Enumeration constants are int, and so is every enum type's
 * representation. */

static void parse_enumerator(Parser *ps, uint32_t *next, int *overflow)
{
    const Token *name = ps_expect_ident(ps);
    Symbol *sym;
    uint32_t value = *next;

    if (name == NULL) {
        return;
    }
    if (ps_accept(ps, "=")) {
        Node *e = parse_const_expr(ps, &value, "enumerator value");

        if (e != NULL && e->type->is_unsigned && (value & 0x80000000u) != 0) {
            ps_error(ps, e->tok, "enumerator value is out of range for int");
        }
        *overflow = 0;
    } else if (*overflow) {
        ps_error(ps, name, "enumerator value is out of range for int");
    }
    sym = scope_find_local(ps, name->text);
    if (sym != NULL) {
        ps_error(ps, name, "redefinition of '%s'", name->text);
    }
    sym = scope_add(ps, name->text, SYM_ENUM_CONST);
    sym->value = value;
    *overflow = value == 0x7FFFFFFFu;
    *next = value + 1u;
}

/* Called after 'enum'. */
Type *parse_enum(Parser *ps)
{
    const Token *tag = NULL;
    Symbol *sym = NULL;
    Record *r;
    Type *t;
    uint32_t next = 0;
    int overflow = 0;

    if (ps->tok->kind == TK_IDENT && !ps_is_keyword(ps->tok)) {
        tag = ps->tok;
        ps_advance(ps);
        sym = scope_find_tag(ps, tag->text, ps_at(ps, "{"));
    }
    if (sym != NULL && sym->type->kind != TY_ENUM) {
        ps_error(ps, tag, "'%s' is not an enum tag", tag->text);
        sym = NULL;
    }
    if (!ps_at(ps, "{")) {
        if (tag == NULL) {
            ps_syntax_error(ps, "expected '{'", NULL);
            return ty_int;
        }
        if (sym == NULL) {
            ps_error(ps, tag, "enum '%s' is not defined", tag->text);
            return ty_int;
        }
        return sym->type;
    }
    if (sym != NULL) {
        ps_error(ps, tag, "redefinition of 'enum %s'", tag->text);
    }
    r = arena_alloc(ps->arena, sizeof *r);
    r->tag = tag != NULL ? tag->text : NULL;
    r->unit = (int)(ps->unit - ps->prog->units);
    r->complete = 1;
    t = type_enum(ps->arena, r);
    if (tag != NULL) {
        scope_add_tag(ps, tag->text, t);
    }
    ps_advance(ps);
    do {
        if (ps_at(ps, "}")) {
            break;
        }
        parse_enumerator(ps, &next, &overflow);
    } while (!ps->panic && ps_accept(ps, ","));
    ps_expect(ps, "}");
    return t;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
