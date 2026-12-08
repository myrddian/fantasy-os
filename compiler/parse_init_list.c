/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse_init.h"

#include <string.h>

/*
 * Brace-enclosed and elided initializer lists, and designators (C99 6.7.8p17 to p20). A
 * designator chain such as .a.x = 1 moves the current position into a; the elements after it
 * continue filling a, as brace elision would, until a designator or the end of a ends that.
 */

static int element_count(InitCtx *c, const Type *t)
{
    const Member *m;
    int n = 0;

    if (t->kind == TY_ARRAY) {
        return t == c->open ? 0x7FFFFFFF : t->array_len;
    }
    for (m = t->fields; m != NULL; m = m->next) {
        n++;
    }
    return t->kind == TY_UNION && n > 1 ? 1 : n;
}

static Type *element(const Type *t, int index, int *offset)
{
    Member *m = t->fields;

    if (t->kind == TY_ARRAY) {
        *offset = index * t->base->size;
        return t->base;
    }
    while (index > 0) {
        m = m->next;
        index--;
    }
    *offset = m->offset;
    return m->type;
}

static void note_index(InitCtx *c, const Type *t, int index)
{
    if (t == c->open && index + 1 > c->open_len) {
        c->open_len = index + 1;
    }
}

/* Skips the rest of a designation after an error in its designators: up to '=' and past the
 * value, or to the ',' or '}' that ends the element. */
static void skip_designation(InitCtx *c)
{
    while (!ps_at(c->ps, "=") && !ps_at(c->ps, ",") && !ps_at(c->ps, "}") &&
           c->ps->tok->kind != TK_EOF) {
        ps_advance(c->ps);
    }
    if (ps_accept(c->ps, "=")) {
        init_skip_value(c);
    }
}

/* [constant] for an array; returns the index, or -1 after an error. */
static int array_designator(InitCtx *c, const Type *t)
{
    Parser *ps = c->ps;
    const Token *at;
    uint32_t value = 0;

    ps_advance(ps);
    at = ps->tok;
    if (parse_const_expr(ps, &value, "array designator") == NULL) {
        return -1;
    }
    ps_expect(ps, "]");
    if (t->kind != TY_ARRAY) {
        ps_error(ps, at, "array designator used for a non-array type");
        return -1;
    }
    if ((t != c->open && value >= (uint32_t)t->array_len) ||
        value > 0x00FFFFFFu / (uint32_t)t->base->size) {
        ps_error(ps, at, "array index %u is out of bounds", (unsigned)value);
        return -1;
    }
    note_index(c, t, (int)value);
    return (int)value;
}

/* .name for a struct or union; returns the member's index, or -1 after an error. */
static int member_designator(InitCtx *c, Type *t)
{
    Parser *ps = c->ps;
    const Token *name;
    const Member *m;
    int index = 0;
    char text[80] = "";

    ps_advance(ps);
    name = ps_expect_ident(ps);
    if (name == NULL) {
        return -1;
    }
    if (!type_is_record(t)) {
        ps_error(ps, name, "field designator used for a non-struct type");
        return -1;
    }
    for (m = t->fields; m != NULL; m = m->next) {
        if (strcmp(m->name, name->text) == 0) {
            return index;
        }
        index++;
    }
    type_describe(t, text, (int)sizeof text);
    ps_error(ps, name, "no member named '%s' in '%s'", name->text, text);
    return -1;
}

/* Parses one designator of a chain for an element of t, then the rest of the chain and the
 * value. Returns the index after the designated element, or -1 after an error. */
static int designate(InitCtx *c, Type *t, int offset)
{
    int index = ps_at(c->ps, "[") ? array_designator(c, t) : member_designator(c, t);
    int sub_offset = 0;
    Type *sub;

    if (index < 0) {
        return -1;
    }
    sub = element(t, index, &sub_offset);
    if (init_is_designator(c->ps->tok) && init_is_aggregate(sub)) {
        int next = designate(c, sub, offset + sub_offset);

        if (next < 0) {
            return -1;
        }
        init_fill(c, sub, offset + sub_offset, next, 0, 0);
        return index + 1;
    }
    ps_expect(c->ps, "=");
    init_value(c, sub, offset + sub_offset);
    return index + 1;
}

static void excess(InitCtx *c, const Type *t, int *reported)
{
    if (!*reported) {
        ps_error(c->ps, c->ps->tok, "excess elements in %s initializer",
                 t->kind == TY_ARRAY ? "array" : t->kind == TY_STRUCT ? "struct" : "union");
        *reported = 1;
    }
    init_skip_value(c);
}

/* Fills the elements of the aggregate t from index on. A braced list runs to its '}'; an
 * elided one stops when t is full or a designator belongs to an outer level. */
void init_fill(InitCtx *c, Type *t, int offset, int index, int braced, int first)
{
    Parser *ps = c->ps;
    int count = element_count(c, t);
    int reported = 0;

    for (;; first = 0) {
        int sub_offset;

        if (!first) {
            if (!ps_at(ps, ",") || token_is(ps->tok->next, "}")) {
                return;
            }
            if (!braced && (init_is_designator(ps->tok->next) || index >= count)) {
                return;
            }
            ps_advance(ps);
        } else if (ps_at(ps, "}")) {
            return;
        }
        if (ps->panic) {
            return;
        }
        if (init_is_designator(ps->tok)) {
            int next;

            if (!braced) {
                return;
            }
            next = designate(c, t, offset);
            if (next < 0) {
                skip_designation(c);
            } else {
                index = next;
            }
        } else if (index >= count) {
            excess(c, t, &reported);
        } else {
            Type *sub = element(t, index, &sub_offset);

            note_index(c, t, index);
            init_value(c, sub, offset + sub_offset);
            index++;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
