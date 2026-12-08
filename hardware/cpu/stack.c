/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack.h"
#include "bus_unit.h"
#include <string.h>

#define WORD_BYTES UINT32_C(4)
#define FULL_LANES UINT32_C(0xf)

static uint32_t depth(const StackState *stack)
{
    return (stack->ds_base - stack->dsp) / WORD_BYTES;
}

static uint32_t home(const StackState *stack, uint32_t index)
{
    return stack->dsp + WORD_BYTES * index;
}

static uint32_t source_need(uint32_t tos, uint32_t nos, uint32_t source)
{
    return source == tos ? 1u : source == nos ? 2u : 0u;
}

/* Entries read as operands: TOS needs depth 1 and NOS depth 2. */
static uint32_t read_need(const Microinstruction *ins)
{
    uint32_t l = source_need(L_TOS, L_NOS, ins->l);
    uint32_t m = source_need(M_TOS, M_NOS, ins->m);
    return l > m ? l : m;
}

static uint32_t popped(const Microinstruction *ins)
{
    return ins->stack == STACK_POP ? 1u : ins->stack == STACK_POP2 ? 2u : 0u;
}

static uint32_t pushed(const Microinstruction *ins)
{
    return ins->stack == STACK_PUSH ? 1u : 0u;
}

/* The depth after step 3 that a TOS (1) or NOS (2) destination writes, or 0. */
static uint32_t written(const Microinstruction *ins)
{
    if (ins->dest_kind != DEST_M_SPACE) {
        return 0;
    }
    return source_need(DEST_TOS, DEST_NOS, ins->dest);
}

/*
 * Reads and pops require existing entries. A destination also needs room after the stack
 * operation. A NOS write without PUSH needs the entry that becomes TOS on chip.
 */
void stack_decode(Microinstruction *ins)
{
    uint32_t read = read_need(ins);
    uint32_t pop = popped(ins);
    uint32_t push = pushed(ins);
    uint32_t write = written(ins);
    uint32_t used = read > pop ? read : pop;
    uint32_t write_depth = write + pop - (write > 0 ? push : 0);
    ins->stack_depth = (uint8_t)(used > write_depth ? used : write_depth);

    uint32_t above_write = write == 2 && !push ? pop + 1 : 0;
    ins->stack_buffer_depth = (uint8_t)(used > above_write ? used : above_write);
    stack_deep_decode(ins);
}

/* The static requirements, raised by an operand depth (ADR 0033). */
static uint32_t logical_need(const Cpu *cpu, const Microinstruction *ins)
{
    uint32_t deep = stack_deep_need(cpu, ins);
    return deep > ins->stack_depth ? deep : ins->stack_depth;
}

static uint32_t buffer_need(const Cpu *cpu, const Microinstruction *ins)
{
    uint32_t deep = stack_deep_need(cpu, ins);
    return deep > ins->stack_buffer_depth ? deep : ins->stack_buffer_depth;
}

static bool needs_spill(const StackState *stack, const Microinstruction *ins)
{
    return pushed(ins) && stack->count == CONS32_STACK_BUFFER_WORDS;
}

uint32_t stack_vector(const Cpu *cpu, const Microinstruction *ins)
{
    const StackState *stack = &cpu->stack;
    if (depth(stack) < logical_need(cpu, ins)) {
        return 1;
    }
    if (pushed(ins) && stack->dsp == stack->ds_limit) {
        return 2;
    }
    return 0;
}

bool stack_ready(const Cpu *cpu, const Microinstruction *ins)
{
    return cpu->stack.count >= buffer_need(cpu, ins) && !needs_spill(&cpu->stack, ins);
}

static void spill_deepest(Cpu *cpu)
{
    const StackState *stack = &cpu->stack;
    uint32_t deepest = stack->count - 1;
    bus_latch(cpu, BUS_SPILL, CONS32_BUS_WRITE, home(stack, deepest),
              stack->entries[stack_slot(stack, deepest)], FULL_LANES);
}

void stack_request(Cpu *cpu, const Microinstruction *ins)
{
    const StackState *stack = &cpu->stack;
    if (stack->count < buffer_need(cpu, ins)) {
        bus_latch(cpu, BUS_FILL, CONS32_BUS_READ, home(stack, stack->count), 0, FULL_LANES);
    } else if (needs_spill(stack, ins)) {
        spill_deepest(cpu);
    }
}

bool stack_writing_back(const Cpu *cpu)
{
    return cpu->stack.write_back == WRITE_BACK_ACTIVE;
}

/* The write-back is done once the spill of the entry at its floor is latched. */
void stack_continue_write_back(Cpu *cpu)
{
    StackState *stack = &cpu->stack;
    if (stack->count - 1 == stack->write_back_floor) {
        stack->write_back = WRITE_BACK_DONE;
    }
    spill_deepest(cpu);
}

bool stack_write_back(Cpu *cpu, uint32_t address)
{
    StackState *stack = &cpu->stack;
    if (stack->write_back != WRITE_BACK_PENDING) {
        return false;
    }
    uint32_t word = address & ~UINT32_C(3);
    /* The entry containing the first byte is the shallowest overlap. An unaligned TOS
     * can also start inside this word. Both differences wrap with the guest address bus. */
    uint32_t shallowest = stack->dsp - word < WORD_BYTES ? 0 : (word - stack->dsp) / WORD_BYTES;
    if (shallowest >= stack->count) {
        stack->write_back = WRITE_BACK_DONE;
        return false;
    }
    /* Entries j..k leave deepest first. The range is fixed here, so fills cannot extend it. */
    stack->write_back = WRITE_BACK_ACTIVE;
    stack->write_back_floor = shallowest;
    stack_continue_write_back(cpu);
    return true;
}

void stack_settle(Cpu *cpu, uint32_t purpose, uint32_t data)
{
    StackState *stack = &cpu->stack;
    if (purpose == BUS_FILL && stack->count < CONS32_STACK_BUFFER_WORDS) {
        stack->entries[stack_slot(stack, stack->count)] = data;
        stack->count++;
    } else if (purpose == BUS_SPILL && stack->count > 0) {
        stack->count--;
        stack->entries[stack_slot(stack, stack->count)] = 0;
    }
}

uint32_t stack_read(const Cpu *cpu, uint32_t depth_of_entry)
{
    return cpu->stack.entries[stack_slot(&cpu->stack, depth_of_entry - 1)];
}

static void discard(StackState *stack)
{
    memset(stack->entries, 0, sizeof stack->entries);
    stack->count = 0;
}

static void apply_operation(StackState *stack, const Microinstruction *ins)
{
    if (pushed(ins)) {
        stack->dsp -= WORD_BYTES;
        stack->entries[stack_slot(stack, 0)] = 0;
        stack->count++;
    } else if (popped(ins)) {
        uint32_t pop = popped(ins);
        stack->entries[stack_slot(stack, 0)] = 0;
        if (pop == 2) {
            stack->entries[stack_slot(stack, 1)] = 0;
        }
        stack->count -= pop;
        stack->dsp += WORD_BYTES * pop;
    }
}

void stack_reset_write_back(Cpu *cpu)
{
    cpu->stack.write_back = WRITE_BACK_PENDING;
    cpu->stack.write_back_floor = 0;
}

void stack_apply(Cpu *cpu, const Microinstruction *ins, uint32_t value)
{
    StackState *stack = &cpu->stack;
    stack_reset_write_back(cpu);
    if (ins->deep & (DEEP_WRITES | DEEP_EXCHANGES)) {
        stack_deep_apply(cpu, ins, value);
    }
    apply_operation(stack, ins);
    if (ins->dest_kind != DEST_M_SPACE) {
        return;
    }
    switch (ins->dest) {
    case DEST_TOS:
    case DEST_NOS: {
        uint32_t index = ins->dest - DEST_TOS;
        stack->entries[stack_slot(stack, index)] = value;
        if (stack->count <= index) {
            stack->count = index + 1;
        }
        break;
    }
    case DEST_DSP:
        discard(stack);
        stack->dsp = value;
        break;
    case DEST_DS_BASE:
        discard(stack);
        stack->ds_base = value;
        break;
    case DEST_DS_LIMIT: stack->ds_limit = value; break;
    default: break;
    }
}

void stack_snoop_write(Cpu *cpu, uint32_t address, uint32_t data, uint32_t lanes)
{
    StackState *stack = &cpu->stack;
    uint32_t offset = address - stack->dsp;
    if (offset % WORD_BYTES != 0 || offset / WORD_BYTES >= stack->count) {
        return;
    }
    uint32_t mask = 0;
    for (uint32_t lane = 0; lane < 4; lane++) {
        if (lanes & (UINT32_C(1) << lane)) {
            mask |= UINT32_C(0xff) << (8 * lane);
        }
    }
    uint32_t slot = stack_slot(stack, offset / WORD_BYTES);
    stack->entries[slot] = (stack->entries[slot] & ~mask) | (data & mask);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
