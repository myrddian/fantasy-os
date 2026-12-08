/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include "diag.h"
#include "sys.h"

#include <stdlib.h>
#include <string.h>

/*
 * Source files: #include (C99 6.10.2) and #line (6.10.4). "name" is looked up beside the
 * including file, then like <name>, which searches each include directory in order (the -I
 * directories, then the runtime's include directory). A file may be included while it is still
 * open, as guarded mutual includes are; MAX_INCLUDE_DEPTH open files stop runaway recursion.
 */

static char *arena_string(Pp *pp, const char *s, size_t len)
{
    char *copy = arena_alloc(pp->arena, len + 1u);

    memcpy(copy, s, len);
    return copy;
}

static char *join_path(Pp *pp, const char *dir, size_t dir_len, const char *name)
{
    Buffer b;
    char *path;

    buf_init(&b);
    if (dir_len != 0) {
        buf_put(&b, dir, dir_len);
        buf_putc(&b, '/');
    }
    buf_puts(&b, name);
    path = arena_string(pp, b.data, b.len);
    buf_free(&b);
    return path;
}

/* Lexes text as the file path, links rest after its tokens and opens an include frame. */
static Token *enter_text(Pp *pp, const char *path, char *text, Token *rest)
{
    Include *inc = arena_alloc(pp->arena, sizeof *inc);
    Token *tokens = lex_text(pp->arena, path, text, pp->dialect);
    Token *end = tokens;

    free(text);
    while (end->kind != TK_EOF) {
        end = end->next;
    }
    end->kind = TK_FILE_END;
    end->next = rest;
    inc->path = path;
    inc->outer = pp->cond;
    inc->parent = pp->include;
    pp->include = inc;
    pp->include_depth++;
    return tokens;
}

static int check_depth(const Pp *pp, const Token *from)
{
    if (pp->include_depth >= MAX_INCLUDE_DEPTH) {
        diag_error(from->file, from->line, from->col, "#include nested too deeply");
        return 0;
    }
    return 1;
}

Token *pp_enter_file(Pp *pp, const char *path, Token *rest)
{
    size_t size = 0;
    char *text = sys_read_file(path, &size);

    if (text == NULL) {
        diag_error(path, 0, 0, "cannot read file");
        return rest;
    }
    return enter_text(pp, arena_string(pp, path, strlen(path)), text, rest);
}

void pp_leave_file(Pp *pp)
{
    Include *inc = pp->include;

    while (pp->cond != inc->outer) {
        const Token *at = pp->cond->at;

        diag_error(at->file, at->line, at->col, "unterminated #%s", at->text);
        pp->cond = pp->cond->next;
    }
    pp->include = inc->parent;
    pp->include_depth--;
}

/* Finds name, returning its path and contents, or NULL. */
static const char *find_file(Pp *pp, const char *name, int angled, char **text)
{
    size_t size = 0;
    const char *const *dir;
    const char *path;

    if (name[0] == '/') {
        *text = sys_read_file(name, &size);
        return *text != NULL ? name : NULL;
    }
    if (!angled) {
        const char *current = pp->include->path;
        size_t dir_len = strlen(current);

        while (dir_len > 0 && current[dir_len - 1u] != '/') {
            dir_len--;
        }
        path = join_path(pp, current, dir_len <= 1u ? dir_len : dir_len - 1u, name);
        *text = sys_read_file(path, &size);
        if (*text != NULL) {
            return path;
        }
    }
    for (dir = pp->include_dirs; dir != NULL && *dir != NULL; dir++) {
        path = join_path(pp, *dir, strlen(*dir), name);
        *text = sys_read_file(path, &size);
        if (*text != NULL) {
            return path;
        }
    }
    return NULL;
}

/* Spells a macro-produced <name> from the tokens between '<' and '>'. */
static const char *angled_name(Pp *pp, const Token *t, const Token **end)
{
    Buffer b;
    const char *name;

    buf_init(&b);
    for (t = t->next; t->kind != TK_EOF && !token_is(t, ">"); t = t->next) {
        if (b.len != 0 && (t->flags & TF_SPACE) != 0) {
            buf_putc(&b, ' ');
        }
        buf_puts(&b, t->text);
    }
    *end = t;
    if (t->kind == TK_EOF) {
        buf_free(&b);
        return NULL;
    }
    name = arena_string(pp, b.len == 0 ? "" : b.data, b.len);
    buf_free(&b);
    return name;
}

/* Reads the file name of an #include line, after macro replacement if needed. */
static const char *include_name(Pp *pp, Token **line, int *angled)
{
    const Token *t = *line;
    const Token *end = t;

    if (t->kind != TK_HEADER && t->kind != TK_STRING) {
        *line = macro_expand_all(pp, *line);
        t = *line;
    }
    *angled = t->kind != TK_STRING;
    if ((t->flags & TF_WIDE) != 0) {
        return NULL;
    }
    if (t->kind == TK_HEADER || t->kind == TK_STRING) {
        if (t->next->kind != TK_EOF) {
            diag_error(t->next->file, t->next->line, t->next->col, "extra tokens after #include");
        }
        return arena_string(pp, t->text + 1, (size_t)t->len - 2u);
    }
    if (token_is(t, "<")) {
        return angled_name(pp, t, &end);
    }
    return NULL;
}

Token *pp_include(Pp *pp, const Token *directive, Token *line, Token *rest)
{
    int angled = 0;
    const char *name = include_name(pp, &line, &angled);
    const Token *at = line->kind == TK_EOF ? directive : line;
    const char *path;
    char *text = NULL;

    if (name == NULL) {
        diag_error(at->file, at->line, at->col, "#include expects \"FILENAME\" or <FILENAME>");
        return rest;
    }
    path = find_file(pp, name, angled, &text);
    if (path == NULL) {
        diag_error(at->file, at->line, at->col, "'%s' not found", name);
        return rest;
    }
    if (!check_depth(pp, at)) {
        free(text);
        return rest;
    }
    return enter_text(pp, path, text, rest);
}

/* #line N ["file"]: the next source line becomes line N, of the named file if one is given. */
void pp_apply_line(Pp *pp, const Token *directive, Token *line, Token *rest)
{
    const char *file = NULL;
    uint32_t value = 0;
    unsigned flags = 0;
    const char *p;
    int delta;

    line = macro_expand_all(pp, line);
    for (p = line->text; line->kind == TK_NUMBER && *p >= '0' && *p <= '9'; p++) {
    }
    if (line->kind != TK_NUMBER || *p != '\0' || !literal_int(line, &value, &flags) ||
        value == 0u || value > 2147483647u) {
        diag_error(directive->file, directive->line, directive->col,
                   "#line expects a line number from 1 to 2147483647");
        return;
    }
    if (line->next->kind == TK_STRING && (line->next->flags & TF_WIDE) == 0) {
        file = arena_string(pp, line->next->text + 1, (size_t)line->next->len - 2u);
    } else if (line->next->kind != TK_EOF) {
        diag_error(line->next->file, line->next->line, line->next->col,
                   "invalid filename after #line");
        return;
    }
    delta = (int)value - directive->line - 1;
    for (; rest->kind != TK_FILE_END && rest->kind != TK_EOF; rest = rest->next) {
        rest->line += delta;
        rest->file = file != NULL ? file : rest->file;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
