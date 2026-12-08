/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_LEXER_INTERNAL_H
#define CONS32_COMPILER_LEXER_INTERNAL_H

/* Shared by lexer.c and lexer_reader.c. */

#include "buffer.h"
#include "token.h"

typedef struct Lexer {
    Arena *arena;
    const char *src;
    size_t pos; /* always just past any line splices */
    int line;
    int col;
    const char *file;
    Dialect dialect;
    unsigned pending;  /* TF_BOL and TF_SPACE for the next token */
    int include_state; /* 1 after a '#' that starts a line, 2 after "# include" */
    Buffer text;       /* the spelling of the token being read */
    Token *tail;
} Lexer;

/* Moves past any line splices at the current position. */
void lx_skip_splices(Lexer *lx);

/* The current character, or the one n characters on, with splices skipped. */
char lx_peek(const Lexer *lx);
char lx_peek_at(const Lexer *lx, int n);

/* Moves to the next character; take also appends the current one to lx->text. */
void lx_advance(Lexer *lx);
void lx_take(Lexer *lx);

/* Turns lx->text into a token of the given kind starting at line and col. */
void lx_emit(Lexer *lx, TokenKind kind, int line, int col);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
