/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lexer_internal.h"

#include <string.h>

/* Reading characters for the lexer: line splices (C99 5.1.1.2 phase 2) are skipped as the
 * position moves, and finished tokens are linked onto the list. */

static size_t after_splices(const char *src, size_t pos, int *lines)
{
    for (;;) {
        if (src[pos] == '\\' && src[pos + 1] == '\n') {
            pos += 2;
        } else if (src[pos] == '\\' && src[pos + 1] == '\r' && src[pos + 2] == '\n') {
            pos += 3;
        } else {
            return pos;
        }
        (*lines)++;
    }
}

void lx_skip_splices(Lexer *lx)
{
    int lines = 0;

    lx->pos = after_splices(lx->src, lx->pos, &lines);
    if (lines > 0) {
        lx->line += lines;
        lx->col = 1;
    }
}

char lx_peek(const Lexer *lx)
{
    return lx->src[lx->pos];
}

char lx_peek_at(const Lexer *lx, int n)
{
    size_t pos = lx->pos;
    int lines = 0;

    for (; n > 0; n--) {
        if (lx->src[pos] == '\0') {
            return '\0';
        }
        pos = after_splices(lx->src, pos + 1, &lines);
    }
    return lx->src[pos];
}

void lx_advance(Lexer *lx)
{
    char c = lx_peek(lx);

    if (c == '\0') {
        return;
    }
    if (c == '\n') {
        lx->line++;
        lx->col = 1;
    } else {
        lx->col++;
    }
    lx->pos++;
    lx_skip_splices(lx);
}

void lx_take(Lexer *lx)
{
    buf_putc(&lx->text, lx_peek(lx));
    lx_advance(lx);
}

static void update_include_state(Lexer *lx, const Token *t)
{
    if (t->kind == TK_PUNCT && (t->flags & TF_BOL) != 0 && strcmp(t->text, "#") == 0) {
        lx->include_state = 1;
    } else if (lx->include_state == 1 && t->kind == TK_IDENT && strcmp(t->text, "include") == 0) {
        lx->include_state = 2;
    } else {
        lx->include_state = 0;
    }
}

void lx_emit(Lexer *lx, TokenKind kind, int line, int col)
{
    Token *t = arena_alloc(lx->arena, sizeof *t);
    char *text = arena_alloc(lx->arena, lx->text.len + 1u);

    if (lx->text.len != 0) {
        memcpy(text, lx->text.data, lx->text.len);
    }
    t->kind = kind;
    t->text = text;
    t->len = (int)lx->text.len;
    t->file = lx->file;
    t->line = line;
    t->col = col;
    t->flags = lx->pending;
    lx->pending = 0;
    lx->text.len = 0;
    lx->tail->next = t;
    lx->tail = t;
    update_include_state(lx, t);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
