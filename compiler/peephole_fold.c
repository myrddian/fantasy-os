/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "peephole_internal.h"

/*
 * Constant folding, as the ISA computes each operation (spec/isa/native-v2.md): words modulo
 * 2^32 and shift counts in bits 4:0. Division is never folded, since it can trap.
 *
 *   LIT a; LIT b; op              ->  LIT (a op b)      ADD SUB AND OR XOR SHL SHR SAR MUL and
 *                                                       the compares
 *   LIT a; NEG or NOT             ->  LIT -a or ~a
 *   LIT a; op; LIT b; op          ->  LIT (a . b); op   AND OR XOR MUL, and shifts whose
 *                                                       counts add up to under 32
 *   LIT a; ADD or SUB; LIT b; ADD or SUB  ->  LIT (+-a +-b); ADD
 *   LIT 0; SUB OR XOR SHL SHR SAR, LIT 1; MUL, LIT -1; AND  ->  (nothing)
 *   LOADB; LIT m; AND             ->  LOADB             m keeps bits 7:0, likewise LOADH and
 *                                                       15:0; LOADBS; LIT 0xff; AND -> LOADB
 *   compare; LIT m; AND           ->  compare           m odd: the result is 0 or 1
 *   LOADB or LOADBS; LIT 24; SHL; LIT 24; SAR  ->  LOADBS, likewise halfwords with 16
 */

static uint32_t shift_right_arith(uint32_t a, uint32_t s)
{
    if ((a & 0x80000000u) == 0) {
        return a >> s;
    }
    return ~(~a >> s);
}

/* Sets *r to a op b. Returns 0 for an operation this file does not fold. */
static int fold_binary(Op op, uint32_t a, uint32_t b, uint32_t *r)
{
    uint32_t sa = a ^ 0x80000000u;
    uint32_t sb = b ^ 0x80000000u;

    switch (op) {
    case OP_ADD: *r = a + b; return 1;
    case OP_SUB: *r = a - b; return 1;
    case OP_AND: *r = a & b; return 1;
    case OP_OR: *r = a | b; return 1;
    case OP_XOR: *r = a ^ b; return 1;
    case OP_MUL: *r = a * b; return 1;
    case OP_SHL: *r = a << (b & 31u); return 1;
    case OP_SHR: *r = a >> (b & 31u); return 1;
    case OP_SAR: *r = shift_right_arith(a, b & 31u); return 1;
    case OP_EQ: *r = a == b; return 1;
    case OP_ULT: *r = a < b; return 1;
    case OP_LT: *r = sa < sb; return 1;
    case OP_GT: *r = sa > sb; return 1;
    case OP_LE: *r = sa <= sb; return 1;
    default: return 0;
    }
}

/* op a then op b as one op c, for x op a op b. */
static int fold_pair(Op op, uint32_t a, uint32_t b, uint32_t *c)
{
    switch (op) {
    case OP_AND: *c = a & b; return 1;
    case OP_OR: *c = a | b; return 1;
    case OP_XOR: *c = a ^ b; return 1;
    case OP_MUL: *c = a * b; return 1;
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
        *c = (a & 31u) + (b & 31u);
        return *c < 32u;
    default: return 0;
    }
}

/* x op v is x. */
static int identity(Op op, uint32_t v)
{
    switch (op) {
    case OP_SUB:
    case OP_OR:
    case OP_XOR:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR: return v == 0;
    case OP_MUL: return v == 1;
    case OP_AND: return v == 0xFFFFFFFFu;
    default: return 0;
    }
}

static int is_add_or_sub(const Insn *in)
{
    return peep_is_op(in, OP_ADD) || peep_is_op(in, OP_SUB);
}

static uint32_t signed_term(const Insn *op, uint32_t v)
{
    return op->op == OP_ADD ? v : 0u - v;
}

static int fold_literals(Insn *t, int *n, int free)
{
    uint32_t r;

    if (free >= 4 && peep_is_lit(&t[-4]) && is_add_or_sub(&t[-3]) && peep_is_lit(&t[-2]) &&
        is_add_or_sub(&t[-1])) {
        t[-4].imm = signed_term(&t[-3], t[-4].imm) + signed_term(&t[-1], t[-2].imm);
        peep_set_op(&t[-3], OP_ADD);
        *n -= 2;
        return 1;
    }

    if (free >= 3 && peep_is_lit(&t[-3]) && peep_is_lit(&t[-2]) && t[-1].kind == OPND_NONE &&
        fold_binary(t[-1].op, t[-3].imm, t[-2].imm, &r)) {
        t[-3].imm = r;
        *n -= 2;
        return 1;
    }
    if (free >= 2 && peep_is_lit(&t[-2]) &&
        (peep_is_op(&t[-1], OP_NEG) || peep_is_op(&t[-1], OP_NOT))) {
        t[-2].imm = t[-1].op == OP_NEG ? 0u - t[-2].imm : ~t[-2].imm;
        *n -= 1;
        return 1;
    }
    if (free >= 4 && peep_is_lit(&t[-4]) && peep_is_lit(&t[-2]) && t[-3].kind == OPND_NONE &&
        peep_is_op(&t[-1], t[-3].op) && fold_pair(t[-1].op, t[-4].imm, t[-2].imm, &r)) {
        t[-4].imm = r;
        *n -= 2;
        return 1;
    }
    if (free >= 2 && peep_is_lit(&t[-2]) && t[-1].kind == OPND_NONE &&
        identity(t[-1].op, t[-2].imm)) {
        *n -= 2;
        return 1;
    }
    return 0;
}

/* The mask m only clears bits the value on top already has clear. */
static int mask_is_redundant(const Insn *value, uint32_t m)
{
    if (peep_is_op(value, OP_LOADB)) {
        return (m & 0xFFu) == 0xFFu;
    }
    if (peep_is_op(value, OP_LOADH)) {
        return (m & 0xFFFFu) == 0xFFFFu;
    }
    return peep_is_compare(value) && (m & 1u) != 0;
}

/* LIT s; SHL; LIT s; SAR at t[0..4): sign extension from bit 31 - s. */
static int is_sign_extend(const Insn *t, uint32_t s)
{
    return peep_is_imm(&t[0], OP_LIT, s) && peep_is_op(&t[1], OP_SHL) &&
           peep_is_imm(&t[2], OP_LIT, s) && peep_is_op(&t[3], OP_SAR);
}

static int fold_narrow(Insn *t, int *n, int free)
{
    if (free >= 3 && peep_is_lit(&t[-2]) && peep_is_op(&t[-1], OP_AND)) {
        if (mask_is_redundant(&t[-3], t[-2].imm)) {
            *n -= 2;
            return 1;
        }
        if ((peep_is_op(&t[-3], OP_LOADBS) && t[-2].imm == 0xFFu) ||
            (peep_is_op(&t[-3], OP_LOADHS) && t[-2].imm == 0xFFFFu)) {
            peep_set_op(&t[-3], t[-3].op == OP_LOADBS ? OP_LOADB : OP_LOADH);
            *n -= 2;
            return 1;
        }
    }
    if (free >= 5 && is_sign_extend(&t[-4], 24u) &&
        (peep_is_op(&t[-5], OP_LOADB) || peep_is_op(&t[-5], OP_LOADBS))) {
        peep_set_op(&t[-5], OP_LOADBS);
        *n -= 4;
        return 1;
    }
    if (free >= 5 && is_sign_extend(&t[-4], 16u) &&
        (peep_is_op(&t[-5], OP_LOADH) || peep_is_op(&t[-5], OP_LOADHS))) {
        peep_set_op(&t[-5], OP_LOADHS);
        *n -= 4;
        return 1;
    }
    return 0;
}

int peep_fold(Insn *t, int *n, int free)
{
    return fold_literals(t, n, free) || fold_narrow(t, n, free);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
