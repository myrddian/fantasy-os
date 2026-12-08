/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "value_guides.h"

/* The guides (value_guides.h). A use that takes a held copy is one PICK, 1 clock at any depth to
 * 62 (spec/isa/native-v6.md), so it saves the clocks of the instructions it replaces less one; a
 * local's LDL among them is a PICK too, 1 clock. Holding costs a DUP and a PUT at the first copy,
 * the temporary's opening LIT 0 and closing DROP, and a LIT 0 and a PUT for each local whose free
 * opening it stops. Each count is weighted by the loop depth of where it runs, as the stack-locals
 * pass weighs a local's uses, and a use past a conditional branch by the half of the paths taken
 * to reach it (ruling: no profile says which way a branch goes). A value whose uses save less
 * than it costs is re-made or reloaded (docs/adr/0035-value-model.md#4-the-guides). */

int32_t guide_clocks(const Insn *in)
{
    switch (in->op) {
    case OP_LIT: return in->kind == OPND_REF || (in->imm > 127u && in->imm < 0xffffff80u) ? 3 : 1;
    case OP_LEAL: return 2;
    case OP_EQ:
    case OP_ULT:
    case OP_LOAD:
    case OP_LOADB: return 3;
    case OP_LOADH: return 4;
    case OP_LT:
    case OP_GT:
    case OP_LE: return 5;
    case OP_LOADBS: return 6;
    case OP_LOADHS: return 8;
    case OP_DIV:
    case OP_MOD:
    case OP_DIVU:
    case OP_MODU: return 280;
    default: return 1;
    }
}

/* Constants are re-pushed: a short LIT costs what the PICK replacing it would, and the owner's
 * rule re-pushes a long one too. A local's LDL becomes a PICK once the local is on the stack, so
 * only a local reached through memory (frame class) is worth holding. */
int guide_holdable(ValueClass cls, const Insn *last)
{
    switch (cls) {
    case VALUE_CONSTANT:
    case VALUE_LOCAL:
    case VALUE_FRESH:
    case VALUE_DEVICE: return 0;
    case VALUE_FRAME: return 1;
    default: return last->op != OP_LDL;
    }
}

/* Beyond this a group is worth keeping whatever else it adds. */
#define BENEFIT_CAP (1 << 24)

int32_t guide_add(int32_t total, int32_t more)
{
    return total + more > BENEFIT_CAP ? BENEFIT_CAP : total + more;
}

int32_t guide_hold_cost(int weight, int lost)
{
    return 2 * (int32_t)weight + 2 + 2 * (int32_t)lost;
}

/* Beyond this many branches a use is taken to save nothing. */
#define BRANCHES_COUNTED 8

int32_t guide_use_saving(const Insn *code, int start, int end, int weight, int branches)
{
    int32_t saved = -1;
    int i;

    if (weight < 1) {
        weight = 1;
    }
    for (i = start; i <= end; i++) {
        saved = guide_add(saved, guide_clocks(&code[i]));
    }
    if (branches >= BRANCHES_COUNTED) {
        return 0;
    }
    saved = saved > BENEFIT_CAP / weight ? BENEFIT_CAP : saved * (int32_t)weight;
    return saved >> branches;
}

/* Clocks to push a word past the buffer's end to memory and bring it back: a spill or a fill is a
 * RAM transaction of 3 edges (spec/microarchitecture/processor-v1.md), and a dispatch that moved
 * one entry took 2.9 to 3.3 clocks more than the same instruction moving none, 2.3 to 3.0 an
 * entry in bursts, on boot, the REPL form, the console bench and the hold save (perf log, "cons32cc
 * phase 2, step 1"). */
#define SPILL_CLOCKS 6

int32_t guide_depth_charge(int entry, int depth, int held)
{
    int over = entry + depth + held - VALUE_STACK_ENTRIES;

    return over > 0 ? SPILL_CLOCKS * (int32_t)over : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
