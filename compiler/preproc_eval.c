/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_expr.h"

#include "diag.h"

#include <string.h>

/*
 * Arithmetic for #if (C99 6.10.1). C99 evaluates in intmax_t and uintmax_t. CONS-32 has no long
 * long, so both are 32 bits here: int and unsigned arithmetic, wrapping modulo 2^32 for unsigned
 * values. Right shifts of negative values are arithmetic.
 */

void pp_expr_fail(Expr *e, const Token *t, const char *message)
{
    if (!e->failed) {
        diag_error(t->file, t->line, t->col, message, t->kind == TK_EOF ? "end of line" : t->text);
    }
    e->failed = 1;
}

static int32_t as_signed(uint32_t v)
{
    return v <= 0x7FFFFFFFu ? (int32_t)v : -(int32_t)(~v) - 1;
}

Value pp_value(uint32_t v, int is_unsigned)
{
    Value r;

    r.v = v;
    r.is_unsigned = is_unsigned;
    return r;
}

static Value divide(Expr *e, const Token *op, Value a, Value b, int u)
{
    int32_t x = as_signed(a.v);
    int32_t y = as_signed(b.v);
    int remainder = op->text[0] == '%';

    if (b.v == 0u) {
        if (e->evaluate) {
            pp_expr_fail(e, op, "division by zero in #if");
        }
        return pp_value(0u, u);
    }
    if (u) {
        return pp_value(remainder ? a.v % b.v : a.v / b.v, 1);
    }
    if (x == (int32_t)(-2147483647 - 1) && y == -1) {
        return pp_value(remainder ? 0u : a.v, 0);
    }
    return pp_value((uint32_t)(remainder ? x % y : x / y), 0);
}

static Value shift(Expr *e, const Token *op, Value a, Value b)
{
    uint32_t count = b.v;

    if ((!b.is_unsigned && as_signed(count) < 0) || count >= 32u) {
        if (e->evaluate) {
            pp_expr_fail(e, op, "shift count out of range in #if");
        }
        return pp_value(0u, a.is_unsigned);
    }
    if (op->text[0] == '<') {
        return pp_value(a.v << count, a.is_unsigned);
    }
    if (a.is_unsigned || as_signed(a.v) >= 0) {
        return pp_value(a.v >> count, a.is_unsigned);
    }
    return pp_value(~(~a.v >> count), 0);
}

static Value compare(const Token *op, Value a, Value b, int u)
{
    int less = u ? a.v < b.v : as_signed(a.v) < as_signed(b.v);
    int greater = u ? a.v > b.v : as_signed(a.v) > as_signed(b.v);
    const char *s = op->text;
    int r;

    if (strcmp(s, "<") == 0) {
        r = less;
    } else if (strcmp(s, ">") == 0) {
        r = greater;
    } else if (strcmp(s, "<=") == 0) {
        r = !greater;
    } else if (strcmp(s, ">=") == 0) {
        r = !less;
    } else if (strcmp(s, "==") == 0) {
        r = a.v == b.v;
    } else {
        r = a.v != b.v;
    }
    return pp_value((uint32_t)r, 0);
}

Value pp_apply(Expr *e, const Token *op, Value a, Value b)
{
    int u = a.is_unsigned || b.is_unsigned;

    switch (op->text[0]) {
    case '*': return pp_value(a.v * b.v, u);
    case '/':
    case '%': return divide(e, op, a, b, u);
    case '+': return pp_value(a.v + b.v, u);
    case '-': return pp_value(a.v - b.v, u);
    case '&': return pp_value(a.v & b.v, u);
    case '^': return pp_value(a.v ^ b.v, u);
    case '|': return pp_value(a.v | b.v, u);
    default: break;
    }
    if (token_is(op, "<<") || token_is(op, ">>")) {
        return shift(e, op, a, b);
    }
    return compare(op, a, b, u);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
