/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_TOKEN_H
#define CONS32_COMPILER_TOKEN_H

#include "arena.h"

#include <stdint.h>

/* The source language of one translation unit. DIALECT_BY_EXTENSION picks HolyC32 for a path
 * ending in ".HC" and C for anything else. Included files are lexed in the unit's dialect. */
typedef enum Dialect { DIALECT_BY_EXTENSION, DIALECT_HOLYC, DIALECT_C } Dialect;

typedef enum TokenKind {
    TK_EOF,
    TK_IDENT,  /* identifiers and keywords; the parser classifies keywords */
    TK_NUMBER, /* a pp-number; after preprocess() an integer constant with value and flags */
    TK_CHAR,   /* a character constant; after preprocess() value holds its int value */
    TK_STRING, /* a string literal; after preprocess() adjacent literals are joined into one */
               /* a wide literal (TF_WIDE) is lexed with its L but rejected when it is used */
    TK_PUNCT,  /* a punctuator, with digraphs spelled canonically ("<:" becomes "[") */
    TK_HEADER, /* <name> after #include; never in a TokenList */
    TK_OTHER,  /* any other character, such as '@' in C; preprocess() rejects survivors */
    TK_FILE_END,   /* internal: closes an included file's tokens */
    TK_PLACEMARKER /* internal: an empty macro argument next to ## */
} TokenKind;

/* Token flags. */
#define TF_BOL 1u      /* first token of a source line */
#define TF_SPACE 2u    /* whitespace or a comment came before it */
#define TF_UNSIGNED 4u /* integer constant: u or U suffix */
#define TF_LONG 8u     /* integer constant: l or L suffix */
#define TF_DECIMAL 16u /* integer constant: written in decimal */
#define TF_WIDE 32u    /* L'x' or L"x": kept for # and skipped groups, rejected when used */

typedef struct HideSet HideSet;

typedef struct Token {
    TokenKind kind;
    const char *text; /* the spelling, NUL-terminated, with line splices removed */
    int len;
    const char *file; /* source position; tokens from a macro expansion carry the invocation's */
    int line;
    int col;
    unsigned flags;
    uint32_t value;   /* TK_NUMBER and TK_CHAR, set by preprocess(); chars are signed */
    const char *str;  /* TK_STRING after preprocess(): the decoded bytes, without a final NUL */
    int str_len;
    HideSet *hide;    /* preprocessor-internal: macros that may not expand this token */
    struct Token *next;
} Token;

/* A preprocessed translation unit. tokens[count] is a TK_EOF token, and tokens[i].next is
 * tokens + i + 1. Only TK_IDENT, TK_NUMBER, TK_CHAR, TK_STRING and TK_PUNCT appear before it. */
typedef struct TokenList {
    Token *tokens;
    int count;
    const char *path;
    Dialect dialect; /* resolved: DIALECT_HOLYC or DIALECT_C */
    int is_runtime;  /* one of the runtime's sources, which main adds after the user's files */
} TokenList;

/* Lexes NUL-terminated text into a list ending with TK_EOF. Positions start at line 1, col 1 and
 * name file. Errors are reported through diag_error. */
Token *lex_text(Arena *a, const char *file, const char *text, Dialect d);

/* Returns 1 when the token is a punctuator spelled s. */
int token_is(const Token *t, const char *s);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
