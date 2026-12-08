/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Lower divisions with proven constant operands. Keep the normal instructions for zero or
 * for any divisor whose replacement is not implemented. */

/* Called before descending a binary chain. A failed trial has emitted nothing. */
int gen_fold_divide(Gen *g, Node *n)
{
    int valid;
    uint32_t value;

    if (n->kind != ND_DIV && n->kind != ND_MOD) {
        return 0;
    }
    value = const_eval_codegen(n, &valid);
    if (!valid) {
        return 0;
    }
    gen_imm(g, OP_LIT, value);
    return 1;
}

static void lit_op(Gen *g, uint32_t value, Op op)
{
    gen_imm(g, OP_LIT, value);
    gen_op(g, op);
}

/* A negative value needs a bias of d - 1 before SAR to truncate toward zero. */
static void signed_pow2(Gen *g, uint32_t magnitude, uint32_t shift, int remainder)
{
    if (remainder) {
        gen_op(g, OP_DUP);
    }
    gen_op(g, OP_DUP);
    lit_op(g, 31u, shift == 1u ? OP_SHR : OP_SAR);
    if (shift != 1u) {
        lit_op(g, magnitude - 1u, OP_AND);
    }
    gen_op(g, OP_ADD);
    lit_op(g, shift, OP_SAR);
    if (remainder) {
        lit_op(g, shift, OP_SHL);
        gen_op(g, OP_SUB);
    }
}

static void gen_pow2(Gen *g, uint32_t magnitude, int is_unsigned, int negative, int remainder)
{
    uint32_t shift = 0;

    if (magnitude == 1u) {
        if (remainder) {
            gen_op(g, OP_DROP);
            gen_imm(g, OP_LIT, 0u);
        } else if (negative) {
            gen_op(g, OP_NEG);
        }
        return;
    }
    if (!is_unsigned && magnitude == 0x80000000u) {
        /* Only INT_MIN divided by INT_MIN gives one. Its remainder is zero. */
        if (remainder) {
            gen_op(g, OP_DUP);
        }
        lit_op(g, magnitude, OP_EQ);
        if (remainder) {
            lit_op(g, 31u, OP_SHL);
            gen_op(g, OP_SUB);
        }
        return;
    }
    while ((magnitude >> shift) != 1u) {
        shift++;
    }
    if (is_unsigned) {
        lit_op(g, remainder ? magnitude - 1u : shift, remainder ? OP_AND : OP_SHR);
    } else {
        signed_pow2(g, magnitude, shift, remainder);
        if (negative && !remainder) {
            gen_op(g, OP_NEG);
        }
    }
}

/* For a non-power of two, UINT32_MAX / d equals floor(2^32 / d), because d cannot divide
 * 2^32. Double that quotient and remainder to examine ceil(2^(32+s) / d) without a wide
 * host integer. If the rounding error m*d - 2^(32+s) is <= 2^s, its contribution to the
 * result is less than 1/d for every 32-bit x. That is too small to cross the next integer
 * from x/d, so high(x*m) >> s is exact. Large divisors already have a short native path. */
static int reciprocal(uint32_t divisor, uint32_t *multiplier, uint32_t *shift)
{
    uint32_t q;
    uint32_t r;
    uint32_t s;

    if (divisor >= 0x80000000u) {
        return 0;
    }
    q = 0xFFFFFFFFu / divisor;
    r = 0xFFFFFFFFu % divisor + 1u;
    for (s = 0; s < 31u; s++) {
        if (q != 0xFFFFFFFFu && divisor - r <= (1u << s)) {
            *multiplier = q + 1u;
            *shift = s;
            return 1;
        }
        if (q > 0x7FFFFFFFu) {
            break;
        }
        q += q;
        r += r;
        if (r >= divisor) {
            r -= divisor;
            q++;
        }
    }
    return 0;
}

/* x -> high 32 bits of x*m, using only word operations. The two carry sums fit in a word:
 * each sums a 16-by-16 product and a term at most 0xFFFF. Stack shapes omit the caller's
 * preserved entries under x. hi and lo are the limbs of x. */
static void multiply_high(Gen *g, uint32_t multiplier)
{
    uint32_t ml = multiplier & 0xFFFFu;
    uint32_t mh = multiplier >> 16;

    gen_op(g, OP_DUP);
    lit_op(g, 16u, OP_SHR);
    gen_op(g, OP_SWAP);
    lit_op(g, 0xFFFFu, OP_AND); /* hi lo */
    gen_op(g, OP_DUP);
    lit_op(g, ml, OP_MUL);
    lit_op(g, 16u, OP_SHR);
    gen_imm(g, OP_PICK, 2u);
    lit_op(g, ml, OP_MUL);
    gen_op(g, OP_ADD); /* hi lo t, where t = hi*ml + (lo*ml >> 16) */
    gen_op(g, OP_DUP);
    lit_op(g, 16u, OP_SHR);
    gen_op(g, OP_SWAP);
    lit_op(g, 0xFFFFu, OP_AND);
    gen_imm(g, OP_PICK, 2u);
    lit_op(g, mh, OP_MUL);
    gen_op(g, OP_ADD);
    lit_op(g, 16u, OP_SHR);
    gen_op(g, OP_ADD); /* hi lo carry, the sum of the two cross-product carries */
    gen_op(g, OP_SWAP);
    gen_op(g, OP_DROP);
    gen_op(g, OP_SWAP);
    lit_op(g, mh, OP_MUL);
    gen_op(g, OP_ADD);
}

/* x -> sign |x|, with |INT_MIN| represented as unsigned 0x80000000. */
static void save_magnitude(Gen *g)
{
    gen_op(g, OP_DUP);
    lit_op(g, 31u, OP_SAR);
    gen_op(g, OP_SWAP);
    gen_op(g, OP_OVER);
    gen_op(g, OP_XOR);
    gen_op(g, OP_OVER);
    gen_op(g, OP_SUB);
}

/* The unsigned magnitude can divide and multiply without overflow. Restore the numerator's
 * sign on both results, then reverse the quotient sign for a negative divisor. */
static void gen_reciprocal(Gen *g, uint32_t divisor, uint32_t multiplier, uint32_t shift,
                           int is_unsigned, int negative, int remainder)
{
    if (!is_unsigned) {
        save_magnitude(g);
    }
    if (remainder) {
        gen_op(g, OP_DUP);
    }
    multiply_high(g, multiplier);
    if (shift != 0) {
        lit_op(g, shift, OP_SHR);
    }
    if (remainder) {
        lit_op(g, divisor, OP_MUL);
        gen_op(g, OP_SUB);
    }
    if (!is_unsigned) {
        gen_op(g, OP_OVER);
        gen_op(g, OP_XOR);
        gen_op(g, OP_SWAP);
        gen_op(g, OP_SUB);
        if (negative && !remainder) {
            gen_op(g, OP_NEG);
        }
    }
}

/* The left operand is already on top of the stack. A proven constant right operand has
 * no executed side effects, so only the real numerator is evaluated. */
int gen_divide_rhs(Gen *g, NodeKind kind, const Type *type, Node *rhs)
{
    uint32_t divisor;
    uint32_t magnitude;
    uint32_t multiplier;
    uint32_t shift;
    int valid;
    int negative;

    if (kind != ND_DIV && kind != ND_MOD) {
        return 0;
    }
    divisor = const_eval_codegen(rhs, &valid);
    if (!valid || divisor == 0) {
        return 0;
    }
    negative = !type->is_unsigned && (divisor & 0x80000000u) != 0;
    magnitude = negative ? 0u - divisor : divisor;
    if ((magnitude & (magnitude - 1u)) == 0) {
        gen_pow2(g, magnitude, type->is_unsigned, negative, kind == ND_MOD);
        return 1;
    }
    if (!reciprocal(magnitude, &multiplier, &shift)) {
        return 0;
    }
    gen_reciprocal(g, magnitude, multiplier, shift, type->is_unsigned, negative, kind == ND_MOD);
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
