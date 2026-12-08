/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PREPROC_EXPR_H
#define CONS32_COMPILER_PREPROC_EXPR_H

/* Shared by the #if parser (preproc_expr.c) and its arithmetic (preproc_eval.c). */

#include "preproc_internal.h"

/* Bounds the parser's recursion, so deeply nested input cannot exhaust a small stack. Each
 * parenthesis opens two levels (a conditional and a unary operand), so about 127 nested
 * parentheses fit; C99 5.2.4.1 requires 63. Each unary operator or chained ?: opens one. */
#define MAX_IF_DEPTH 256

typedef struct Value {
    uint32_t v;
    int is_unsigned;
} Value;

typedef struct Expr {
    Pp *pp;
    Token *tok;
    int evaluate; /* 0 inside the unevaluated side of &&, || and ?: */
    int failed;
    int depth; /* open conditional and unary levels, capped at MAX_IF_DEPTH */
} Expr;

/* Reports message once per expression, with %s replaced by t's spelling or "end of line". */
void pp_expr_fail(Expr *e, const Token *t, const char *message);

Value pp_value(uint32_t v, int is_unsigned);

/* Applies a binary operator other than && and || with the usual arithmetic conversions. */
Value pp_apply(Expr *e, const Token *op, Value a, Value b);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
