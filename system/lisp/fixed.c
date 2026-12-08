/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixed.h"
#include "fixed_sine.h"

#include <string.h>

#define FIX_SIGN 0x80000000u
#define LIMB 0xffffu

LispValue lisp_fixed_box(LispWorld *world, uint32_t raw)
{
    LispValue result = lisp_alloc(world, LISP_FIXED, 1);
    LispValue *payload = lisp_object(world, result, LISP_FIXED);
    if (payload != NULL) {
        payload[0] = raw;
    }
    return result;
}

bool lisp_fixed_read(LispWorld *world, LispValue value, uint32_t *raw)
{
    const LispValue *payload = lisp_object(world, value, LISP_FIXED);
    if (payload == NULL) {
        return false;
    }
    *raw = payload[0];
    return true;
}

static uint32_t magnitude(uint32_t raw)
{
    return (raw & FIX_SIGN) != 0 ? 0u - raw : raw;
}

static LispValue overflow(LispWorld *world)
{
    return lisp_error(world, "arithmetic-error: fixed-point overflow");
}

static LispValue signed_result(LispWorld *world, uint32_t absolute, bool negative)
{
    if (absolute > FIX_SIGN || (absolute == FIX_SIGN && !negative)) {
        return overflow(world);
    }
    return lisp_fixed_box(world, negative ? 0u - absolute : absolute);
}

static LispValue fixed_product(LispWorld *world, uint32_t a, uint32_t b)
{
    bool negative = ((a ^ b) & FIX_SIGN) != 0;
    a = magnitude(a);
    b = magnitude(b);

    /* A low-high limb accumulation gives the wide product with only 32-bit operations. */
    uint32_t low = (a & LIMB) * (b & LIMB);
    uint32_t mid = (a >> 16) * (b & LIMB) + (low >> 16);
    uint32_t cross = (a & LIMB) * (b >> 16) + (mid & LIMB);
    uint32_t high = (a >> 16) * (b >> 16) + (mid >> 16) + (cross >> 16);
    if (high > LIMB) {
        return overflow(world);
    }
    return signed_result(world, (high << 16) | (cross & LIMB), negative);
}

static LispValue fixed_quotient(LispWorld *world, uint32_t a, uint32_t b)
{
    if (b == 0) {
        return lisp_error(world, "division-by-zero");
    }
    bool negative = ((a ^ b) & FIX_SIGN) != 0;
    a = magnitude(a);
    b = magnitude(b);
    uint32_t integer = a / b;
    uint32_t rest = a % b;
    if (integer > 32768u) {
        return overflow(world);
    }

    /* The remainder is below b, which is at most 2^31, so doubling fits a word. */
    uint32_t fraction = 0;
    for (uint32_t bit = 0; bit < 16u; bit++) {
        rest <<= 1;
        fraction <<= 1;
        if (rest >= b) {
            rest -= b;
            fraction |= 1u;
        }
    }
    return signed_result(world, (integer << 16) | fraction, negative);
}

static LispValue fixed_sum(LispWorld *world, uint32_t a, uint32_t b, bool add)
{
    uint32_t raw = add ? a + b : a - b;
    uint32_t signs = add ? ~((uint32_t)(a ^ b)) : a ^ b;
    if ((signs & (a ^ raw) & FIX_SIGN) != 0) {
        return overflow(world);
    }
    return lisp_fixed_box(world, raw);
}

static uint32_t fixed_sine(uint32_t angle)
{
    uint32_t index = (angle & LIMB) >> 6;
    uint32_t within = index & 255u;
    uint32_t sample = sine_quarter[(index & 256u) != 0 ? 256u - within : within];
    return (index & 512u) != 0 ? 0u - sample : sample;
}

static LispValue fixed_from_integer(LispWorld *world, LispValue value)
{
    if ((value & 3u) != 0) {
        return lisp_error(world, "type-error: FX expects an integer");
    }
    int32_t integer = lisp_number(value);
    if (integer < -32768 || integer > 32767) {
        return overflow(world);
    }
    return lisp_fixed_box(world, (uint32_t)integer << 16);
}

static LispValue fixed_unary(LispWorld *world, const char *name, uint32_t raw)
{
    if (strcmp(name, "FX-TRUNCATE") == 0) {
        int32_t integer = (int32_t)(magnitude(raw) >> 16);
        return lisp_fixnum((raw & FIX_SIGN) != 0 ? -integer : integer);
    }
    uint32_t angle = strcmp(name, "FX-COS") == 0 ? raw + 16384u : raw;
    return lisp_fixed_box(world, fixed_sine(angle));
}

LispValue lisp_fixed_op(LispWorld *world, const char *name, LispValue args)
{
    bool binary = name[2] != 0 && name[3] == 0;
    LispValue left, right;
    if (!lisp_take(world, &args, &left) || (binary && !lisp_take(world, &args, &right)) ||
        args != LISP_NIL) {
        return lisp_error(world, "program-error: invalid fixed-point arguments");
    }
    if (name[2] == 0) {
        return fixed_from_integer(world, left);
    }
    uint32_t a, b;
    if (!lisp_fixed_read(world, left, &a) || (binary && !lisp_fixed_read(world, right, &b))) {
        return lisp_error(world, "type-error: expected a fixed-point value");
    }
    if (!binary) {
        return fixed_unary(world, name, a);
    }
    if (name[2] == '*') {
        return fixed_product(world, a, b);
    }
    if (name[2] == '/') {
        return fixed_quotient(world, a, b);
    }
    return fixed_sum(world, a, b, name[2] == '+');
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
