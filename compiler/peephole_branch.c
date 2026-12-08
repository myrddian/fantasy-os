/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "peephole_internal.h"

/*
 * Compares, conditional jumps and the order of pure operands. Compares give 0 or 1
 * (spec/isa/native-v1.md), so each rewrite leaves every value and transfer unchanged.
 *
 *   EQ; LIT 0; EQ; JZ L           ->  SUB; JZ L         jump when a == b, that is a - b == 0
 *   LIT 0; JZ L                   ->  JMP L
 *   LIT k; JZ L, k nonzero        ->  (nothing)
 *   LOADBS; JZ or LIT 0; EQ       ->  LOADB; ...        a zero test needs no sign, likewise
 *                                                       LOADHS and LOADH
 *   compare; LIT 0; EQ; LIT 0; EQ ->  compare           the result is already 0 or 1
 *   GT; LIT 0; EQ                 ->  LE, and LE to GT
 *   ULT; LIT 1; XOR; LIT 0; EQ    ->  ULT
 *   A; B; SWAP                    ->  B; A              A and B pure pushes (LIT, LDL, LEAL)
 *   X; LIT k; ULT; LIT 1; XOR     ->  LIT k-1; X; ULT   x >= k as k - 1 < x, k nonzero
 *   LIT k; X; ULT; LIT 1; XOR     ->  X; LIT k+1; ULT   x <= k as x < k + 1, k not all ones
 *   LIT k; SWAP; LE               ->  LIT k-1; GT       signed x >= k as x > k - 1, k not the
 *                                                       most negative word
 *
 * The pure pushes read no memory and write nothing, so their order is not observable; a
 * volatile object is never reached by LDL (peephole.c).
 */

static int is_lit_zero_eq(const Insn *t)
{
    return peep_is_imm(&t[0], OP_LIT, 0) && peep_is_op(&t[1], OP_EQ);
}

static int is_signed_load(const Insn *in)
{
    return peep_is_op(in, OP_LOADBS) || peep_is_op(in, OP_LOADHS);
}

static int is_not_ult(const Insn *t)
{
    return peep_is_op(&t[0], OP_ULT) && peep_is_imm(&t[1], OP_LIT, 1) && peep_is_op(&t[2], OP_XOR);
}

static int branch_jumps(Insn *t, int *n, int free)
{
    if (free >= 4 && peep_is_op(&t[-4], OP_EQ) && is_lit_zero_eq(&t[-3]) && t[-1].op == OP_JZ) {
        peep_set_op(&t[-4], OP_SUB);
        t[-3] = t[-1];
        *n -= 2;
        return 1;
    }
    if (free >= 2 && peep_is_lit(&t[-2]) && t[-1].op == OP_JZ) {
        if (t[-2].imm != 0) {
            *n -= 2;
            return 1;
        }
        t[-2] = t[-1];
        t[-2].op = OP_JMP;
        *n -= 1;
        return 1;
    }
    if (free >= 2 && is_signed_load(&t[-2]) && t[-1].op == OP_JZ) {
        peep_set_op(&t[-2], t[-2].op == OP_LOADBS ? OP_LOADB : OP_LOADH);
        return 1;
    }
    if (free >= 3 && is_signed_load(&t[-3]) && is_lit_zero_eq(&t[-2])) {
        peep_set_op(&t[-3], t[-3].op == OP_LOADBS ? OP_LOADB : OP_LOADH);
        return 1;
    }
    return 0;
}

static int branch_compares(Insn *t, int *n, int free)
{
    if (free >= 5 && peep_is_compare(&t[-5]) && is_lit_zero_eq(&t[-4]) && is_lit_zero_eq(&t[-2])) {
        *n -= 4;
        return 1;
    }
    if (free >= 3 && (peep_is_op(&t[-3], OP_GT) || peep_is_op(&t[-3], OP_LE)) &&
        is_lit_zero_eq(&t[-2])) {
        peep_set_op(&t[-3], t[-3].op == OP_GT ? OP_LE : OP_GT);
        *n -= 2;
        return 1;
    }
    if (free >= 5 && is_not_ult(&t[-5]) && is_lit_zero_eq(&t[-2])) {
        *n -= 4;
        return 1;
    }
    return 0;
}

static int branch_order(Insn *t, int *n, int free)
{
    Insn first;

    if (free >= 3 && peep_is_pure_push(&t[-3]) && peep_is_pure_push(&t[-2]) &&
        peep_is_op(&t[-1], OP_SWAP)) {
        first = t[-3];
        t[-3] = t[-2];
        t[-2] = first;
        *n -= 1;
        return 1;
    }
    if (free >= 5 && peep_is_pure_push(&t[-5]) && peep_is_lit(&t[-4]) && t[-4].imm != 0 &&
        is_not_ult(&t[-3])) {
        first = t[-5];
        t[-5] = t[-4];
        t[-5].imm -= 1u;
        t[-4] = first;
        *n -= 2;
        return 1;
    }
    if (free >= 5 && peep_is_lit(&t[-5]) && t[-5].imm != 0xFFFFFFFFu && peep_is_pure_push(&t[-4]) &&
        is_not_ult(&t[-3])) {
        first = t[-5];
        t[-5] = t[-4];
        t[-4] = first;
        t[-4].imm += 1u;
        *n -= 2;
        return 1;
    }
    if (free >= 3 && peep_is_lit(&t[-3]) && t[-3].imm != 0x80000000u &&
        peep_is_op(&t[-2], OP_SWAP) && peep_is_op(&t[-1], OP_LE)) {
        t[-3].imm -= 1u;
        peep_set_op(&t[-2], OP_GT);
        *n -= 1;
        return 1;
    }
    return 0;
}

int peep_branch(Insn *t, int *n, int free)
{
    return branch_jumps(t, n, free) || branch_compares(t, n, free) || branch_order(t, n, free);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
