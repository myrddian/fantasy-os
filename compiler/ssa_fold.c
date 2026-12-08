/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/* Folding in CONS-32 arithmetic (spec/isa/native-v2.md): words wrap modulo 2^32, a shift takes
 * bits 4:0 of its count, DIV and MOD truncate toward zero with the remainder taking the dividend's
 * sign, INT_MIN DIV -1 is INT_MIN and INT_MIN MOD -1 is 0, and a compare gives 0 or 1. Everything
 * is computed on unsigned words, so no host C rule can differ. */

#define SIGN 0x80000000u

static uint32_t magnitude(uint32_t x)
{
    return (x & SIGN) ? 0u - x : x;
}

/* DIV or MOD by a nonzero divisor. */
static uint32_t divide(int code, uint32_t a, uint32_t b)
{
    uint32_t q = magnitude(a) / magnitude(b);
    uint32_t r = magnitude(a) % magnitude(b);

    if (code == OP_MOD) {
        return (a & SIGN) ? 0u - r : r;
    }
    return ((a ^ b) & SIGN) ? 0u - q : q;
}

static uint32_t shift_right_arith(uint32_t a, uint32_t n)
{
    return (a & SIGN) ? ~(~a >> n) : a >> n;
}

int ssa_fold_arity(int code)
{
    switch (code) {
    case OP_NEG:
    case OP_NOT: return 1;
    case OP_ADD:
    case OP_SUB:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_ULT:
    case OP_LT:
    case OP_GT:
    case OP_LE:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
    case OP_MUL:
    case OP_DIV:
    case OP_MOD:
    case OP_DIVU:
    case OP_MODU: return 2;
    default: return 0;
    }
}

int ssa_fold(int code, uint32_t a, uint32_t b, uint32_t *out)
{
    uint32_t r;

    if (ssa_fold_arity(code) == 0 ||
        (b == 0 && (code == OP_DIV || code == OP_MOD || code == OP_DIVU || code == OP_MODU))) {
        return 0;
    }
    switch (code) {
    case OP_NEG: r = 0u - a; break;
    case OP_NOT: r = ~a; break;
    case OP_ADD: r = a + b; break;
    case OP_SUB: r = a - b; break;
    case OP_AND: r = a & b; break;
    case OP_OR: r = a | b; break;
    case OP_XOR: r = a ^ b; break;
    case OP_EQ: r = a == b; break;
    case OP_ULT: r = a < b; break;
    case OP_LT: r = (a ^ SIGN) < (b ^ SIGN); break;
    case OP_GT: r = (a ^ SIGN) > (b ^ SIGN); break;
    case OP_LE: r = (a ^ SIGN) <= (b ^ SIGN); break;
    case OP_SHL: r = a << (b & 31u); break;
    case OP_SHR: r = a >> (b & 31u); break;
    case OP_SAR: r = shift_right_arith(a, b & 31u); break;
    case OP_MUL: r = a * b; break;
    case OP_DIVU: r = a / b; break;
    case OP_MODU: r = a % b; break;
    default: r = divide(code, a, b); break;
    }
    *out = r;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
