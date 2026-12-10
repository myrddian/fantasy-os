/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_STATE_H
#define CONS32_CPU_STATE_H

#include "components.h"
#include "list_engine.h"

/* Private CPU layout shared by the files in hardware/cpu. Hosts see it as opaque storage. */
/*
 * ie and irq (the IRQ sample) are 0 or 1 (ABI v6). fault_vector is 0 or 1 and fault_address
 * and fault_pc hold the access address and native PC of the last reported Memory_Error.
 */
typedef struct {
    uint32_t a[CONS32_A_WORDS];
    uint32_t m[CONS32_M_WORDS];
    uint16_t returns[CONS32_RETURN_WORDS];
    uint32_t return_depth, pc, phase, flags, fault;
    uint32_t a_operand, m_operand, dispatch_index;
    uint32_t ie, irq;
    uint32_t fault_address, fault_pc, fault_vector;
    uint32_t fault_count, fault_first, fault_kind, fault_control;
    uint32_t fault_reply, fault_cause, clock_high_latch;
    uint64_t mir, clocks;
    bool mir_valid;
    Microinstruction decoded;
} ExecutionState;

/* Progress of the MIR's coherence write-back. It returns to PENDING when the microword retires. */
enum write_back { WRITE_BACK_PENDING, WRITE_BACK_ACTIVE, WRITE_BACK_DONE };

/*
 * The data stack buffer holds depths 1..count, with the word address at DSP selecting the TOS slot.
 * Slots outside the buffered range are zero. During an ACTIVE write-back, entries from the
 * deepest through logical index write_back_floor remain to be spilled.
 */
typedef struct {
    uint32_t dsp, rsp, ds_limit, ds_base, rs_limit, rs_base;
    uint32_t count, write_back, write_back_floor;
    uint32_t entries[CONS32_STACK_BUFFER_WORDS];
} StackState;

_Static_assert((CONS32_STACK_BUFFER_WORDS & (CONS32_STACK_BUFFER_WORDS - 1u)) == 0,
               "stack buffer indexing requires a power of two");

/* Successive guest stack words occupy successive slots, including across address wrap. */
static inline uint32_t stack_slot(const StackState *stack, uint32_t index)
{
    return ((stack->dsp >> 2) + index) & (CONS32_STACK_BUFFER_WORDS - 1u);
}

/*
 * The prefetch queue holds queued words, words[0] at NPC & ~3 and words[1] in the next aligned word. Entries at and
 * beyond queued are zero. A poisoned entry got bus ERROR and its word is zero. waiting is set
 * while the MIR is empty in Fetch because a NATIVE dispatch waits for a complete instruction. arrived is 1
 * when the last queued word arrived on the current edge. It is cleared at the start of every
 * sampled edge, before first use, so it is not snapshotted. native_count counts NATIVE dispatches.
 */
typedef struct {
    uint32_t npc, ir, ir_address, native_mode;
    uint32_t length, operand, operand_valid;
    uint32_t queued, waiting, arrived;
    uint32_t words[CONS32_PREFETCH_WORDS];
    uint32_t poisoned[CONS32_PREFETCH_WORDS];
    uint64_t native_count;
} FetchState;

/* Why a transaction is latched. OWN is the MIR's MEM, RPUSH or RPOP. */
enum bus_purpose { BUS_NONE, BUS_OWN, BUS_FILL, BUS_SPILL, BUS_PREFETCH };

/* The latched transaction. All zero when the bus is free. */
typedef struct {
    uint32_t command, address, data, lanes, waited, purpose;
} BusState;

/* The list request owns the one physical port when occupied. In that case an occupied
 * Cpu.bus is a CPU request parked after a certified lock response, not a second port. */
typedef struct {
    ListRequest request;
    uint32_t waited, deny;
    bool enabled;
} ListBus;

/*
 * Host-only bus-idle counters (ABI v18). An idle edge presents no transaction and latches none
 * for the MIR. prefetch counts the idle edges that latch a prefetch and empty the rest. They are
 * not architectural or snapshotted, and reset and restore zero them.
 */
typedef struct {
    uint64_t prefetch, empty;
} BusIdleCounters;

typedef struct {
    uint64_t control[CONS32_CONTROL_WORDS];
    /* Derived from control. Snapshots rebuild it from the encoded words. */
    Microinstruction decoded_control[CONS32_CONTROL_WORDS];
    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    ExecutionState exec;
    StackState stack;
    FetchState fetch;
    BusState bus;
    BusIdleCounters idle;
    ListEngine list;
    ListBus list_bus;
    /* The bus contract (cons32_cpu_configure): false is contract 8, the reset default, and true
     * is contract 9. Machine configuration, kept by reset and program load. Word 6,016 of CPU block v8. */
    bool bus_contract_9;
    /* REFRESH_AGE of bus memory v9 (hardware/cpu/refresh.h): 0 to 114 under contract 9, always
     * 0 under contract 8. Reset zeroes it. Word 6,017 of CPU block v8. */
    uint32_t refresh_age;
    /* Host-only (ABI v22, ruling H4): refresh edges and forced ones that denied a ready issue
     * since reset. Not architectural, not snapshotted. forcing and denied carry one edge's
     * forced refresh and whether an issue (CPU or list) was eligible on it, for refresh_settle. */
    uint64_t refresh_edges, refresh_stall_edges;
    bool refresh_forcing, refresh_denied;
} Cpu;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
