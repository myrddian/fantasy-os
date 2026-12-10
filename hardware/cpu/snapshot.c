/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot.h"

#include "snapshot_list.h"
#include "snapshot_list_check.h"
#include <stddef.h>

_Static_assert(SW_V8_END == CONS32_CPU_SNAPSHOT_WORDS, "snapshot layout fills the block");
_Static_assert(SW_SCALARS_END <= SW_STACK, "scalars precede the stack buffer");

#define NOT_U32 SIZE_MAX

/* The 32-bit scalar words by index. Other words are NOT_U32. */
#define SLOT(field) offsetof(Cpu, field)
static const size_t scalar_offsets[SW_SCALARS_END] = {
    [SW_PHASE] = SLOT(exec.phase),
    [SW_PC] = SLOT(exec.pc),
    [SW_FLAGS] = SLOT(exec.flags),
    [SW_FAULT] = SLOT(exec.fault),
    [SW_A_OPERAND] = SLOT(exec.a_operand),
    [SW_M_OPERAND] = SLOT(exec.m_operand),
    [SW_DISPATCH_INDEX] = SLOT(exec.dispatch_index),
    [SW_MIR] = NOT_U32,
    [SW_MIR_VALID] = NOT_U32,
    [SW_CLOCKS] = NOT_U32,
    [SW_RETURN_DEPTH] = SLOT(exec.return_depth),
    [SW_NPC] = SLOT(fetch.npc),
    [SW_IR] = SLOT(fetch.ir),
    [SW_IR_ADDRESS] = SLOT(fetch.ir_address),
    [SW_NATIVE_MODE] = SLOT(fetch.native_mode),
    [SW_QUEUED] = SLOT(fetch.queued),
    [SW_WAITING] = SLOT(fetch.waiting),
    [SW_NATIVE_COUNT] = NOT_U32,
    [SW_QUEUE_WORD0] = SLOT(fetch.words[0]),
    [SW_QUEUE_WORD1] = SLOT(fetch.words[1]),
    [SW_POISONED0] = SLOT(fetch.poisoned[0]),
    [SW_POISONED1] = SLOT(fetch.poisoned[1]),
    [SW_DSP] = SLOT(stack.dsp),
    [SW_RSP] = SLOT(stack.rsp),
    [SW_DS_LIMIT] = SLOT(stack.ds_limit),
    [SW_DS_BASE] = SLOT(stack.ds_base),
    [SW_RS_LIMIT] = SLOT(stack.rs_limit),
    [SW_RS_BASE] = SLOT(stack.rs_base),
    [SW_BUFFERED] = SLOT(stack.count),
    [SW_WRITE_BACK] = SLOT(stack.write_back),
    [SW_WRITE_BACK_FLOOR] = SLOT(stack.write_back_floor),
    [SW_BUS_COMMAND] = SLOT(bus.command),
    [SW_BUS_ADDRESS] = SLOT(bus.address),
    [SW_BUS_DATA] = SLOT(bus.data),
    [SW_BUS_LANES] = SLOT(bus.lanes),
    [SW_BUS_WAITED] = SLOT(bus.waited),
    [SW_BUS_PURPOSE] = SLOT(bus.purpose),
    [SW_IE] = SLOT(exec.ie),
    [SW_IRQ] = SLOT(exec.irq),
    [SW_FAULT_ADDRESS] = SLOT(exec.fault_address),
    [SW_FAULT_VECTOR] = SLOT(exec.fault_vector),
    [SW_PROFILE] = NOT_U32,
    [SW_FAULT_COUNT] = SLOT(exec.fault_count),
    [SW_FAULT_FIRST] = SLOT(exec.fault_first),
    [SW_FAULT_KIND] = SLOT(exec.fault_kind),
    [SW_FAULT_CONTROL] = SLOT(exec.fault_control),
    [SW_FAULT_REPLY] = SLOT(exec.fault_reply),
    [SW_FAULT_CAUSE] = SLOT(exec.fault_cause),
    [SW_CLOCK_HIGH_LATCH] = SLOT(exec.clock_high_latch),
    [SW_NATIVE_OPERAND] = SLOT(fetch.operand),
    [SW_NATIVE_OPERAND_VALID] = SLOT(fetch.operand_valid),
    [SW_NATIVE_LENGTH] = SLOT(fetch.length),
    [SW_FAULT_PC] = SLOT(exec.fault_pc),
};

static uint64_t scalar_value(const Cpu *cpu, uint32_t index)
{
    switch (index) {
    case SW_MIR: return cpu->exec.mir;
    case SW_MIR_VALID: return cpu->exec.mir_valid;
    case SW_CLOCKS: return cpu->exec.clocks;
    case SW_NATIVE_COUNT: return cpu->fetch.native_count;
    case SW_PROFILE: return CONS32_BUS_PROFILE_V5_1;
    default: return *(const uint32_t *)((const char *)cpu + scalar_offsets[index]);
    }
}

/* A snapshot lists stack words from TOS. Each side of the ring boundary is contiguous. */
static void save_stack(const StackState *stack, uint64_t *words)
{
    uint32_t top = stack_slot(stack, 0);
    uint32_t first = CONS32_STACK_BUFFER_WORDS - top;
    for (uint32_t i = 0; i < first; i++) {
        words[i] = stack->entries[top + i];
    }
    for (uint32_t i = 0; i < top; i++) {
        words[first + i] = stack->entries[i];
    }
}

static void load_stack(StackState *stack, const uint64_t *words)
{
    uint32_t top = stack_slot(stack, 0);
    uint32_t first = CONS32_STACK_BUFFER_WORDS - top;
    for (uint32_t i = 0; i < first; i++) {
        stack->entries[top + i] = (uint32_t)words[i];
    }
    for (uint32_t i = 0; i < top; i++) {
        stack->entries[i] = (uint32_t)words[first + i];
    }
}

void cons32_cpu_save(const void *state, uint64_t *words)
{
    const Cpu *cpu = state;
    for (uint32_t i = 0; i < CONS32_CPU_SNAPSHOT_WORDS; i++) {
        words[i] = 0;
    }
    for (uint32_t i = 0; i < SW_SCALARS_END; i++) {
        words[i] = scalar_value(cpu, i);
    }
    save_stack(&cpu->stack, words + SW_STACK);
    for (uint32_t i = 0; i < CONS32_A_WORDS; i++) {
        words[SW_A + i] = cpu->exec.a[i];
    }
    for (uint32_t i = 0; i < CONS32_M_WORDS; i++) {
        words[SW_M + i] = cpu->exec.m[i];
    }
    for (uint32_t i = 0; i < CONS32_RETURN_WORDS; i++) {
        words[SW_RETURNS + i] = cpu->exec.returns[i];
    }
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        words[SW_DISPATCH + i] = cpu->dispatch[i];
    }
    for (uint32_t i = 0; i < CONS32_CONTROL_WORDS; i++) {
        words[SW_CONTROL + i] = cpu->control[i];
    }
    snapshot_list_save(cpu, words + SW_END);
    snapshot_contract_save(cpu, words);
}

static bool fits_32(const uint64_t *words, uint32_t first, uint32_t count)
{
    uint64_t any = 0;
    for (uint32_t i = 0; i < count; i++) {
        any |= words[first + i];
    }
    return (any >> 32) == 0;
}

/* Every field fits its C type, so the conversions in assemble() lose nothing. */
static bool fields_fit(const uint64_t *words)
{
    for (uint32_t i = 0; i < SW_SCALARS_END; i++) {
        if (scalar_offsets[i] != NOT_U32 && !fits_32(words, i, 1)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < CONS32_RETURN_WORDS; i++) {
        if (words[SW_RETURNS + i] >= CONS32_CONTROL_WORDS) {
            return false;
        }
    }
    return words[SW_MIR_VALID] <= 1 && words[SW_IE] <= 1 && words[SW_IRQ] <= 1 &&
           words[SW_FAULT_VECTOR] <= 1 &&
           fits_32(words, SW_STACK, CONS32_STACK_BUFFER_WORDS) &&
           fits_32(words, SW_A, CONS32_A_WORDS) && fits_32(words, SW_M, CONS32_M_WORDS);
}

/*
 * The words a reset CPU holds: the scalars and the on-chip arrays are all zero, except the IRQ
 * sample, which the host may set before the first edge. It has made no edge, so REFRESH_AGE is
 * zero too.
 */
static bool reset_state(const uint64_t *words)
{
    uint64_t any = 0;
    for (uint32_t i = 0; i < SW_DISPATCH; i++) {
        if (i != SW_IRQ && i != SW_PROFILE && i != SW_FAULT_CONTROL) {
            any |= words[i];
        }
    }
    return any == 0 && words[SW_FAULT_CONTROL] == words[SW_PROFILE] && words[SW_REFRESH_AGE] == 0;
}

static bool reserved_zero(const uint64_t *words)
{
    uint64_t any = 0;
    for (uint32_t i = SW_SCALARS_END; i < SW_STACK; i++) {
        any |= words[i];
    }
    for (uint64_t i = words[SW_BUFFERED]; i < CONS32_STACK_BUFFER_WORDS; i++) {
        any |= words[SW_STACK + i];
    }
    return any == 0;
}

static bool valid_cause(uint64_t kind)
{
    uint64_t reason = kind & ~CONS32_FAULT_WRITE;
    return kind == 0 || (reason >= CONS32_REFUSAL_DIRECTION && reason <= CONS32_REFUSAL_SEALED);
}

static bool profile_fields_valid(const uint64_t *words)
{
    return words[SW_PROFILE] == CONS32_BUS_PROFILE_V5_1 && words[SW_FAULT_CONTROL] <= 1 &&
           valid_cause(words[SW_FAULT_REPLY]) && valid_cause(words[SW_FAULT_CAUSE]);
}

/* Validate each store entry while rebuilding the decoded control store. */
static bool assemble_stores(Cpu *cpu, const uint64_t *words)
{
    for (uint32_t i = 0; i < CONS32_CONTROL_WORDS; i++) {
        uint64_t word = words[SW_CONTROL + i];
        if (!cons32_decode(word, &cpu->decoded_control[i])) {
            return false;
        }
        cpu->control[i] = word;
    }
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        if (words[SW_DISPATCH + i] > CONS32_DISPATCH_UNSET) {
            return false;
        }
        cpu->dispatch[i] = (uint16_t)words[SW_DISPATCH + i];
    }
    return true;
}

static void assemble(Cpu *cpu, const uint64_t *words)
{
    *cpu = (Cpu){0};
    for (uint32_t i = 0; i < SW_SCALARS_END; i++) {
        if (scalar_offsets[i] != NOT_U32) {
            *(uint32_t *)((char *)cpu + scalar_offsets[i]) = (uint32_t)words[i];
        }
    }
    cpu->exec.mir = words[SW_MIR];
    cpu->exec.mir_valid = words[SW_MIR_VALID] &&
                         cons32_decode(cpu->exec.mir, &cpu->exec.decoded);
    cpu->exec.clocks = words[SW_CLOCKS];
    cpu->fetch.native_count = words[SW_NATIVE_COUNT];
    load_stack(&cpu->stack, words + SW_STACK);
    for (uint32_t i = 0; i < CONS32_A_WORDS; i++) {
        cpu->exec.a[i] = (uint32_t)words[SW_A + i];
    }
    for (uint32_t i = 0; i < CONS32_M_WORDS; i++) {
        cpu->exec.m[i] = (uint32_t)words[SW_M + i];
    }
    for (uint32_t i = 0; i < CONS32_RETURN_WORDS; i++) {
        cpu->exec.returns[i] = (uint16_t)words[SW_RETURNS + i];
    }
}

/*
 * Everything is checked before the target changes. A CPU in Fetch that is not waiting is the
 * reset state, or the first edge would not have left Fetch. arrived is not stored: the next edge
 * clears it before use. The bus contract comes from the block (ruling H2), and the host-only
 * idle and refresh counters start from zero.
 */
uint32_t cons32_cpu_restore(void *state, const uint64_t *words)
{
    Cpu candidate;
    if (!fields_fit(words) || !profile_fields_valid(words) || !reserved_zero(words)) {
        return 0;
    }
    bool reset = words[SW_PHASE] == CONS32_FETCH && words[SW_WAITING] == 0;
    assemble(&candidate, words);
    if (!snapshot_list_load(&candidate, words + SW_END) || !snapshot_list_cpu_valid(&candidate) ||
        !snapshot_contract_load(&candidate, words) ||
        !assemble_stores(&candidate, words) ||
        (reset ? !reset_state(words) : !snapshot_consistent(&candidate))) {
        return 0;
    }
    *(Cpu *)state = candidate;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
