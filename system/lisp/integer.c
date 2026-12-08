/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

static LispValue checked(LispWorld *world, int32_t value)
{
    return value < LISP_FIX_MIN || value > LISP_FIX_MAX ? lisp_error(world, "fixnum-overflow")
                                                       : lisp_fixnum(value);
}

static bool number(LispWorld *world, LispValue *arguments, int32_t *value)
{
    LispValue tagged;
    if (!lisp_take(world, arguments, &tagged)) {
        lisp_error(world, "program-error: missing integer operand");
        return false;
    }
    if ((tagged & 3u) != 0) {
        lisp_error(world, "type-error: expected a fixnum");
        return false;
    }
    *value = lisp_number(tagged);
    return true;
}

static LispValue shift(LispWorld *world, int32_t value, int32_t count)
{
    if (value == 0 || count == 0) {
        return lisp_fixnum(value);
    }
    if (count < 0) {
        if (count <= -29) {
            return lisp_fixnum(value < 0 ? -1 : 0);
        }
        int32_t divisor = (int32_t)(1u << (uint32_t)(-count));
        int32_t result = value / divisor;
        if (value < 0 && value % divisor != 0) {
            result--;
        }
        return lisp_fixnum(result);
    }
    if (count > 29) {
        return lisp_error(world, "fixnum-overflow");
    }
    int32_t scale = (int32_t)(1u << (uint32_t)count);
    if (value < LISP_FIX_MIN / scale || value > LISP_FIX_MAX / scale) {
        return lisp_error(world, "fixnum-overflow");
    }
    return lisp_fixnum(value * scale);
}

static bool compare(const char *name, int32_t left, int32_t right)
{
    if (name[0] == '=') {
        return left == right;
    }
    if (name[0] == '<') {
        return left < right || (name[1] == '=' && left == right);
    }
    if (name[0] == '>') {
        return left > right || (name[1] == '=' && left == right);
    }
    return left != right;
}

static LispValue comparison(LispWorld *world, const char *name, LispValue arguments)
{
    int32_t left, right;
    LispValue rest = arguments;
    if (!number(world, &rest, &left)) {
        return LISP_NIL;
    }
    bool matches = true;
    while (rest != LISP_NIL) {
        if (!number(world, &rest, &right)) {
            return LISP_NIL;
        }
        matches = compare(name, left, right) && matches;
        left = right;
    }
    if (name[0] == '/') {
        LispValue first, other;
        while (lisp_take(world, &arguments, &first)) {
            LispValue following = arguments;
            while (lisp_take(world, &following, &other)) {
                matches = matches && first != other;
            }
        }
    }
    return matches ? LISP_TRUE : LISP_NIL;
}

static LispValue bitwise(LispWorld *world, const char *name, LispValue arguments)
{
    uint32_t value = name[3] == 'A' ? UINT32_MAX : 0;
    int32_t word;
    while (arguments != LISP_NIL) {
        if (!number(world, &arguments, &word)) {
            return LISP_NIL;
        }
        if (name[3] == 'A') {
            value &= (uint32_t)word;
        } else if (name[3] == 'I') {
            value |= (uint32_t)word;
        } else {
            value ^= (uint32_t)word;
        }
    }
    return value << 2;
}

LispValue lisp_integer_op(LispWorld *world, const char *name, LispValue arguments)
{
    if (name[0] == '=' || name[0] == '<' || name[0] == '>' || name[0] == '/') {
        return comparison(world, name, arguments);
    }
    if (name[0] == 'L' && name[3] != 'N') {
        return bitwise(world, name, arguments);
    }
    int32_t left, right = 1;
    if (!number(world, &arguments, &left)) {
        return LISP_NIL;
    }
    if (name[0] == '1' || name[0] == 'L') {
        if (arguments != LISP_NIL) {
            return lisp_error(world, "program-error: expected one integer operand");
        }
        if (name[0] == 'L') {
            return ~(uint32_t)left << 2;
        }
        return checked(world, name[1] == '+' ? left + 1 : left - 1);
    }
    if ((arguments != LISP_NIL || name[0] != 'T') && !number(world, &arguments, &right)) {
        return LISP_NIL;
    }
    if (arguments != LISP_NIL) {
        return lisp_error(world, "program-error: expected two integer operands");
    }
    if (name[0] == 'A') {
        return shift(world, left, right);
    }
    if (right == 0) {
        return lisp_error(world, "division-by-zero");
    }
    if (name[0] == 'T') {
        LispValue primary = checked(world, left / right);
        return lisp_two_values(world, primary, lisp_fixnum(left % right));
    }
    int32_t rem = left % right;
    if (rem != 0 && ((rem < 0) != (right < 0))) {
        rem += right;
    }
    return lisp_fixnum(rem);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
