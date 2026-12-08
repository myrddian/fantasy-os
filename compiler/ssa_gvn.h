/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_SSA_GVN_H
#define CONS32_COMPILER_SSA_GVN_H

#include "ssa.h"

/* The scoped hash table of global value numbering (ssa_gvn.c, ssa_gvn_table.c). It holds the
 * values of the blocks on the dominator tree path being walked: entering a block takes a mark, and
 * leaving it takes every value entered since off again. Two operations are one entry when their
 * code, operand kind, imm, ref, access and memory state are the same and their operands have the
 * same leaders, in either order for an operation that commutes. Everything is in the arena of
 * the SsaFunc. */
typedef struct SsaGvnTable {
    const SsaFunc *f;
    const int *leader; /* per value: the value it is known to equal, itself when none */
    int *value;        /* per slot: the operation, or -1 */
    int *state;        /* per slot: the memory state that operation was keyed with */
    uint32_t mask;     /* the slots, less one: a power of two less one */
    int *undo;         /* the slots in the order they were filled */
    int nundo;
} SsaGvnTable;

void ssa_gvn_table_init(SsaGvnTable *t, SsaFunc *f, const int *leader);
/* The value already entered that equals operation id keyed with memory state (-1 for none), or
 * -1 after entering id. */
int ssa_gvn_table_find(SsaGvnTable *t, int id, int state);
/* Takes off every value entered since t->nundo was mark. */
void ssa_gvn_table_pop(SsaGvnTable *t, int mark);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
