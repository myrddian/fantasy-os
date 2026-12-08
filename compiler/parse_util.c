/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include "diag.h"

#include <string.h>

/* Token access, keywords and error recovery for the parser. */

static const char *const keywords[] = {
    "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else",
    "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long", "register",
    "restrict", "return", "short", "signed", "sizeof", "static", "struct", "switch", "typedef",
    "union", "unsigned", "void", "volatile", "while", "_Bool", "_Complex", "_Imaginary",
    "_Static_assert", "__builtin_va_list", "__builtin_va_start", "__builtin_va_arg",
    "__builtin_va_end", "__builtin_va_copy", "__shared", "__device", "__always_inline", "__noinline", NULL};

int ps_is_keyword(const Token *t)
{
    int i;

    if (t->kind != TK_IDENT) {
        return 0;
    }
    for (i = 0; keywords[i] != NULL; i++) {
        if (strcmp(t->text, keywords[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

int ps_at(Parser *ps, const char *punct)
{
    return token_is(ps->tok, punct);
}

int ps_at_keyword(Parser *ps, const char *kw)
{
    return ps->tok->kind == TK_IDENT && strcmp(ps->tok->text, kw) == 0;
}

void ps_advance(Parser *ps)
{
    if (ps->tok->kind != TK_EOF) {
        ps->last = ps->tok;
        ps->tok = ps->tok->next;
    }
}

int ps_accept(Parser *ps, const char *punct)
{
    if (!ps_at(ps, punct)) {
        return 0;
    }
    ps_advance(ps);
    return 1;
}

int ps_accept_keyword(Parser *ps, const char *kw)
{
    if (!ps_at_keyword(ps, kw)) {
        return 0;
    }
    ps_advance(ps);
    return 1;
}

/* A message about the end of the file is placed at the last real token, so it still has a
 * file:line:col. */
void ps_error(Parser *ps, const Token *at, const char *fmt, ...)
{
    va_list args;

    if (ps->panic) {
        return;
    }
    if (at->kind == TK_EOF && ps->last != NULL) {
        at = ps->last;
    }
    va_start(args, fmt);
    diag_verror(at->file, at->line, at->col, fmt, args);
    va_end(args);
}

/* Reports a syntax error at the current token and stays quiet until ps_sync. */
void ps_syntax_error(Parser *ps, const char *fmt, const char *arg)
{
    ps_error(ps, ps->tok, fmt, arg);
    ps->panic = 1;
}

/* A closing token that is missing at the end of a line is reported just after the line's last
 * token, where it belongs, rather than at the next line's first token. */
static int missing_at_line_end(Parser *ps, const char *punct)
{
    const Token *last = ps->last;

    if (ps->panic || last == NULL || ps->tok->kind == TK_EOF || ps->tok->line <= last->line ||
        ps->tok->file != last->file || (strcmp(punct, ";") != 0 && strcmp(punct, ")") != 0 &&
                                        strcmp(punct, "]") != 0)) {
        return 0;
    }
    diag_error(last->file, last->line, last->col + last->len, "expected '%s'", punct);
    ps->panic = 1;
    return 1;
}

void ps_expect(Parser *ps, const char *punct)
{
    if (!ps_accept(ps, punct) && !missing_at_line_end(ps, punct)) {
        ps_syntax_error(ps, "expected '%s'", punct);
    }
}

const Token *ps_expect_ident(Parser *ps)
{
    const Token *t = ps->tok;

    if (t->kind != TK_IDENT || ps_is_keyword(t)) {
        ps_syntax_error(ps, "expected identifier", NULL);
        return NULL;
    }
    ps_advance(ps);
    return t;
}

/* After a syntax error, skips to the end of the statement or declaration: past the next ';'
 * or up to the '}' that closes the current block. Nothing is skipped when the error was
 * found right after such a token. */
void ps_sync(Parser *ps)
{
    int depth = 0;

    if (!ps->panic || ps->tok->kind == TK_EOF) {
        /* At the end of the file there is nothing to resynchronize on: stay quiet. */
        return;
    }
    ps->panic = 0;
    if (ps->last != NULL && (token_is(ps->last, ";") || token_is(ps->last, "}"))) {
        return;
    }
    while (ps->tok->kind != TK_EOF) {
        if (ps_at(ps, "{")) {
            depth++;
        } else if (ps_at(ps, "}")) {
            if (depth == 0) {
                return;
            }
            depth--;
            if (depth == 0) {
                ps_advance(ps);
                return;
            }
        } else if (ps_at(ps, ";") && depth == 0) {
            ps_advance(ps);
            return;
        }
        ps_advance(ps);
    }
}

/* Skips from an opening brace past the one that closes it. */
void ps_skip_braces(Parser *ps)
{
    int depth = 0;

    do {
        depth += ps_at(ps, "{") - ps_at(ps, "}");
        ps_advance(ps);
    } while (depth > 0 && ps->tok->kind != TK_EOF);
}

/* Skips from an opening parenthesis past the one that closes it. */
void ps_skip_balanced(Parser *ps)
{
    int depth = 0;

    do {
        if (ps_at(ps, "(")) {
            depth++;
        } else if (ps_at(ps, ")")) {
            depth--;
        }
        ps_advance(ps);
    } while (depth > 0 && ps->tok->kind != TK_EOF);
}

int ps_nest(Parser *ps, NestKind kind)
{
    static const char *const names[NEST_KINDS] = {"expression", "statement", "declarator",
                                                  "initializer", "struct or union"};

    if (ps->nesting[kind] >= MAX_NESTING) {
        if (!ps->nest_reported[kind]) {
            ps_syntax_error(ps, "%s nested too deeply", names[kind]);
        }
        ps->nest_reported[kind] = 1; /* once until this outermost construct ends */
        return 0;
    }
    ps->nesting[kind]++;
    return 1;
}

void ps_unnest(Parser *ps, NestKind kind)
{
    ps->nesting[kind]--;
    if (ps->nesting[kind] == 0) {
        ps->nest_reported[kind] = 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
