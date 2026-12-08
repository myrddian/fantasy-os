/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Declaration specifiers and type names (C99 6.7.1 to 6.7.4, 6.7.6). */

enum {
    SPEC_VOID,
    SPEC_BOOL,
    SPEC_CHAR,
    SPEC_SHORT,
    SPEC_INT,
    SPEC_LONG,
    SPEC_SIGNED,
    SPEC_UNSIGNED,
    SPEC_FLOAT,
    SPEC_DOUBLE,
    SPEC_COMPLEX,
    SPEC_COUNT
};

static const char *const spec_names[SPEC_COUNT] = {
    "void", "_Bool", "char", "short", "int", "long", "signed", "unsigned", "float", "double",
    "_Complex"};

static const char *const storage_names[] = {"typedef", "extern", "static", "auto", "register"};

typedef struct Specs {
    int count[SPEC_COUNT];
    const Token *at[SPEC_COUNT]; /* the latest token of each kind */
    Type *other;                 /* a struct, union, enum, typedef name or va_list */
    int is_const;
    int is_volatile;
} Specs;

static int spec_index(const Token *t)
{
    int i;

    for (i = 0; i < SPEC_COUNT; i++) {
        if (strcmp(t->text, spec_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

static int take_storage(Parser *ps, DeclSpec *ds, int allow_storage)
{
    int i;

    for (i = 0; i < 5; i++) {
        if (strcmp(ps->tok->text, storage_names[i]) == 0) {
            if (!allow_storage) {
                ps_error(ps, ps->tok, "storage class '%s' is not allowed here", storage_names[i]);
            } else if (ds->storage != SC_NONE) {
                ps_error(ps, ps->tok, "multiple storage classes in declaration");
            } else {
                ds->storage = (Storage)(SC_TYPEDEF + i);
            }
            ps_advance(ps);
            return 1;
        }
    }
    return 0;
}

/* The __interrupt function specifier (spec/lang/c-builtins-v1.md#interrupt-handlers), which
 * parse_declaration checks like HolyC32's 'interrupt'. */
static void take_interrupt(Parser *ps, DeclSpec *ds, int allow_storage)
{
    if (!allow_storage) {
        ps_error(ps, ps->tok, "'__interrupt' applies only to functions");
    } else {
        ds->interrupt_at = ps->tok;
    }
    ps_advance(ps);
}

static int has_basic(const Specs *s)
{
    int i;

    for (i = 0; i < SPEC_COUNT; i++) {
        if (s->count[i] != 0) {
            return 1;
        }
    }
    return 0;
}

/* Takes a struct, union, enum, typedef name or __builtin_va_list. */
static int take_other(Parser *ps, Specs *s)
{
    const Token *t = ps->tok;
    Symbol *sym;
    Type *found;

    if (ps_accept_keyword(ps, "struct") || ps_accept_keyword(ps, "union") ||
        (holyc(ps) && ps_accept_keyword(ps, "class"))) {
        found = parse_record(ps, t->text[0] == 'u' ? TY_UNION : TY_STRUCT);
    } else if ((found = holyc_type_name(ps)) != NULL) {
        /* a HolyC32 type name such as U8 */
    } else if (ps_accept_keyword(ps, "enum")) {
        found = parse_enum(ps);
    } else if (ps_accept_keyword(ps, "__builtin_va_list")) {
        found = type_pointer(ps->arena, ty_char);
    } else {
        sym = scope_find(ps, t->text);
        if (sym == NULL || sym->kind != SYM_TYPEDEF || s->other != NULL || has_basic(s)) {
            return 0;
        }
        s->other = sym->type;
        ps_advance(ps);
        return 1;
    }
    if (s->other != NULL || has_basic(s)) {
        ps_error(ps, t, "cannot combine '%s' with other type specifiers", t->text);
    }
    s->other = found;
    return 1;
}

static Type *reject_unsupported(Parser *ps, const Specs *s)
{
    if (s->count[SPEC_FLOAT] != 0 || s->count[SPEC_DOUBLE] != 0) {
        ps_error(ps, s->at[s->count[SPEC_FLOAT] != 0 ? SPEC_FLOAT : SPEC_DOUBLE],
                 "floating point is not supported");
        return ty_int;
    }
    if (s->count[SPEC_COMPLEX] != 0) {
        ps_error(ps, s->at[SPEC_COMPLEX], "complex types are not supported");
        return ty_int;
    }
    if (s->count[SPEC_LONG] > 1) {
        ps_error(ps, s->at[SPEC_LONG], "64-bit integers are not supported");
        return ty_int;
    }
    return NULL;
}

/* Maps the counted keywords to a type (C99 6.7.2p2). */
static Type *basic_type(Parser *ps, const Specs *s, const Token *start)
{
    const int *c = s->count;
    int sign = c[SPEC_SIGNED] + c[SPEC_UNSIGNED];
    int size = c[SPEC_CHAR] + c[SPEC_SHORT] + c[SPEC_LONG];
    Type *t = reject_unsupported(ps, s);

    if (t != NULL) {
        return t;
    }
    if (c[SPEC_VOID] + c[SPEC_BOOL] == 1 && sign + size + c[SPEC_INT] == 0) {
        return c[SPEC_VOID] ? ty_void : ty_bool;
    }
    if (c[SPEC_VOID] + c[SPEC_BOOL] != 0 || sign > 1 || size > 1 || c[SPEC_INT] > 1 ||
        (c[SPEC_CHAR] && c[SPEC_INT])) {
        ps_error(ps, start, "invalid combination of type specifiers");
        return ty_int;
    }
    if (sign + size + c[SPEC_INT] == 0) {
        ps_error(ps, start, "type specifier missing");
        return ty_int;
    }
    if (c[SPEC_CHAR]) {
        return c[SPEC_UNSIGNED] ? ty_uchar : ty_char;
    }
    if (c[SPEC_SHORT]) {
        return c[SPEC_UNSIGNED] ? ty_ushort : ty_short;
    }
    if (c[SPEC_LONG]) {
        return c[SPEC_UNSIGNED] ? ty_ulong : ty_long;
    }
    return c[SPEC_UNSIGNED] ? ty_uint : ty_int;
}

int parse_qualifier(Parser *ps, int *is_const, int *is_volatile)
{
    if (ps_accept_keyword(ps, "const")) {
        *is_const = 1;
    } else if (ps_accept_keyword(ps, "volatile")) {
        *is_volatile |= QUAL_VOLATILE;
    } else if (ps_accept_keyword(ps, "__shared")) {
        *is_volatile |= QUAL_SHARED;
    } else if (ps_accept_keyword(ps, "__device")) {
        *is_volatile |= QUAL_DEVICE;
    } else if (!ps_accept_keyword(ps, "restrict")) {
        return 0;
    }
    return 1;
}

/* Force and veto cannot both apply. Either overrides a hint. */
void parse_inline_policy(Parser *ps, InlinePolicy *old, InlinePolicy next, const Token *at)
{
    if (next == INLINE_NONE) {
        return;
    }
    if ((*old == INLINE_NEVER && next == INLINE_ALWAYS) ||
        (*old == INLINE_ALWAYS && next == INLINE_NEVER)) {
        ps_error(ps, at, "conflicting inline specifiers");
    } else if (next > *old) {
        *old = next;
    }
}

static int take_inline(Parser *ps, DeclSpec *ds, int allowed)
{
    const Token *at = ps->tok;
    InlinePolicy policy;

    if (ps_accept_keyword(ps, "inline")) {
        policy = INLINE_HINT;
    } else if (ps_accept_keyword(ps, "__always_inline")) {
        policy = INLINE_ALWAYS;
    } else if (ps_accept_keyword(ps, "__noinline")) {
        policy = INLINE_NEVER;
    } else {
        return 0;
    }
    if (!allowed) {
        ps_error(ps, at, "inline specifier applies only to functions");
    }
    parse_inline_policy(ps, &ds->inline_policy, policy, at);
    return 1;
}

/* Returns 0 when the current token starts no declaration specifier. In HolyC32 the type names
 * U0 ... Bool and class are specifiers too (take_other). */
int parse_declspec(Parser *ps, DeclSpec *ds, int allow_storage)
{
    Specs s;
    const Token *start = ps->tok;
    int i;

    memset(&s, 0, sizeof s);
    memset(ds, 0, sizeof *ds);
    ds->tok = start;
    for (;;) {
        if (ps->tok->kind != TK_IDENT) {
            break;
        }
        if (take_storage(ps, ds, allow_storage) ||
            parse_qualifier(ps, &s.is_const, &s.is_volatile)) {
            continue;
        }
        if (take_inline(ps, ds, allow_storage)) {
            continue;
        }
        if (ps_at_keyword(ps, "__interrupt")) {
            take_interrupt(ps, ds, allow_storage);
            continue;
        }
        i = spec_index(ps->tok);
        if (i >= 0) {
            if (s.other != NULL) {
                ps_error(ps, ps->tok, "cannot combine '%s' with other type specifiers",
                         ps->tok->text);
            }
            s.count[i]++;
            s.at[i] = ps->tok;
            ps_advance(ps);
            continue;
        }
        if (!take_other(ps, &s)) {
            break;
        }
    }
    if (ps->tok == start) {
        return 0;
    }
    ds->type = s.other != NULL ? s.other : basic_type(ps, &s, start);
    ds->type = type_qualify(ps->arena, ds->type, s.is_const, s.is_volatile);
    return 1;
}

Type *parse_type_name(Parser *ps)
{
    DeclSpec ds;

    if (!parse_declspec(ps, &ds, 0)) {
        ps_syntax_error(ps, "expected a type name", NULL);
        return ty_int;
    }
    return parse_declarator(ps, ds.type, NULL);
}

int ps_at_declaration(Parser *ps)
{
    static const char *const starts[] = {"typedef", "extern", "static", "auto", "register",
                                         "inline", "__always_inline", "__noinline",
                                         "__interrupt", "_Static_assert", NULL};
    int i;

    for (i = 0; starts[i] != NULL; i++) {
        if (ps_at_keyword(ps, starts[i])) {
            return 1;
        }
    }
    return holyc_at_declaration(ps) || ps_is_typename(ps, ps->tok);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
