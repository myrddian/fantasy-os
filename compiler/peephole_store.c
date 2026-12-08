/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "peephole_internal.h"

/*
 * Narrow stores and symbol addends.
 *
 *   narrow; SWAP; STOREB          ->  SWAP; STOREB      STOREB writes bits 7:0 of the value
 *   narrow; P; STOREB             ->  P; STOREB         (spec/isa/native-v2.md), and narrow
 *                                                       keeps them: LIT m; AND with m holding
 *                                                       bits 7:0, or LIT s; SHL; LIT s; SAR or
 *                                                       SHR with s up to 24. P is a pure push.
 *                                                       Likewise STOREH with bits 15:0 and 16.
 *   LIT sym+a; LIT k; ADD or SUB  ->  LIT sym+(a+k)     one relocated operand, addend modulo
 *                                                       2^32 (spec/abi/elf-v1.md)
 */

/* The number of entries ending just before t[0] that only change bits above the low bits
 * of a value bits wide, or 0. */
static int narrowing_before(const Insn *t, int free, uint32_t bits)
{
    uint32_t low = (1u << bits) - 1u;

    if (free >= 2 && peep_is_lit(&t[-2]) && peep_is_op(&t[-1], OP_AND) &&
        (t[-2].imm & low) == low) {
        return 2;
    }
    if (free >= 4 && peep_is_lit(&t[-4]) && peep_is_op(&t[-3], OP_SHL) && peep_is_lit(&t[-2]) &&
        t[-2].imm == t[-4].imm && t[-4].imm <= 32u - bits &&
        (peep_is_op(&t[-1], OP_SAR) || peep_is_op(&t[-1], OP_SHR))) {
        return 4;
    }
    return 0;
}

static int store_narrow(Insn *t, int *n, int free)
{
    uint32_t bits;
    int drop;

    if (free < 3 || (!peep_is_op(&t[-1], OP_STOREB) && !peep_is_op(&t[-1], OP_STOREH))) {
        return 0;
    }
    if (!peep_is_op(&t[-2], OP_SWAP) && !peep_is_pure_push(&t[-2])) {
        return 0;
    }
    bits = t[-1].op == OP_STOREB ? 8u : 16u;
    drop = narrowing_before(t - 2, free - 2, bits);
    if (drop == 0) {
        return 0;
    }
    t[-2 - drop] = t[-2];
    t[-1 - drop] = t[-1];
    *n -= drop;
    return 1;
}

static int symbol_addend(Insn *t, int *n, int free)
{
    if (free < 3 || t[-3].op != OP_LIT || t[-3].kind != OPND_REF || !peep_is_lit(&t[-2]) ||
        (!peep_is_op(&t[-1], OP_ADD) && !peep_is_op(&t[-1], OP_SUB))) {
        return 0;
    }
    t[-3].imm += t[-1].op == OP_ADD ? t[-2].imm : 0u - t[-2].imm;
    *n -= 2;
    return 1;
}

int peep_store(Insn *t, int *n, int free, int addends)
{
    return store_narrow(t, n, free) || (addends && symbol_addend(t, n, free));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
