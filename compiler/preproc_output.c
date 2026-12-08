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
 * Translation phases 5 to 7 as far as tokens go: constants get their values, adjacent string
 * literals are joined (C99 6.4.5p4), and pp-tokens that are not tokens are rejected. The -E
 * text is written from the result, so it shows joined strings.
 */

static char *arena_bytes(Pp *pp, const Buffer *b)
{
    char *copy = arena_alloc(pp->arena, b->len + 1u);

    if (b->len != 0) {
        memcpy(copy, b->data, b->len);
    }
    return copy;
}

/* Decodes the string at t and the strings right after it into out. Returns the next token. */
static Token *join_strings(Pp *pp, Token *t, Token *out)
{
    Buffer bytes;
    Buffer spelling;
    int joined = 0;

    buf_init(&bytes);
    literal_string(t, &bytes);
    for (t = t->next; t->kind == TK_STRING; t = t->next) {
        literal_string(t, &bytes);
        joined = 1;
    }
    out->str = arena_bytes(pp, &bytes);
    out->str_len = (int)bytes.len;
    if (joined) {
        buf_init(&spelling);
        literal_quote(&spelling, bytes.len == 0 ? "" : bytes.data, (int)bytes.len);
        out->text = arena_bytes(pp, &spelling);
        out->len = (int)spelling.len;
        buf_free(&spelling);
    }
    buf_free(&bytes);
    return t;
}

/* Fills out from t and returns the token after the ones it used. */
static Token *convert(Pp *pp, Token *t, Token *out)
{
    unsigned flags = 0;

    *out = *t;
    out->hide = NULL;
    switch (t->kind) {
    case TK_NUMBER:
        if (literal_int(t, &out->value, &flags)) {
            out->flags |= flags;
        }
        break;
    case TK_CHAR: literal_char(t, &out->value); break;
    case TK_STRING: return join_strings(pp, t, out);
    case TK_IDENT:
    case TK_PUNCT: break;
    default:
        if (t->text[0] == '@') {
            diag_error(t->file, t->line, t->col,
                       "'@' is HolyC32 (device declarations); C has no fixed-address "
                       "declarations, use a volatile pointer or compile with -HC");
        } else {
            diag_error(t->file, t->line, t->col, "stray '%s' in program", t->text);
        }
        break;
    }
    return t->next;
}

TokenList *pp_finish(Pp *pp, Token *list, const char *path)
{
    TokenList *result = arena_alloc(pp->arena, sizeof *result);
    const Token *scan;
    Token *t;
    int capacity = 1;
    int i;

    for (scan = list; scan->kind != TK_EOF; scan = scan->next) {
        capacity++;
    }
    result->tokens = arena_alloc(pp->arena, sizeof *result->tokens * (size_t)capacity);
    result->path = path;
    result->dialect = pp->dialect;
    for (t = list; t->kind != TK_EOF;) {
        t = convert(pp, t, &result->tokens[result->count]);
        result->count++;
    }
    result->tokens[result->count] = *t;
    for (i = 0; i < result->count; i++) {
        result->tokens[i].next = &result->tokens[i + 1];
    }
    result->tokens[result->count].next = NULL;
    return result;
}

void preproc_print(const TokenList *list, Buffer *out)
{
    int i;

    for (i = 0; i < list->count; i++) {
        const Token *t = &list->tokens[i];

        if (i > 0) {
            const Token *prev = &list->tokens[i - 1];
            int same_line = prev->line == t->line && strcmp(prev->file, t->file) == 0 &&
                            (t->flags & TF_BOL) == 0;

            buf_putc(out, same_line ? ' ' : '\n');
        }
        buf_puts(out, t->text);
    }
    if (list->count > 0) {
        buf_putc(out, '\n');
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
