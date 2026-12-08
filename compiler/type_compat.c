/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "type.h"

#include <string.h>

/* Type compatibility and composite types (C99 6.2.7). */

static int params_compatible(const Type *a, const Type *b)
{
    const Param *p = a->params;
    const Param *q = b->params;

    if (!a->is_prototype || !b->is_prototype) {
        return 1;
    }
    if (a->param_count != b->param_count || a->is_variadic != b->is_variadic) {
        return 0;
    }
    for (; p != NULL; p = p->next, q = q->next) {
        if (!type_compatible(type_unqualified(p->type), type_unqualified(q->type))) {
            return 0;
        }
    }
    return 1;
}

static int members_compatible(const Member *m, const Member *n)
{
    for (; m != NULL && n != NULL; m = m->next, n = n->next) {
        if (strcmp(m->name, n->name) != 0 || m->offset != n->offset ||
            !type_compatible(m->type, n->type)) {
            return 0;
        }
    }
    return m == NULL && n == NULL;
}

static int records_compatible(Record *a, Record *b)
{
    int same;

    if (a == b) {
        return 1;
    }
    if (a->unit == b->unit || (a->tag == NULL) != (b->tag == NULL) ||
        (a->tag != NULL && strcmp(a->tag, b->tag) != 0)) {
        return 0;
    }
    if (!a->complete || !b->complete || a->comparing) {
        return 1;
    }
    a->comparing = 1;
    same = members_compatible(a->fields, b->fields);
    a->comparing = 0;
    return same;
}

int type_same_record(const Type *a, const Type *b)
{
    return type_is_record(a) && a->kind == b->kind && records_compatible(a->record, b->record);
}

int type_compatible(const Type *a, const Type *b)
{
    if (a == b) {
        return 1;
    }
    /* The kinds of volatile differ only in what they document (QUAL_*), so any two agree. */
    if (a->is_const != b->is_const || !a->is_volatile != !b->is_volatile) {
        return 0;
    }
    if ((a->kind == TY_ENUM && b->kind == TY_INT && !b->is_unsigned) ||
        (b->kind == TY_ENUM && a->kind == TY_INT && !a->is_unsigned)) {
        return 1;
    }
    if (a->kind != b->kind) {
        return 0;
    }
    switch (a->kind) {
    case TY_PTR: return type_compatible(a->base, b->base);
    case TY_ARRAY:
        return type_compatible(a->base, b->base) &&
               (a->array_len < 0 || b->array_len < 0 || a->array_len == b->array_len);
    case TY_FUNC: return type_compatible(a->base, b->base) && params_compatible(a, b);
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM: return records_compatible(a->record, b->record);
    default: return a->is_unsigned == b->is_unsigned;
    }
}

static int has_defaults(const Type *fn)
{
    const Param *p;

    for (p = fn->params; p != NULL; p = p->next) {
        if (p->def_arg != NULL) {
            return 1;
        }
    }
    return 0;
}

Type *type_composite(Arena *a, Type *x, Type *y)
{
    Type *t;

    if (x->kind == TY_ARRAY && x->array_len < 0 && y->array_len >= 0) {
        return y;
    }
    if (x->kind == TY_FUNC && !x->is_prototype && y->is_prototype) {
        return y;
    }
    if (x->kind == TY_FUNC && x->is_prototype && y->is_prototype && !has_defaults(x) &&
        has_defaults(y)) {
        return y; /* HolyC32: a redeclaration without defaults keeps the earlier ones */
    }
    if (x->kind == TY_PTR && x->base != y->base) {
        t = type_pointer(a, type_composite(a, x->base, y->base));
        return type_qualify(a, t, x->is_const, x->is_volatile);
    }
    if (x->is_volatile != y->is_volatile) {
        return type_qualify(a, x, 0, y->is_volatile); /* both kinds of volatile apply */
    }
    return x;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
