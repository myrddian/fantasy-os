/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fetch.h"
#include "refresh.h"
#include "bus_unit.h"
#include "native_decode.h"

#define WORD_BYTES UINT32_C(4)
#define FULL_LANES UINT32_C(0xf)
#define HALF_MASK UINT32_C(0xffff)
#define BAD_OPCODE_VECTOR UINT32_C(5)

static bool writes(const Microinstruction *ins, uint32_t dest)
{
    return ins->dest_kind == DEST_M_SPACE && ins->dest == dest;
}

static bool native_taken(const Cpu *cpu, const Microinstruction *ins)
{
    return ins->seq == SEQ_NATIVE && cons32_condition(ins->cond, cpu->exec.flags);
}

/* Queued words that did not arrive on this edge. Arrivals are always at the end of the queue. */
static uint32_t usable(const FetchState *fetch)
{
    return fetch->queued - fetch->arrived;
}

static bool prefetch_latched(const Cpu *cpu)
{
    return cpu->bus.purpose == BUS_PREFETCH;
}

bool fetch_bad_instruction(const Cpu *cpu, const Microinstruction *ins)
{
    if (ins->m == M_NEXT_WORD) {
        return !cpu->fetch.operand_valid;
    }
    /* NATIVE sees an NPC write in the same microword, which enables native mode. */
    return !cpu->fetch.native_mode &&
           (ins->seq == SEQ_WAIT_IRQ || (native_taken(cpu, ins) && !writes(ins, DEST_NPC)));
}

uint32_t fetch_vector(const Cpu *cpu, const Microinstruction *ins)
{
    const StackState *stack = &cpu->stack;
    if (ins->m == M_RPOP && stack->rsp == stack->rs_base) {
        return 3;
    }
    if (writes(ins, DEST_RPUSH) && stack->rsp == stack->rs_limit) {
        return 4;
    }
    return 0;
}

uint32_t fetch_read_m(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->m) {
    case M_NEXT_WORD: return cpu->fetch.operand;
    case M_NPC: return cpu->fetch.npc;
    case M_IR: return cpu->fetch.ir;
    case M_IR_ADDRESS: return cpu->fetch.ir_address;
    case M_RSP: return cpu->stack.rsp;
    default: return 0;
    }
}

void fetch_latch_return(Cpu *cpu, const Microinstruction *ins, uint32_t value)
{
    uint32_t rsp = cpu->stack.rsp;
    if (ins->m == M_RPOP) {
        bus_latch(cpu, BUS_OWN, CONS32_BUS_READ, rsp, 0, FULL_LANES);
    } else {
        bus_latch(cpu, BUS_OWN, CONS32_BUS_WRITE, rsp - WORD_BYTES, value, FULL_LANES);
    }
}

void fetch_begin_edge(Cpu *cpu)
{
    cpu->fetch.arrived = 0;
}

void fetch_settle(Cpu *cpu, bool error, uint32_t data)
{
    FetchState *fetch = &cpu->fetch;
    if (fetch->queued >= CONS32_PREFETCH_WORDS) {
        return;
    }
    fetch->words[fetch->queued] = error ? 0 : data;
    fetch->poisoned[fetch->queued] = error;
    fetch->queued++;
    fetch->arrived = 1;
}

void fetch_flush(Cpu *cpu)
{
    FetchState *fetch = &cpu->fetch;
    if (prefetch_latched(cpu)) {
        cpu->bus = (BusState){0}; /* The bus is free for steps 4 and 5 of this edge. */
    }
    for (uint32_t index = 0; index < CONS32_PREFETCH_WORDS; index++) {
        fetch->words[index] = 0;
        fetch->poisoned[index] = 0;
    }
    fetch->queued = 0;
    fetch->arrived = 0;
}

/* Keep every fetched word at or after the next aligned head, including a fresh arrival. */
static void advance(FetchState *fetch, uint32_t length)
{
    uint32_t consumed = ((fetch->npc & (WORD_BYTES - 1u)) + length) / WORD_BYTES;
    for (uint32_t i = 0; i < consumed; i++) {
        fetch->words[0] = fetch->words[1];
        fetch->poisoned[0] = fetch->poisoned[1];
        fetch->words[1] = 0;
        fetch->poisoned[1] = 0;
        fetch->queued--;
    }
    fetch->npc += length;
}

void fetch_discard_operand(Cpu *cpu)
{
    cpu->fetch.operand = 0;
    cpu->fetch.operand_valid = 0;
}

void fetch_consume(Cpu *cpu, const Microinstruction *ins)
{
    if (ins->m == M_NEXT_WORD) {
        fetch_discard_operand(cpu);
    } else if (ins->m == M_RPOP) {
        cpu->stack.rsp += WORD_BYTES;
    }
}

void fetch_apply(Cpu *cpu, const Microinstruction *ins, uint32_t result)
{
    StackState *stack = &cpu->stack;
    if (ins->dest_kind != DEST_M_SPACE) {
        return;
    }
    switch (ins->dest) {
    case DEST_NPC:
        fetch_flush(cpu);
        cpu->fetch.npc = result;
        cpu->fetch.native_mode = 1;
        break;
    case DEST_RSP: stack->rsp = result; break;
    case DEST_RPUSH: stack->rsp -= WORD_BYTES; break;
    case DEST_RS_LIMIT: stack->rs_limit = result; break;
    case DEST_RS_BASE: stack->rs_base = result; break;
    default: break;
    }
}

uint32_t fetch_word_address(const FetchState *fetch, uint32_t index)
{
    return (fetch->npc & ~(WORD_BYTES - 1u)) + WORD_BYTES * index;
}

void fetch_snoop_write(Cpu *cpu, uint32_t address, uint32_t length)
{
    const FetchState *fetch = &cpu->fetch;
    uint32_t words = fetch->queued + (prefetch_latched(cpu) ? 1u : 0u);
    for (uint32_t i = 0; length != 0 && i < words; i++) {
        uint64_t start = fetch_word_address(fetch, i);
        if ((uint64_t)address < start + WORD_BYTES && start < (uint64_t)address + length) {
            fetch_flush(cpu);
            return;
        }
    }
}

static FetchKind fetch_error(Cpu *cpu, uint32_t address, uint32_t *result)
{
    cpu->exec.fault_pc = cpu->fetch.npc;
    cpu->exec.fault_address = address;
    cpu->exec.fault_cause = 0;
    *result = CONS32_MEMORY_ERROR;
    return FETCH_FAULT;
}

static bool upper_slot(const FetchState *fetch)
{
    return (fetch->npc & NATIVE_SLOT_BYTES) != 0;
}

static uint32_t long_operand(const FetchState *fetch)
{
    if (upper_slot(fetch)) {
        return fetch->words[1];
    }
    return (fetch->words[0] >> 16) | (fetch->words[1] << 16);
}

static FetchKind admit(Cpu *cpu, NativeInstruction instruction, uint32_t *result)
{
    FetchState *fetch = &cpu->fetch;
    uint32_t target = cpu->dispatch[native_dispatch_index(&instruction)];
    if (target == CONS32_DISPATCH_UNSET) {
        *result = CONS32_DISPATCH_MISSING;
        return FETCH_FAULT;
    }
    fetch->ir = instruction.opcode;
    fetch->ir_address = fetch->npc;
    fetch->length = instruction.length;
    fetch->operand = instruction.operand;
    fetch->operand_valid = instruction.has_operand;
    fetch->native_count++;
    advance(fetch, instruction.length);
    *result = target;
    return FETCH_DISPATCHED;
}

FetchKind fetch_dispatch(Cpu *cpu, uint32_t *next_or_fault)
{
    FetchState *fetch = &cpu->fetch;
    fetch_discard_operand(cpu);
    bool odd = (fetch->npc & 1u) != 0;
    if (!odd && usable(fetch) == 0) {
        return FETCH_WAIT;
    }
    if (cpu->exec.ie && cpu->exec.irq) {
        cpu->exec.ie = 0;
        *next_or_fault = NATIVE_INTERRUPT_VECTOR;
        return FETCH_VECTOR;
    }
    if (odd || fetch->poisoned[0]) {
        return fetch_error(cpu, fetch->npc, next_or_fault);
    }

    uint32_t head = fetch->words[0];
    uint32_t slot = upper_slot(fetch) ? head >> 16 : head & HALF_MASK;
    NativeInstruction instruction;
    if (!native_decode_header(slot, fetch->npc, &instruction)) {
        *next_or_fault = BAD_OPCODE_VECTOR;
        return FETCH_VECTOR;
    }
    if (instruction.length == NATIVE_LONG_BYTES) {
        if (usable(fetch) < 2) {
            return FETCH_WAIT;
        }
        if (fetch->poisoned[1]) {
            return fetch_error(cpu, fetch_word_address(fetch, 1), next_or_fault);
        }
        instruction.operand = long_operand(fetch);
    }
    return admit(cpu, instruction, next_or_fault);
}

void fetch_prefetch(Cpu *cpu)
{
    const FetchState *fetch = &cpu->fetch;
    if (!fetch->native_mode || (fetch->npc & 1u) != 0 || !bus_free(cpu) ||
        fetch->queued >= CONS32_PREFETCH_WORDS) {
        return;
    }
    if (cpu->list_bus.deny & BUS_DENY_PREFETCH) {
        refresh_note_ready(cpu);
        return;
    }
    bus_latch(cpu, BUS_PREFETCH, CONS32_BUS_READ, fetch_word_address(fetch, fetch->queued), 0,
              FULL_LANES);
}

void fetch_cancel(Cpu *cpu)
{
    if (prefetch_latched(cpu)) {
        cpu->bus = (BusState){0};
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
