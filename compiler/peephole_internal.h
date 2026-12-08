/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PEEPHOLE_INTERNAL_H
#define CONS32_COMPILER_PEEPHOLE_INTERNAL_H

#include "emit.h"

/*
 * Shared by the peephole rule files. Each rule file's entry point looks at the unpinned tail of
 * out[0..*n), where t is out + *n and free is the number of unpinned entries at its end, and
 * rewrites it once. It returns 1 when a rule applied.
 */

int peep_is_imm(const Insn *in, Op op, uint32_t v);
int peep_is_op(const Insn *in, Op op);
int peep_is_lit(const Insn *in);
void peep_set_op(Insn *in, Op op);
/* LDL, LEAL or LIT: one entry that pushes a word and reads or writes no memory. */
int peep_is_pure_push(const Insn *in);
/* EQ, ULT, LT, GT or LE: a result of 0 or 1. */
int peep_is_compare(const Insn *in);

/* peephole_fold.c: constants, identities and the masks of narrow values. */
int peep_fold(Insn *t, int *n, int free);

/* peephole_branch.c: compares, conditional jumps and operand order. */
int peep_branch(Insn *t, int *n, int free);

/* peephole_store.c: narrowing that only feeds a narrow store, and with addends the addends of
 * symbols. */
int peep_store(Insn *t, int *n, int free, int addends);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
