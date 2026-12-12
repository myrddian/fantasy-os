/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "units.h"
#include "context.h"
#include "fetch.h"
#include "refresh.h"
#include "stack.h"

UnitStatus unit_entry_check(const Cpu *cpu, const Microinstruction *ins)
{
    if (fetch_bad_instruction(cpu, ins) || stack_deep_bad(cpu, ins)) {
        return (UnitStatus){UNIT_FAULT, CONS32_BAD_INSTRUCTION};
    }
    uint32_t vector = stack_vector(cpu, ins);
    if (vector == 0) {
        vector = fetch_vector(cpu, ins);
    }
    if (vector != 0) {
        return (UnitStatus){UNIT_VECTOR, vector};
    }
    return (UnitStatus){UNIT_OK, 0};
}

uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->l) {
    case L_TOS: return stack_read(cpu, 1);
    case L_NOS: return stack_read(cpu, 2);
    case L_DEEP: return stack_deep_read(cpu, ins);
    default: return cpu->exec.a[ins->a];
    }
}

uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->m) {
    case M_ZERO: return 0;
    case M_ONE: return 1;
    case M_FOUR: return 4;
    case M_TOS: return stack_read(cpu, 1);
    case M_NOS: return stack_read(cpu, 2);
    case M_DSP: return cpu->stack.dsp;
    case M_IE: return cpu->exec.ie;
    case M_FAULT_ADDRESS: return cpu->exec.fault_address;
    case M_FAULT_PC: return cpu->exec.fault_pc;
    case M_CTX: return context_read(&cpu->exec, ins->a);
    default: return ins->m < CONS32_M_WORDS ? cpu->exec.m[ins->m] : fetch_read_m(cpu, ins);
    }
}

uint32_t unit_operand_m(const Cpu *cpu, const Microinstruction *ins, uint32_t loaded)
{
    return ins->m == M_RPOP ? loaded : unit_read_m(cpu, ins);
}

BusOutcome unit_sample(Cpu *cpu, uint64_t response)
{
    fetch_begin_edge(cpu);
    BusState latched = cpu->bus;
    BusOutcome ended = bus_sample(cpu, response);
    if (ended.purpose == BUS_PREFETCH) {
        fetch_settle(cpu, ended.error, ended.data);
    } else if (ended.purpose != BUS_NONE && ended.purpose != BUS_OWN && !ended.error) {
        stack_settle(cpu, ended.purpose, ended.data);
        if (latched.command == CONS32_BUS_WRITE) {
            fetch_snoop_write(cpu, latched.address, 4);
        }
    }
    return ended;
}

static bool needs_own(const Microinstruction *ins)
{
    bool rpush = ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_RPUSH;
    return ins->mem != MEM_NONE || ins->m == M_RPOP || rpush;
}

/* Step 4 for the own transaction: MEM after its coherence write-back, RPUSH or RPOP. */
static void latch_own(Cpu *cpu, const Microinstruction *ins, bool own_allowed)
{
    uint32_t m = unit_read_m(cpu, ins);
    uint32_t l = unit_read_l(cpu, ins);
    uint32_t value = cons32_alu(ins->alu, l, m, ins->position, ins->width).value;
    if (ins->mem == MEM_NONE) {
        if (own_allowed) {
            fetch_latch_return(cpu, ins, value);
        }
        return;
    }
    if (stack_write_back(cpu, value) || !own_allowed) {
        return;
    }
    BusRequest request = bus_memory_request(ins, value, m);
    bus_latch(cpu, BUS_OWN, request.command, request.address, request.data, request.lanes);
}

UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, BusOutcome ended)
{
    if (ended.error && ended.purpose != BUS_PREFETCH) {
        return (UnitStatus){UNIT_FAULT, CONS32_MEMORY_ERROR};
    }
    if (ended.purpose == BUS_OWN) {
        return (UnitStatus){UNIT_OK, ended.data};
    }

    /* A fill or spill that ended on this edge is usable from the next one. */
    bool settling = ended.purpose == BUS_FILL || ended.purpose == BUS_SPILL;
    bool stack_ok = stack_ready(cpu, ins);
    bool own = needs_own(ins);
    if (stack_ok && !settling && !own) {
        return (UnitStatus){UNIT_OK, 0};
    }
    if (bus_free(cpu) && (cpu->list_bus.deny & BUS_DENY_OWN)) {
        /* A forced refresh denies an issue that was ready (host-only stall count). */
        if (stack_writing_back(cpu) || !stack_ok || (own && ended.purpose != BUS_FILL)) {
            refresh_note_ready(cpu);
        }
    } else if (bus_free(cpu)) {
        if (stack_writing_back(cpu)) {
            stack_continue_write_back(cpu);
        } else if (!stack_ok) {
            stack_request(cpu, ins);
        } else if (own && ended.purpose != BUS_FILL) {
            latch_own(cpu, ins, !settling);
        }
    }
    return (UnitStatus){UNIT_STALL, 0};
}

void unit_apply(Cpu *cpu, const Microinstruction *ins, uint32_t m, uint32_t loaded,
                bool refused, DatapathResult *result)
{
    /* CLOCK_LO's M operand and captured high come from the same pre-edge count. */
    if (ins->m == M_CTX && ins->a == CTX_CLOCK_LO) {
        cpu->exec.clock_high_latch = (uint32_t)(cpu->exec.clocks >> 32);
    }
    uint32_t address = result->value;
    if (ins->mem == MEM_LOAD || ins->mem == MEM_LOADB) {
        result->value = bus_loaded_value(ins, address, loaded);
    }
    fetch_consume(cpu, ins);
    stack_apply(cpu, ins, result->value);
    /* The own write completed on this edge: snoop after NEXT_WORD consumed, before NATIVE. */
    if ((ins->mem == MEM_STORE || ins->mem == MEM_STOREB) && !refused) {
        BusRequest store = bus_memory_request(ins, address, m);
        stack_snoop_write(cpu, store.address, store.data, store.lanes);
        fetch_snoop_write(cpu, store.address, 4);
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_RPUSH) {
        fetch_snoop_write(cpu, cpu->stack.rsp - 4u, 4);
    }
    fetch_apply(cpu, ins, result->value);
}

UnitStatus unit_native(Cpu *cpu, uint32_t *next)
{
    uint32_t value = 0;
    switch (fetch_dispatch(cpu, &value)) {
    case FETCH_DISPATCHED: *next = value; return (UnitStatus){UNIT_OK, value};
    case FETCH_WAIT: return (UnitStatus){UNIT_STALL, 0};
    case FETCH_VECTOR: *next = value; return (UnitStatus){UNIT_VECTOR, value};
    default: return (UnitStatus){UNIT_FAULT, value};
    }
}

bool unit_prefetch(Cpu *cpu)
{
    fetch_prefetch(cpu);
    return !bus_free(cpu);
}

void unit_halt(Cpu *cpu)
{
    fetch_discard_operand(cpu);
    fetch_cancel(cpu);
}

void unit_abandon(Cpu *cpu)
{
    stack_reset_write_back(cpu);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
