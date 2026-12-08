/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "type.h"

#include <string.h>

Type ty_void[1] = {{TY_VOID, 0, 1, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_bool[1] = {{TY_BOOL, 1, 1, 1, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_char[1] = {{TY_CHAR, 1, 1, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_uchar[1] = {{TY_CHAR, 1, 1, 1, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_short[1] = {{TY_SHORT, 2, 2, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_ushort[1] = {{TY_SHORT, 2, 2, 1, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_int[1] = {{TY_INT, 4, 4, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_uint[1] = {{TY_INT, 4, 4, 1, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_long[1] = {{TY_LONG, 4, 4, 0, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};
Type ty_ulong[1] = {{TY_LONG, 4, 4, 1, 0, 0, NULL, 0, NULL, NULL, 0, 0, 0, NULL, NULL, NULL}};

static Type *new_type(Arena *a, TypeKind kind, int size, int align)
{
    Type *t = arena_alloc(a, sizeof *t);

    t->kind = kind;
    t->size = size;
    t->align = align;
    return t;
}

Type *type_pointer(Arena *a, Type *base)
{
    Type *t = new_type(a, TY_PTR, 4, 4);

    t->is_unsigned = 1;
    t->base = base;
    return t;
}

Type *type_array(Arena *a, Type *element, int len)
{
    Type *t = new_type(a, TY_ARRAY, len < 0 ? 0 : element->size * len, element->align);

    t->base = element;
    t->array_len = len;
    return t;
}

Type *type_function(Arena *a, Type *ret)
{
    Type *t = new_type(a, TY_FUNC, 0, 1);

    t->base = ret;
    return t;
}

Type *type_record(Arena *a, TypeKind kind, Record *r)
{
    Type *t = new_type(a, kind, 0, 1);

    t->record = r;
    t->next_variant = r->variants;
    r->variants = t;
    return t;
}

Type *type_enum(Arena *a, Record *r)
{
    Type *t = new_type(a, TY_ENUM, 4, 4);

    t->record = r;
    return t;
}

Type *type_qualify(Arena *a, Type *t, int is_const, int is_volatile)
{
    Type *q;

    if (t->kind == TY_ARRAY && (is_const || is_volatile)) {
        /* C99 6.7.3p8: qualifying an array type qualifies its elements. */
        return type_array(a, type_qualify(a, t->base, is_const, is_volatile), t->array_len);
    }
    is_const |= t->is_const;
    is_volatile |= t->is_volatile;
    if (is_const == t->is_const && is_volatile == t->is_volatile) {
        return t;
    }
    q = arena_alloc(a, sizeof *q);
    *q = *t;
    q->is_const = is_const;
    q->is_volatile = is_volatile;
    q->origin = t->origin != NULL ? t->origin : t;
    if (type_is_record(t)) {
        q->next_variant = t->record->variants;
        t->record->variants = q;
    }
    return q;
}

Type *type_unqualified(Type *t)
{
    return t->origin != NULL ? t->origin : t;
}

void type_complete_record(Record *r, Member *fields, int size, int align)
{
    Type *t;

    r->complete = 1;
    r->fields = fields;
    for (t = r->variants; t != NULL; t = t->next_variant) {
        t->fields = fields;
        t->size = size;
        t->align = align;
    }
}

int type_is_integer(const Type *t)
{
    return t->kind >= TY_BOOL && t->kind <= TY_ENUM;
}

int type_is_scalar(const Type *t)
{
    return type_is_integer(t) || t->kind == TY_PTR;
}

int type_is_record(const Type *t)
{
    return t->kind == TY_STRUCT || t->kind == TY_UNION;
}

int type_is_complete(const Type *t)
{
    if (t->kind == TY_VOID || t->kind == TY_FUNC) {
        return 0;
    }
    if (t->kind == TY_ARRAY) {
        return t->array_len >= 0 && type_is_complete(t->base);
    }
    if (type_is_record(t)) {
        return t->record->complete;
    }
    return 1;
}

int type_is_char_array(const Type *t)
{
    return t->kind == TY_ARRAY && t->base->kind == TY_CHAR;
}

int type_rank(const Type *t)
{
    switch (t->kind) {
    case TY_BOOL: return 1;
    case TY_CHAR: return 2;
    case TY_SHORT: return 3;
    case TY_INT:
    case TY_ENUM: return 4;
    case TY_LONG: return 5;
    default: return 0;
    }
}

Type *type_promote(Type *t)
{
    t = type_unqualified(t);
    if (type_is_integer(t) && type_rank(t) <= 4) {
        return t->kind == TY_INT ? t : ty_int;
    }
    return t;
}

/* Every type here is 4 bytes, so no signed type can hold all values of an unsigned one and
 * C99 6.3.1.8 always ends in the unsigned type of the higher rank. */
Type *type_common(Type *a, Type *b)
{
    Type *high;

    a = type_promote(a);
    b = type_promote(b);
    high = type_rank(a) >= type_rank(b) ? a : b;
    if (a->is_unsigned == b->is_unsigned || high->is_unsigned) {
        return high;
    }
    return high->kind == TY_LONG ? ty_ulong : ty_uint;
}

static void append(char *out, int cap, const char *s)
{
    int used = (int)strlen(out);
    int n = (int)strlen(s);

    if (used + n >= cap) {
        n = cap - used - 1;
    }
    if (n > 0) {
        memcpy(out + used, s, (size_t)n);
        out[used + n] = '\0';
    }
}

static const char *basic_name(const Type *t)
{
    static const char *const names[] = {"void", "_Bool", "char", "short", "int", "long"};

    if (t->kind == TY_CHAR && t->is_unsigned) {
        return "unsigned char";
    }
    if (t->kind == TY_INT && t->is_unsigned) {
        return "unsigned int";
    }
    if ((t->kind == TY_SHORT || t->kind == TY_LONG) && t->is_unsigned) {
        return t->kind == TY_SHORT ? "unsigned short" : "unsigned long";
    }
    return names[t->kind];
}

void type_describe(const Type *t, char *out, int cap)
{
    if (t->is_const) {
        append(out, cap, "const ");
    }
    if (t->kind == TY_PTR || t->kind == TY_ARRAY) {
        type_describe(t->base, out, cap);
        append(out, cap, t->kind == TY_PTR ? " *" : "[]");
    } else if (t->kind == TY_FUNC) {
        type_describe(t->base, out, cap);
        append(out, cap, " ()");
    } else if (t->kind >= TY_ENUM) {
        static const char *const tags[] = {"enum ", "", "", "", "struct ", "union "};

        append(out, cap, tags[t->kind - TY_ENUM]);
        append(out, cap, t->record->tag != NULL ? t->record->tag : "<anonymous>");
    } else {
        append(out, cap, basic_name(t));
    }
}

int type_has_volatile_storage(const Type *type)
{
    const Member *member;

    if (type->is_volatile) {
        return 1;
    }
    if (type->kind == TY_ARRAY) {
        return type_has_volatile_storage(type->base);
    }
    if (type_is_record(type)) {
        for (member = type->fields; member != NULL; member = member->next) {
            if (type_has_volatile_storage(member->type)) {
                return 1;
            }
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
