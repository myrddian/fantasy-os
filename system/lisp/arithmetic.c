/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

static bool magnitude_product(int32_t a, int32_t b, int32_t *result)
{
    uint32_t left = (uint32_t)(a < 0 ? -a : a);
    uint32_t right = (uint32_t)(b < 0 ? -b : b);
    bool negative = (a < 0) != (b < 0);
    uint32_t limit = negative ? 536870912u : 536870911u;
    if (right != 0 && left > limit / right) {
        return false;
    }
    int32_t product = (int32_t)(left * right);
    *result = negative ? -product : product;
    return true;
}

static bool calculate(LispWorld *world, char operation, int32_t *left, int32_t right)
{
    switch (operation) {
    case '+':
        *left += right;
        break;
    case '-':
        *left -= right;
        break;
    case '*':
        if (!magnitude_product(*left, right, left)) {
            lisp_error(world, "fixnum-overflow");
            return false;
        }
        break;
    case '/':
        if (right == 0 || *left % right != 0) {
            lisp_error(world,
                       right == 0 ? "division-by-zero" : "arithmetic-error: noninteger quotient");
            return false;
        }
        *left /= right;
        break;
    }
    if (*left < LISP_FIX_MIN || *left > LISP_FIX_MAX) {
        lisp_error(world, "fixnum-overflow");
        return false;
    }
    return true;
}

LispValue lisp_arithmetic(LispWorld *world, char operation, LispValue arguments)
{
    int32_t result = operation == '*' || operation == '/' ? 1 : 0;
    LispValue value;
    if (operation == '-' || operation == '/') {
        if (!lisp_take(world, &arguments, &value)) {
            return lisp_error(world, "program-error: arithmetic requires an operand");
        }
        if ((value & 3u) != 0) {
            return lisp_error(world, "type-error: expected a fixnum");
        }
        if (arguments == LISP_NIL) {
            return calculate(world, operation, &result, lisp_number(value)) ? lisp_fixnum(result)
                                                                            : LISP_NIL;
        }
        result = lisp_number(value);
    }
    while (lisp_take(world, &arguments, &value)) {
        if ((value & 3u) != 0) {
            return lisp_error(world, "type-error: expected a fixnum");
        }
        if (!calculate(world, operation, &result, lisp_number(value))) {
            return LISP_NIL;
        }
    }
    return lisp_fixnum(result);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
