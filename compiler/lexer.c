/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lexer_internal.h"

#include "diag.h"

#include <string.h>

/*
 * Translation phases 1 to 3 (C99 5.1.1.2): line splices are removed as characters are read, and
 * the text is split into preprocessing tokens, with comments becoming whitespace. Trigraphs are
 * not replaced. HolyC32 differs in two places: '@' is a punctuator, and a pp-number stops before
 * "..", so "1...5" is three tokens.
 */


/* Two-character and longer punctuators, longest first. Digraphs follow with their meaning. */
static const char *const long_puncts[] = {
    "%:%:", "...", "<<=", ">>=", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=",
    "&&",   "||",  "*=",  "/=",  "%=", "+=", "-=", "&=", "^=", "|=", "##", "<:", ":>",
    "<%",   "%>",  "%:",
};
static const char *const digraphs[][2] = {
    {"%:%:", "##"}, {"<:", "["}, {":>", "]"}, {"<%", "{"}, {"%>", "}"}, {"%:", "#"},
};
static const char single_puncts[] = "[](){}.&*+-~!/%<>^|?:;=,#";

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static int is_ident_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int is_ident_char(char c)
{
    return is_ident_start(c) || is_digit(c);
}

/* Drops a malformed token after its error, leaving whitespace in its place. */
static void discard(Lexer *lx)
{
    lx->text.len = 0;
    lx->pending = (lx->pending & ~TF_WIDE) | TF_SPACE;
}

static void skip_block_comment(Lexer *lx)
{
    int line = lx->line;
    int col = lx->col;

    lx_advance(lx);
    lx_advance(lx);
    while (lx_peek(lx) != '\0' && !(lx_peek(lx) == '*' && lx_peek_at(lx, 1) == '/')) {
        lx_advance(lx);
    }
    if (lx_peek(lx) == '\0') {
        diag_error(lx->file, line, col, "unterminated comment");
        return;
    }
    lx_advance(lx);
    lx_advance(lx);
}

/* Skips whitespace and comments, recording them in lx->pending. */
static void skip_blank(Lexer *lx)
{
    for (;;) {
        char c = lx_peek(lx);

        if (c == '\n') {
            lx->pending |= TF_BOL | TF_SPACE;
            lx->include_state = 0;
            lx_advance(lx);
        } else if (c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r') {
            lx->pending |= TF_SPACE;
            lx_advance(lx);
        } else if (c == '/' && lx_peek_at(lx, 1) == '*') {
            lx->pending |= TF_SPACE;
            skip_block_comment(lx);
        } else if (c == '/' && lx_peek_at(lx, 1) == '/') {
            lx->pending |= TF_SPACE;
            while (lx_peek(lx) != '\n' && lx_peek(lx) != '\0') {
                lx_advance(lx);
            }
        } else {
            return;
        }
    }
}

static void lex_prefixed_literal(Lexer *lx, int line, int col);

/* An L right before a quote starts a wide literal instead of being an identifier. */
static void lex_ident(Lexer *lx, int line, int col)
{
    int quote_next;

    while (is_ident_char(lx_peek(lx))) {
        lx_take(lx);
    }
    quote_next = lx_peek(lx) == '\'' || lx_peek(lx) == '"';
    if (lx->text.len == 1u && lx->text.data[0] == 'L' && quote_next) {
        lx->pending |= TF_WIDE;
        lex_prefixed_literal(lx, line, col);
        return;
    }
    lx_emit(lx, TK_IDENT, line, col);
}

static void lex_number(Lexer *lx, int line, int col)
{
    lx_take(lx);
    for (;;) {
        char c = lx_peek(lx);
        char next = lx_peek_at(lx, 1);

        if ((c == 'e' || c == 'E' || c == 'p' || c == 'P') && (next == '+' || next == '-')) {
            lx_take(lx);
            lx_take(lx);
        } else if (c == '.' && lx->dialect == DIALECT_HOLYC && next == '.') {
            break;
        } else if (c == '.' || is_ident_char(c)) {
            lx_take(lx);
        } else {
            break;
        }
    }
    lx_emit(lx, TK_NUMBER, line, col);
}

/* Reads a literal closed by `close` on the same line. Backslash escapes the next character. */
static int lex_closed(Lexer *lx, char close)
{
    lx_take(lx);
    for (;;) {
        char c = lx_peek(lx);

        if (c == close) {
            lx_take(lx);
            return 1;
        }
        if (c == '\n' || c == '\0') {
            return 0;
        }
        if (c == '\\' && close != '>') {
            lx_take(lx);
            c = lx_peek(lx);
            if (c == '\n' || c == '\0') {
                return 0;
            }
        }
        lx_take(lx);
    }
}

static void lex_literal(Lexer *lx, TokenKind kind, char close, const char *what, int line,
                        int col)
{
    if (lex_closed(lx, close)) {
        lx_emit(lx, kind, line, col);
        return;
    }
    diag_error(lx->file, line, col, what);
    discard(lx);
}

/* Reads the literal after an L prefix already in lx->text. */
static void lex_prefixed_literal(Lexer *lx, int line, int col)
{
    if (lx_peek(lx) == '"') {
        lex_literal(lx, TK_STRING, '"', "unterminated string literal", line, col);
    } else {
        lex_literal(lx, TK_CHAR, '\'', "unterminated character constant", line, col);
    }
}

static const char *digraph_meaning(const char *spelling)
{
    size_t i;

    for (i = 0; i < COUNT(digraphs); i++) {
        if (strcmp(digraphs[i][0], spelling) == 0) {
            return digraphs[i][1];
        }
    }
    return spelling;
}

static int matches(const Lexer *lx, const char *s)
{
    int i;

    for (i = 0; s[i] != '\0'; i++) {
        if (lx_peek_at(lx, i) != s[i]) {
            return 0;
        }
    }
    return 1;
}

static void lex_punct(Lexer *lx, int line, int col)
{
    char c = lx_peek(lx);
    size_t i;

    for (i = 0; i < COUNT(long_puncts); i++) {
        const char *p = long_puncts[i];

        if (matches(lx, p)) {
            size_t n;

            for (n = strlen(p); n > 0; n--) {
                lx_advance(lx);
            }
            buf_puts(&lx->text, digraph_meaning(p));
            lx_emit(lx, TK_PUNCT, line, col);
            return;
        }
    }
    lx_take(lx);
    if (strchr(single_puncts, c) != NULL || (c == '@' && lx->dialect == DIALECT_HOLYC)) {
        lx_emit(lx, TK_PUNCT, line, col);
    } else {
        lx_emit(lx, TK_OTHER, line, col);
    }
}

static void lex_one(Lexer *lx)
{
    char c = lx_peek(lx);
    int line = lx->line;
    int col = lx->col;

    if (is_ident_start(c)) {
        lex_ident(lx, line, col);
    } else if (is_digit(c) || (c == '.' && is_digit(lx_peek_at(lx, 1)))) {
        lex_number(lx, line, col);
    } else if (c == '"') {
        lex_literal(lx, TK_STRING, '"', "unterminated string literal", line, col);
    } else if (c == '\'') {
        lex_literal(lx, TK_CHAR, '\'', "unterminated character constant", line, col);
    } else if (c == '<' && lx->include_state == 2) {
        lex_literal(lx, TK_HEADER, '>', "missing terminating '>' in #include", line, col);
    } else {
        lex_punct(lx, line, col);
    }
}

Token *lex_text(Arena *a, const char *file, const char *text, Dialect d)
{
    Lexer lx;
    Token head;

    memset(&lx, 0, sizeof lx);
    head.next = NULL;
    lx.arena = a;
    lx.src = text;
    lx.line = 1;
    lx.col = 1;
    lx.file = file;
    lx.dialect = d;
    lx.pending = TF_BOL;
    lx.tail = &head;
    buf_init(&lx.text);
    lx_skip_splices(&lx);
    for (;;) {
        skip_blank(&lx);
        if (lx_peek(&lx) == '\0') {
            break;
        }
        lex_one(&lx);
    }
    lx.pending |= TF_BOL;
    lx_emit(&lx, TK_EOF, lx.line, lx.col);
    buf_free(&lx.text);
    return head.next;
}

int token_is(const Token *t, const char *s)
{
    return t->kind == TK_PUNCT && strcmp(t->text, s) == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
