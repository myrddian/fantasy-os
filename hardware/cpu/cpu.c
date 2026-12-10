/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_state.h"

#include "bus_idle.h"
#include "fetch.h"

uint32_t cons32_cpu_abi_version(void)
{
    return CONS32_ABI_VERSION;
}
uint32_t cons32_cpu_size(void)
{
    return (uint32_t)sizeof(Cpu);
}
uint32_t cons32_cpu_alignment(void)
{
    return (uint32_t)_Alignof(Cpu);
}

void cons32_cpu_init(void *state)
{
    Cpu *cpu = state;
    Microinstruction halt = {0};
    (void)cons32_decode(MICRO_HALT_WORD, &halt);
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        cpu->control[address] = MICRO_HALT_WORD;
        cpu->decoded_control[address] = halt;
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        cpu->dispatch[address] = CONS32_DISPATCH_UNSET;
    }
    cpu->bus_contract_9 = false;
    cons32_cpu_reset(cpu);
}

uint32_t cons32_cpu_configure(void *state, uint32_t bus_contract)
{
    Cpu *cpu = state;
    if (bus_contract != 8 && bus_contract != 9) {
        return 0;
    }
    bool contract_9 = bus_contract == 9;
    /* REFRESH_AGE is 0 under contract 8 and starts from 0 under a new contract 9. */
    if (contract_9 != cpu->bus_contract_9) {
        cpu->refresh_age = 0;
    }
    cpu->bus_contract_9 = contract_9;
    return 1;
}

void cons32_cpu_reset(void *state)
{
    Cpu *cpu = state;
    cpu->exec = (ExecutionState){.phase = CONS32_FETCH, .fault_control = 1};
    cpu->stack = (StackState){0};
    cpu->fetch = (FetchState){0};
    cpu->bus = (BusState){0};
    cpu->idle = (BusIdleCounters){0};
    cpu->list = (ListEngine){0};
    cpu->list_bus = (ListBus){0};
    cpu->refresh_age = 0;
    cpu->refresh_edges = 0;
    cpu->refresh_stall_edges = 0;
    cpu->refresh_forcing = false;
    cpu->refresh_denied = false;
}

uint32_t cons32_cpu_load_program_profile(void *state, const uint64_t *control,
                                        const uint16_t *dispatch, uint32_t profile)
{
    Cpu *cpu = state;
    Microinstruction decoded;
    if (profile != CONS32_BUS_PROFILE_V5_1) {
        return 0;
    }
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        if (!cons32_decode(control[address], &decoded)) {
            return 0;
        }
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        if (dispatch[address] > CONS32_DISPATCH_UNSET) {
            return 0;
        }
    }
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        cpu->control[address] = control[address];
        (void)cons32_decode(control[address], &cpu->decoded_control[address]);
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        cpu->dispatch[address] = dispatch[address];
    }
    cons32_cpu_reset(cpu);
    return 1;
}

uint32_t cons32_cpu_load_program(void *state, const uint64_t *control, const uint16_t *dispatch)
{
    return cons32_cpu_load_program_profile(state, control, dispatch, CONS32_BUS_PROFILE_V5_1);
}

/* Stores change only in Fetch with no NATIVE wait, Halted or Faulted. */
static bool can_write_store(const Cpu *cpu)
{
    uint32_t phase = cpu->exec.phase;
    return (phase == CONS32_FETCH && !cpu->fetch.waiting) || phase == CONS32_HALTED ||
           phase == CONS32_FAULTED;
}

uint32_t cons32_cpu_write_control(void *state, uint32_t address, uint64_t word)
{
    Cpu *cpu = state;
    Microinstruction decoded;
    if (address >= CONS32_CONTROL_WORDS || !can_write_store(cpu) ||
        !cons32_decode(word, &decoded)) {
        return 0;
    }
    cpu->control[address] = word;
    cpu->decoded_control[address] = decoded;
    return 1;
}

uint32_t cons32_cpu_write_dispatch(void *state, uint32_t address, uint32_t target)
{
    Cpu *cpu = state;
    if (address >= CONS32_DISPATCH_WORDS || target > CONS32_DISPATCH_UNSET ||
        !can_write_store(cpu)) {
        return 0;
    }
    cpu->dispatch[address] = (uint16_t)target;
    return 1;
}

uint64_t cons32_cpu_read_control(const void *state, uint32_t address)
{
    const Cpu *cpu = state;
    return address < CONS32_CONTROL_WORDS ? cpu->control[address] : 0;
}

uint32_t cons32_cpu_read_dispatch(const void *state, uint32_t address)
{
    const Cpu *cpu = state;
    return address < CONS32_DISPATCH_WORDS ? cpu->dispatch[address] : 0;
}

uint32_t cons32_cpu_read_scratch(const void *state, uint32_t bank, uint32_t address)
{
    const Cpu *cpu = state;
    if (bank == CONS32_A && address < CONS32_A_WORDS) {
        return cpu->exec.a[address];
    }
    if (bank == CONS32_M && address < CONS32_M_WORDS) {
        return cpu->exec.m[address];
    }
    return 0;
}

static uint32_t stack_entry(const Cpu *cpu, uint32_t index)
{
    return index < cpu->stack.count ? cpu->stack.entries[stack_slot(&cpu->stack, index)] : 0;
}

uint64_t cons32_cpu_observe(const void *state, uint32_t signal)
{
    const Cpu *cpu = state;
    const ExecutionState *exec = &cpu->exec;
    switch (signal) {
    case CONS32_MICRO_PC: return exec->pc;
    case CONS32_PHASE: return exec->phase;
    case CONS32_FLAGS: return exec->flags;
    case CONS32_CLOCKS: return exec->clocks;
    case CONS32_FAULT: return exec->fault;
    case CONS32_INSTRUCTION: return exec->mir;
    case CONS32_A_OPERAND: return exec->a_operand;
    case CONS32_M_OPERAND: return exec->m_operand;
    case CONS32_DISPATCH_INDEX: return exec->dispatch_index;
    case CONS32_RETURN_DEPTH: return exec->return_depth;
    case CONS32_NPC: return cpu->fetch.npc;
    case CONS32_IR: return cpu->fetch.ir;
    case CONS32_DSP: return cpu->stack.dsp;
    case CONS32_RSP: return cpu->stack.rsp;
    case CONS32_TOS: return stack_entry(cpu, 0);
    case CONS32_NOS: return stack_entry(cpu, 1);
    case CONS32_BUFFERED: return cpu->stack.count;
    case CONS32_PREFETCHED: return cpu->fetch.queued;
    case CONS32_NATIVE_MODE: return cpu->fetch.native_mode;
    case CONS32_NATIVE_COUNT: return cpu->fetch.native_count;
    case CONS32_DS_LIMIT: return cpu->stack.ds_limit;
    case CONS32_DS_BASE: return cpu->stack.ds_base;
    case CONS32_RS_LIMIT: return cpu->stack.rs_limit;
    case CONS32_RS_BASE: return cpu->stack.rs_base;
    case CONS32_IR_ADDRESS: return cpu->fetch.ir_address;
    case CONS32_IE: return exec->ie;
    case CONS32_IRQ: return exec->irq;
    case CONS32_FAULT_ADDRESS: return exec->fault_address;
    case CONS32_FAULT_VECTOR: return exec->fault_vector;
    case CONS32_BUS_PROFILE: return CONS32_BUS_PROFILE_V5_1;
    case CONS32_FAULT_COUNT: return exec->fault_count;
    case CONS32_FAULT_FIRST: return exec->fault_first;
    case CONS32_FAULT_KIND: return exec->fault_kind;
    case CONS32_FAULT_CONTROL: return exec->fault_control;
    case CONS32_FAULT_REPLY: return exec->fault_reply;
    case CONS32_FAULT_CAUSE: return exec->fault_cause;
    case CONS32_CLOCK_HIGH_LATCH: return exec->clock_high_latch;
    case CONS32_NATIVE_LENGTH: return cpu->fetch.length;
    case CONS32_NATIVE_OPERAND: return cpu->fetch.operand;
    case CONS32_NATIVE_OPERAND_VALID: return cpu->fetch.operand_valid;
    case CONS32_FAULT_PC: return exec->fault_pc;
    case CONS32_IDLE_EDGES: return cpu->idle.prefetch + cpu->idle.empty;
    case CONS32_IDLE_PREFETCH_EDGES: return cpu->idle.prefetch;
    case CONS32_IDLE_EMPTY_EDGES: return cpu->idle.empty;
    case CONS32_BUS_CONTRACT: return cpu->bus_contract_9 ? 9 : 8;
    case CONS32_REFRESH_AGE: return cpu->refresh_age;
    case CONS32_REFRESH_EDGES: return cpu->refresh_edges;
    case CONS32_REFRESH_STALL_EDGES: return cpu->refresh_stall_edges;
    default: return 0;
    }
}

uint32_t cons32_cpu_tick_bus(void *state, uint64_t response)
{
    return bus_idle_edge(state, response);
}

void cons32_cpu_set_irq(void *state, uint32_t level)
{
    Cpu *cpu = state;
    cpu->exec.irq = level != 0;
}

uint32_t cons32_cpu_tick(void *state)
{
    return cons32_cpu_tick_bus(state, CONS32_BUS_READY | CONS32_BUS_ERROR);
}

bool cons32_cpu_stack_buffer(const void *state, uint32_t index, uint32_t *value)
{
    const Cpu *cpu = state;
    *value = stack_entry(cpu, index);
    return index < cpu->stack.count;
}

void cons32_cpu_snoop_ram_write(void *state, uint32_t address, uint32_t length)
{
    Cpu *cpu = state;
    fetch_snoop_write(cpu, address, length);
    if (cpu->exec.phase == CONS32_BUS_WAIT && cpu->bus.command == CONS32_BUS_IDLE) {
        cpu->exec.phase = CONS32_EXECUTE;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
