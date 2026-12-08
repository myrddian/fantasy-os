/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack.h"

/*
 * Deep stack access (ADR 0033). The buffer slot for depth d is the top index plus d, so a
 * depth is one more read address on the buffer and, for DEEP and XCHG, one write address.
 * The depth is counted before the microword's stack operation. Fills bring the entry on chip
 * as for TOS and NOS, so a depth beyond the on-chip entries costs one fill per missing entry.
 */

static bool exchanges(const Microinstruction *ins)
{
    return ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_XCHG;
}

static bool writes_deep(const Microinstruction *ins)
{
    return ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_DEEP;
}

/*
 * A_ADDR names the depth, so the L operand cannot be an A register and the context selector
 * is unavailable. NEXT_WORD would consume the operand that an operand depth names. XCHG writes
 * TOS and the deep entry, so it takes no stack operation. With TOS in a register, a PUSH writes
 * the old TOS to the buffer, so DEEP with PUSH would need two buffer writes on one edge.
 */
bool stack_deep_fields_valid(const Microinstruction *ins)
{
    if (ins->l != L_DEEP && !writes_deep(ins) && !exchanges(ins)) {
        return true;
    }
    bool operand_depth = ins->a == STACK_DEEP_OPERAND;
    if (ins->a > STACK_NEAR_DEPTH && !operand_depth) {
        return false;
    }
    if (ins->l == L_A || ins->m == M_CTX || (operand_depth && ins->m == M_NEXT_WORD)) {
        return false;
    }
    if (writes_deep(ins) && ins->stack == STACK_PUSH) {
        return false;
    }
    return !exchanges(ins) || ins->stack == STACK_NONE;
}

void stack_deep_decode(Microinstruction *ins)
{
    uint8_t deep = 0;
    if (ins->l == L_DEEP) {
        deep |= DEEP_READS;
    }
    if (writes_deep(ins)) {
        deep |= DEEP_WRITES;
    }
    if (exchanges(ins)) {
        deep |= DEEP_EXCHANGES;
    }
    if (deep != 0 && ins->a == STACK_DEEP_OPERAND) {
        deep |= DEEP_FROM_OPERAND;
    }
    ins->deep = deep;
    if (deep == 0 || (deep & DEEP_FROM_OPERAND)) {
        return;
    }
    uint8_t need = (uint8_t)(ins->a + 1u);
    if (ins->stack_depth < need) {
        ins->stack_depth = need;
    }
    if (ins->stack_buffer_depth < need) {
        ins->stack_buffer_depth = need;
    }
}

bool stack_deep_bad(const Cpu *cpu, const Microinstruction *ins)
{
    if (!(ins->deep & DEEP_FROM_OPERAND)) {
        return false;
    }
    return !cpu->fetch.operand_valid || cpu->fetch.operand > STACK_NEAR_DEPTH;
}

static uint32_t deep_index(const Cpu *cpu, const Microinstruction *ins)
{
    return (ins->deep & DEEP_FROM_OPERAND) ? cpu->fetch.operand : ins->a;
}

/* Called after stack_deep_bad has passed, so an operand depth is at most STACK_NEAR_DEPTH. */
uint32_t stack_deep_need(const Cpu *cpu, const Microinstruction *ins)
{
    return (ins->deep & DEEP_FROM_OPERAND) ? cpu->fetch.operand + 1u : 0u;
}

uint32_t stack_deep_read(const Cpu *cpu, const Microinstruction *ins)
{
    return cpu->stack.entries[stack_slot(&cpu->stack, deep_index(cpu, ins))];
}

/* XCHG stores the old TOS at the depth, then the result in TOS, so XCHG at depth 0 keeps it. */
void stack_deep_apply(Cpu *cpu, const Microinstruction *ins, uint32_t value)
{
    StackState *stack = &cpu->stack;
    uint32_t index = stack_slot(stack, deep_index(cpu, ins));
    if (ins->deep & DEEP_WRITES) {
        stack->entries[index] = value;
    } else if (ins->deep & DEEP_EXCHANGES) {
        stack->entries[index] = stack->entries[stack_slot(stack, 0)];
        stack->entries[stack_slot(stack, 0)] = value;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
