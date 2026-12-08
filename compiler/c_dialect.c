/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/*
 * Dialect separation: a C file never accepts HolyC32 syntax (spec/lang/holyc32-v1.md#c-mode).
 * The HolyC32 words (U32, class, asm, ...) stay ordinary identifiers in C, so a construct is
 * recognized by its shape (a type name followed by a declarator, `asm {`, ...) and only while
 * the word has no declaration in scope. Each construct gets one message that names HolyC32 and
 * says what to do. Nothing here runs in a HolyC32 file.
 */

typedef struct TypeName {
    const char *name;
    const char *c_type;
} TypeName;

static const TypeName type_names[] = {
    {"U0", "void"},        {"U8", "unsigned char"},  {"I8", "char"}, {"U16", "unsigned short"},
    {"I16", "short"},      {"U32", "unsigned int"},  {"I32", "int"}, {"Bool", "_Bool"},
    {NULL, NULL}};

static const char *const intrinsics[] = {"Fix", "Unfix", "Tag", "Cons", "Car", "Cdr",
                                         "SetInterruptHandler", NULL};

static const TypeName *find_type_name(const char *text)
{
    int i;

    for (i = 0; type_names[i].name != NULL; i++) {
        if (strcmp(type_names[i].name, text) == 0) {
            return &type_names[i];
        }
    }
    return NULL;
}

static int is_intrinsic(const char *text)
{
    int i;

    for (i = 0; intrinsics[i] != NULL; i++) {
        if (strcmp(intrinsics[i], text) == 0) {
            return 1;
        }
    }
    return 0;
}

static int next_is_ident(const Token *t)
{
    return t->next->kind == TK_IDENT;
}

/* Reports a leak at tok and stays quiet until the statement or declaration ends. */
static int leak(Parser *ps, const Token *tok, const char *msg)
{
    ps_error(ps, tok, "%s", msg);
    if (ps->tok == tok) {
        ps_advance(ps); /* ps_sync skips only when the error is not right after ';' or '}' */
    }
    ps->panic = 1;
    return 1;
}

/* Appends text to buf (capacity size) at *len, truncating when it does not fit. */
static void append(char *buf, size_t size, size_t *len, const char *text)
{
    size_t n = strlen(text);

    if (n > size - 1 - *len) {
        n = size - 1 - *len;
    }
    memcpy(buf + *len, text, n);
    *len += n;
    buf[*len] = '\0';
}

/* The message for a use of a HolyC32 type name or intrinsic where C finds an undeclared
 * identifier, written into buf; NULL for any other name. */
static const char *name_message(const Token *tok, char *buf, size_t size)
{
    const TypeName *type = find_type_name(tok->text);
    size_t len = 0;

    buf[0] = '\0';
    append(buf, size, &len, "'");
    append(buf, size, &len, tok->text);
    if (type != NULL) {
        append(buf, size, &len, "' is a HolyC32 type; use '");
        append(buf, size, &len, type->c_type);
        append(buf, size, &len, "' or compile with -HC");
    } else if (strcmp(tok->text, "SetInterruptHandler") == 0) {
        append(buf, size, &len, "' is a HolyC32 intrinsic; use __builtin_setivec in C, or "
                                "compile with -HC");
    } else if (is_intrinsic(tok->text)) {
        append(buf, size, &len, "' is a HolyC32 intrinsic; there is no C equivalent, "
                                "compile with -HC");
    } else {
        return NULL;
    }
    return buf;
}

/* An undeclared identifier that is a HolyC32 type or intrinsic: reports it with the HolyC32
 * message and returns 1. */
int c_leak_identifier(Parser *ps, const Token *tok)
{
    char buf[128];
    const char *msg;

    if (holyc(ps) || (msg = name_message(tok, buf, sizeof buf)) == NULL) {
        return 0;
    }
    ps_error(ps, tok, "%s", msg);
    if (find_type_name(tok->text) != NULL) {
        ps->panic = 1; /* the declaration or cast around it would only cascade */
    }
    return 1;
}

/* At the start of a parameter declaration of a C file. Besides the declaration forms of
 * c_leak_statement, a HolyC32 type alone names an unnamed parameter: f(U32) or f(int x, U32). */
int c_leak_param(Parser *ps)
{
    const Token *t = ps->tok;
    char buf[128];

    if (!holyc(ps) && t->kind == TK_IDENT && !ps_is_keyword(t) &&
        scope_find(ps, t->text) == NULL && find_type_name(t->text) != NULL &&
        (token_is(t->next, ",") || token_is(t->next, ")") || token_is(t->next, "["))) {
        return leak(ps, t, name_message(t, buf, sizeof buf));
    }
    return c_leak_statement(ps, 0);
}

/* After a file-scope identifier that starts a statement rather than a declaration: a call,
 * an assignment or an increment. */
static int starts_statement(const Token *id)
{
    static const char *const ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=",
                                      ">>=", "++", "--", NULL};
    const Token *t = id->next;
    int i;
    int depth = 0;

    if (token_is(t, "(")) {
        for (; t->kind != TK_EOF; t = t->next) {
            depth += token_is(t, "(") - token_is(t, ")");
            if (depth == 0) {
                return token_is(t->next, ";");
            }
        }
        return 0;
    }
    for (i = 0; ops[i] != NULL; i++) {
        if (token_is(t, ops[i])) {
            return 1;
        }
    }
    return 0;
}

static int is_statement_keyword(const Token *t)
{
    static const char *const words[] = {"if", "for", "while", "do", "switch", "return", "goto",
                                        "break", "continue", NULL};
    int i;

    for (i = 0; words[i] != NULL; i++) {
        if (strcmp(t->text, words[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int leak_top_level(Parser *ps, const Token *t)
{
    if (t->kind == TK_STRING) {
        return leak(ps, t, "top-level statements are HolyC32 (a bare string prints there); "
                           "put the code in a function or compile with -HC");
    }
    if (t->kind == TK_IDENT && (is_statement_keyword(t) ||
                                (!ps_is_keyword(t) && scope_find(ps, t->text) == NULL
                                     ? starts_statement(t) : 0))) {
        return leak(ps, t, "top-level statements are HolyC32; put the code in a function or "
                           "compile with -HC");
    }
    return 0;
}

/* At the start of a statement or declaration of a C file. Returns 1 after reporting a
 * HolyC32 construct. */
int c_leak_statement(Parser *ps, int file_scope)
{
    const Token *t = ps->tok;
    const TypeName *type;
    char buf[128];

    if (holyc(ps)) {
        return 0;
    }
    if (file_scope && leak_top_level(ps, t)) {
        return 1;
    }
    if (t->kind != TK_IDENT || ps_is_keyword(t) || scope_find(ps, t->text) != NULL) {
        return 0;
    }
    type = find_type_name(t->text);
    if (type != NULL && (next_is_ident(t) || token_is(t->next, "*") || token_is(t->next, "("))) {
        return leak(ps, t, name_message(t, buf, sizeof buf));
    }
    if (strcmp(t->text, "class") == 0 && (next_is_ident(t) || token_is(t->next, "{"))) {
        return leak(ps, t, "'class' is HolyC32; use struct or compile with -HC");
    }
    if (strcmp(t->text, "device") == 0 && next_is_ident(t)) {
        return leak(ps, t, "'device' declarations are HolyC32; use a volatile pointer to the "
                           "address, or compile with -HC");
    }
    if (strcmp(t->text, "interrupt") == 0 && next_is_ident(t)) {
        return leak(ps, t, "'interrupt' handlers are HolyC32; use __interrupt in C, or compile "
                           "the handler as HolyC32 (-HC or a .HC file)");
    }
    if (strcmp(t->text, "asm") == 0 && token_is(t->next, "{")) {
        return leak(ps, t, "'asm' blocks are HolyC32; compile with -HC, or write the "
                           "operation in C");
    }
    return 0;
}

/* The '=' of a parameter's default argument in a C file. */
int c_leak_default_arg(Parser *ps)
{
    if (holyc(ps) || !ps_at(ps, "=")) {
        return 0;
    }
    return leak(ps, ps->tok, "default arguments are HolyC32; pass every argument in C, or "
                             "compile with -HC");
}

/* The '...' after a case value in a C file. */
int c_leak_case_range(Parser *ps)
{
    if (holyc(ps) || !ps_at(ps, "...")) {
        return 0;
    }
    return leak(ps, ps->tok, "case ranges are HolyC32; write one case per value, or compile "
                             "with -HC");
}

/* A ',' or ')' where a call's argument should start, in a C file. */
int c_leak_empty_argument(Parser *ps, int count)
{
    if (holyc(ps) || !(ps_at(ps, ",") || (count > 0 && ps_at(ps, ")")))) {
        return 0;
    }
    return leak(ps, ps->tok, "empty argument positions are HolyC32; pass every argument in C, "
                             "or compile with -HC");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
