/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot.h"

#include "fetch.h"
#include "native_decode.h"

#define WORD_BYTES UINT32_C(4)
#define FULL_LANES UINT32_C(0xf)
#define LAST_DISPATCH UINT32_C(1023)

static bool zero_tail(const uint32_t *values, uint32_t from, uint32_t count)
{
    for (uint32_t i = from; i < count; i++) {
        if (values[i] != 0) {
            return false;
        }
    }
    return true;
}

static bool uses_own_bus(const Microinstruction *ins)
{
    return ins->mem != MEM_NONE || ins->m == M_RPOP ||
           (ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_RPUSH);
}

/* The micro-PC, flags, fault, MIR and sequencer registers. */
static bool execution_consistent(const Cpu *cpu)
{
    const ExecutionState *exec = &cpu->exec;
    uint32_t phase = exec->phase;
    bool known = phase == CONS32_FETCH || phase == CONS32_EXECUTE || phase == CONS32_HALTED ||
                 phase == CONS32_FAULTED || phase == CONS32_BUS_WAIT ||
                 phase == CONS32_INTERRUPT_WAIT;
    bool faulted = phase == CONS32_FAULTED;
    if (!known || exec->flags > (CONS32_ZERO | CONS32_NEGATIVE | CONS32_CARRY) ||
        (faulted ? exec->fault < CONS32_BAD_INSTRUCTION || exec->fault > CONS32_MICRO_TRAP
                 : exec->fault != CONS32_NO_FAULT)) {
        return false;
    }
    if (exec->pc >= CONS32_CONTROL_WORDS || exec->return_depth > CONS32_RETURN_WORDS ||
        exec->dispatch_index > LAST_DISPATCH || !exec->mir_valid) {
        return false;
    }
    /* A MIR is loaded from the store, and the store is writable only outside Execute. */
    if ((phase == CONS32_EXECUTE || phase == CONS32_BUS_WAIT || phase == CONS32_INTERRUPT_WAIT) &&
        exec->mir != cpu->control[exec->pc]) {
        return false;
    }
    if (phase == CONS32_HALTED && exec->mir != MICRO_HALT_WORD) {
        return false;
    }
    return !cpu->fetch.waiting || exec->decoded.seq == SEQ_NATIVE;
}

static bool interrupt_wait_consistent(const Cpu *cpu)
{
    if (cpu->exec.phase != CONS32_INTERRUPT_WAIT) {
        return true;
    }
    return cpu->exec.mir == MICRO_WAIT_IRQ_WORD && cpu->exec.ie && cpu->fetch.native_mode &&
           cpu->fetch.queued == 0 && cpu->bus.command == CONS32_BUS_IDLE &&
           cpu->stack.write_back == WRITE_BACK_PENDING;
}

static bool stack_consistent(const StackState *stack)
{
    if (stack->count > CONS32_STACK_BUFFER_WORDS || stack->write_back > WRITE_BACK_DONE ||
        stack->write_back_floor > CONS32_STACK_BUFFER_WORDS) {
        return false;
    }
    if (stack->write_back == WRITE_BACK_PENDING) {
        return stack->write_back_floor == 0;
    }
    return stack->write_back != WRITE_BACK_ACTIVE || stack->write_back_floor < stack->count;
}

static bool queue_consistent(const FetchState *fetch)
{
    if (fetch->queued > CONS32_PREFETCH_WORDS || fetch->native_mode > 1 || fetch->waiting > 1 ||
        !zero_tail(fetch->words, fetch->queued, CONS32_PREFETCH_WORDS) ||
        !zero_tail(fetch->poisoned, fetch->queued, CONS32_PREFETCH_WORDS)) {
        return false;
    }
    for (uint32_t i = 0; i < fetch->queued; i++) {
        if (fetch->poisoned[i] > 1 || (fetch->poisoned[i] && fetch->words[i] != 0)) {
            return false;
        }
    }
    return (fetch->native_mode && (fetch->npc & 1u) == 0) || fetch->queued == 0;
}

static bool admission_consistent(const Cpu *cpu)
{
    const FetchState *fetch = &cpu->fetch;
    bool operand_opcode = native_operand_opcode(fetch->ir);
    bool live_handler = cpu->exec.phase == CONS32_EXECUTE || cpu->exec.phase == CONS32_BUS_WAIT;

    if (fetch->operand_valid > 1 || (!fetch->operand_valid && fetch->operand != 0) ||
        (fetch->operand_valid && (!operand_opcode || !live_handler))) {
        return false;
    }
    if (fetch->length == 0) {
        return fetch->native_count == 0 && fetch->ir == 0 && fetch->ir_address == 0 &&
               !fetch->operand_valid;
    }
    return fetch->native_mode && fetch->ir <= NATIVE_LAST_OPCODE && (fetch->ir_address & 1u) == 0 &&
           (fetch->length == NATIVE_SLOT_BYTES ||
            (fetch->length == NATIVE_LONG_BYTES && operand_opcode));
}

static bool lanes_match(const Microinstruction *ins, const BusState *bus)
{
    uint32_t byte_lane = bus->lanes & (bus->lanes - 1u);
    switch (ins->mem) {
    case MEM_LOAD: return bus->command == CONS32_BUS_READ && bus->lanes == FULL_LANES;
    case MEM_STORE: return bus->command == CONS32_BUS_WRITE && bus->lanes == FULL_LANES;
    case MEM_LOADB:
        return bus->command == CONS32_BUS_READ && bus->lanes == FULL_LANES &&
               (bus->address & 3u) == 0;
    case MEM_STOREB: {
        uint32_t lane = bus->lanes == 1 ? 0 : bus->lanes == 2 ? 1 : bus->lanes == 4 ? 2 : 3;
        return bus->command == CONS32_BUS_WRITE && byte_lane == 0 && bus->lanes != 0 &&
               (bus->address & 3u) == 0 && (bus->data & ~(UINT32_C(0xff) << (8u * lane))) == 0;
    }
    default: return false;
    }
}

/* The transaction the MIR's own MEM, RPOP or RPUSH latches. */
static bool own_consistent(const Cpu *cpu)
{
    const Microinstruction *ins = &cpu->exec.decoded;
    const BusState *bus = &cpu->bus;
    uint32_t phase = cpu->exec.phase;
    if ((phase != CONS32_EXECUTE && phase != CONS32_BUS_WAIT) || !uses_own_bus(ins)) {
        return false;
    }
    if (ins->mem != MEM_NONE) {
        return lanes_match(ins, bus);
    }
    if (ins->m == M_RPOP) {
        return bus->command == CONS32_BUS_READ && bus->address == cpu->stack.rsp && bus->data == 0;
    }
    return bus->command == CONS32_BUS_WRITE && bus->address == cpu->stack.rsp - WORD_BYTES;
}

static bool stack_transfer_consistent(const Cpu *cpu)
{
    const StackState *stack = &cpu->stack;
    const BusState *bus = &cpu->bus;
    uint32_t phase = cpu->exec.phase;
    if (phase != CONS32_EXECUTE && phase != CONS32_BUS_WAIT) {
        return false;
    }
    if (bus->purpose == BUS_FILL) {
        return stack->count < CONS32_STACK_BUFFER_WORDS && bus->command == CONS32_BUS_READ &&
               bus->address == stack->dsp + WORD_BYTES * stack->count;
    }
    return stack->count > 0 && bus->command == CONS32_BUS_WRITE &&
           bus->address == stack->dsp + WORD_BYTES * (stack->count - 1) &&
           bus->data == stack->entries[stack_slot(stack, stack->count - 1)];
}

static bool prefetch_consistent(const Cpu *cpu)
{
    const FetchState *fetch = &cpu->fetch;
    return fetch->native_mode && (fetch->npc & 1u) == 0 && fetch->queued < CONS32_PREFETCH_WORDS &&
           cpu->bus.command == CONS32_BUS_READ &&
           cpu->bus.address == fetch_word_address(fetch, fetch->queued);
}

static bool bus_consistent(const Cpu *cpu)
{
    const BusState *bus = &cpu->bus;
    uint32_t phase = cpu->exec.phase;
    if (bus->command == CONS32_BUS_IDLE) {
        return bus->address == 0 && bus->data == 0 && bus->lanes == 0 && bus->waited == 0 &&
               bus->purpose == BUS_NONE && phase != CONS32_BUS_WAIT;
    }
    if (bus->command > CONS32_BUS_WRITE || bus->lanes == 0 || bus->lanes > FULL_LANES ||
        (bus->command == CONS32_BUS_READ && (bus->data != 0 || bus->lanes != FULL_LANES)) ||
        phase == CONS32_HALTED || phase == CONS32_FAULTED) {
        return false;
    }
    switch (bus->purpose) {
    case BUS_OWN: return own_consistent(cpu);
    case BUS_FILL:
    case BUS_SPILL: return stack_transfer_consistent(cpu);
    case BUS_PREFETCH: return bus->lanes == FULL_LANES && prefetch_consistent(cpu);
    default: return false;
    }
}

bool snapshot_consistent(const Cpu *cpu)
{
    /* ABI v7: with native mode and FAULT_VECTOR set, a Memory_Error enters vector 7 instead. */
    if (cpu->exec.phase == CONS32_FAULTED && cpu->exec.fault == CONS32_MEMORY_ERROR &&
        cpu->fetch.native_mode && cpu->exec.fault_vector) {
        return false;
    }
    /* NATIVE only waits in Fetch, at an even NPC. */
    if (cpu->fetch.waiting && (cpu->exec.phase != CONS32_FETCH || !cpu->fetch.native_mode ||
                              (cpu->fetch.npc & 1u) != 0)) {
        return false;
    }
    /* Fetch has no stack transaction in flight, and only a prefetch can be latched there. */
    if (cpu->exec.phase == CONS32_FETCH && cpu->bus.command != CONS32_BUS_IDLE &&
        cpu->bus.purpose != BUS_PREFETCH) {
        return false;
    }
    return execution_consistent(cpu) && interrupt_wait_consistent(cpu) &&
           stack_consistent(&cpu->stack) && queue_consistent(&cpu->fetch) &&
           admission_consistent(cpu) && bus_consistent(cpu);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
