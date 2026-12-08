/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc.h"

#include "diag.h"
#include "preproc_internal.h"

#include <string.h>

/*
 * Translation phase 4 (C99 6.10): directives, conditional inclusion and macro replacement over
 * the token list of the main file, with included files spliced in where they are named. A
 * directive is a '#' that starts a line in a source file; tokens made by macro replacement
 * never start a directive (6.10.3.4p3).
 */

static Arena unit_arena; /* holds every TokenList until the compiler exits */

static int is_hash(const Token *t)
{
    return token_is(t, "#") && (t->flags & TF_BOL) != 0;
}

static int is_name(const Token *t, const char *name)
{
    return t->kind == TK_IDENT && (t->flags & TF_BOL) == 0 && strcmp(t->text, name) == 0;
}

/* Copies the rest of the directive line, ending it with TK_EOF, and sets *rest after it. */
static Token *copy_line(Pp *pp, Token *t, Token **rest)
{
    Token head;
    Token *tail = &head;
    const Token *last = t;

    for (; (t->flags & TF_BOL) == 0; t = t->next) {
        tail->next = pp_copy(pp, t);
        tail = tail->next;
        last = t;
    }
    tail->next = pp_eof(pp, last);
    *rest = t;
    return head.next;
}

static void no_extra(const Token *directive, const Token *line)
{
    if (line->kind != TK_EOF) {
        diag_error(line->file, line->line, line->col, "extra tokens after #%s", directive->text);
    }
}

/* Skips a group whose condition failed. Returns the '#' of the #elif, #else or #endif that
 * ends it, or the end of the file. */
static Token *skip_group(Token *t)
{
    int depth = 0;

    for (; t->kind != TK_EOF && t->kind != TK_FILE_END; t = t->next) {
        const Token *name = t->next;

        if (!is_hash(t)) {
            continue;
        }
        if (is_name(name, "if") || is_name(name, "ifdef") || is_name(name, "ifndef")) {
            depth++;
        } else if (is_name(name, "endif")) {
            if (depth == 0) {
                return t;
            }
            depth--;
        } else if (depth == 0 && (is_name(name, "elif") || is_name(name, "else"))) {
            return t;
        }
    }
    return t;
}

static Token *open_cond(Pp *pp, const Token *directive, int value, Token *rest)
{
    Cond *c = arena_alloc(pp->arena, sizeof *c);

    c->at = directive;
    c->taken = value;
    c->next = pp->cond;
    pp->cond = c;
    return value ? rest : skip_group(rest);
}

static int defined_name(Pp *pp, const Token *directive, const Token *line)
{
    if (line->kind != TK_IDENT) {
        diag_error(directive->file, directive->line, directive->col,
                   "#%s expects a macro name", directive->text);
        return 0;
    }
    no_extra(directive, line->next);
    return macro_find(pp, line->text) != NULL;
}

/* The open conditional of the current file, or NULL after reporting a stray directive. */
static Cond *current_cond(Pp *pp, const Token *directive)
{
    if (pp->cond == pp->include->outer) {
        diag_error(directive->file, directive->line, directive->col, "#%s without #if",
                   directive->text);
        return NULL;
    }
    if (pp->cond->in_else && strcmp(directive->text, "endif") != 0) {
        diag_error(directive->file, directive->line, directive->col, "#%s after #else",
                   directive->text);
        return NULL;
    }
    return pp->cond;
}

static Token *continue_cond(Pp *pp, const Token *directive, Token *line, Token *rest)
{
    Cond *c = current_cond(pp, directive);
    const char *name = directive->text;

    if (c == NULL) {
        return rest;
    }
    if (strcmp(name, "endif") == 0) {
        no_extra(directive, line);
        pp->cond = c->next;
        return rest;
    }
    if (strcmp(name, "else") == 0) {
        no_extra(directive, line);
        c->in_else = 1;
    } else if (c->taken || !pp_eval_if(pp, directive, line)) {
        return skip_group(rest);
    }
    if (c->taken) {
        return skip_group(rest);
    }
    c->taken = 1;
    return rest;
}

static void report_error(const Token *directive, const Token *line)
{
    Buffer text;

    buf_init(&text);
    buf_puts(&text, "#error");
    for (; line->kind != TK_EOF; line = line->next) {
        buf_putc(&text, ' ');
        buf_puts(&text, line->text);
    }
    diag_error(directive->file, directive->line, directive->col, "%s", text.data);
    buf_free(&text);
}

static Token *conditional(Pp *pp, const Token *name, Token *line, Token *rest)
{
    const char *n = name->text;

    if (strcmp(n, "if") == 0) {
        return open_cond(pp, name, pp_eval_if(pp, name, line), rest);
    }
    if (strcmp(n, "ifdef") == 0) {
        return open_cond(pp, name, defined_name(pp, name, line), rest);
    }
    if (strcmp(n, "ifndef") == 0) {
        return open_cond(pp, name, !defined_name(pp, name, line), rest);
    }
    return continue_cond(pp, name, line, rest);
}

/* Carries out the directive starting at hash. Returns the token to continue from. */
static Token *directive(Pp *pp, Token *hash)
{
    Token *name = hash->next;
    Token *rest;
    Token *line;
    const char *n = name->text;

    if ((name->flags & TF_BOL) != 0) {
        return name;
    }
    line = copy_line(pp, name->next, &rest);
    if (name->kind != TK_IDENT) {
        diag_error(name->file, name->line, name->col, "invalid preprocessing directive");
    } else if (strcmp(n, "if") == 0 || strcmp(n, "ifdef") == 0 || strcmp(n, "ifndef") == 0 ||
               strcmp(n, "elif") == 0 || strcmp(n, "else") == 0 || strcmp(n, "endif") == 0) {
        return conditional(pp, name, line, rest);
    } else if (strcmp(n, "include") == 0) {
        return pp_include(pp, name, line, rest);
    } else if (strcmp(n, "define") == 0) {
        macro_define(pp, name, line);
    } else if (strcmp(n, "undef") == 0) {
        macro_undef(pp, name, line);
    } else if (strcmp(n, "line") == 0) {
        pp_apply_line(pp, name, line, rest);
    } else if (strcmp(n, "error") == 0) {
        report_error(name, line);
    } else if (strcmp(n, "pragma") != 0) {
        diag_error(name->file, name->line, name->col, "invalid preprocessing directive #%s", n);
    }
    return rest;
}

static Token *run(Pp *pp, Token *tok)
{
    Token head;
    Token *tail = &head;

    while (tok->kind != TK_EOF) {
        if (tok->kind == TK_FILE_END) {
            pp_leave_file(pp);
            tok = tok->next;
        } else if (is_hash(tok)) {
            tok = directive(pp, tok);
        } else if (!macro_expand(pp, &tok)) {
            tail->next = tok;
            tail = tok;
            tok = tok->next;
        }
    }
    tail->next = tok;
    return head.next;
}

static Dialect resolve_dialect(const char *path, Dialect d)
{
    size_t len = strlen(path);

    if (d != DIALECT_BY_EXTENSION) {
        return d;
    }
    return len >= 3u && strcmp(path + len - 3u, ".HC") == 0 ? DIALECT_HOLYC : DIALECT_C;
}

TokenList *preprocess(const char *path, Dialect d, const char **include_dirs,
                      int isa, int keep_frames)
{
    Pp *pp = arena_alloc(&unit_arena, sizeof *pp);
    Token *end = arena_alloc(&unit_arena, sizeof *end);
    Token *tokens;

    pp->arena = &unit_arena;
    pp->dialect = resolve_dialect(path, d);
    pp->include_dirs = include_dirs;
    macro_init(pp, isa, keep_frames);
    end->kind = TK_EOF;
    end->text = "";
    end->file = path;
    end->flags = TF_BOL;
    tokens = run(pp, pp_enter_file(pp, path, end));
    return pp_finish(pp, tokens, path);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
