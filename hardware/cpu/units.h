/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_UNITS_H
#define CONS32_UNITS_H

#include "bus_unit.h"

/*
 * Seams between the sequencer and the units (bus unit in bus_unit.c, data stack in stack.c, and
 * native fetch and the return stack in fetch.c). On an Execute edge the sequencer calls
 * unit_sample, unit_entry_check, unit_poll, unit_apply, unit_native and
 * unit_prefetch in that order. On a Fetch wait edge it calls unit_sample, unit_native and
 * unit_prefetch.
 */

typedef enum { UNIT_OK, UNIT_STALL, UNIT_FAULT, UNIT_VECTOR } UnitKind;

/*
 * code is a cons32_fault for UNIT_FAULT and a vector number 1-6 for UNIT_VECTOR. The sequencer
 * turns a Memory_Error into vector 7 when native mode and FAULT_VECTOR are set (ABI v7). For UNIT_OK from
 * unit_poll it is the read data of the microword's own transaction, or zero.
 */
typedef struct {
    UnitKind kind;
    uint32_t code;
} UnitStatus;

/*
 * Step 1 of the bus unit edge rule, on every edge that is not idle, a reset fill or an invalid
 * MIR. The latched transaction samples the response. An ended FILL or SPILL updates the stack
 * buffer and an ended prefetch joins the queue (poisoned on ERROR). The word is usable from the
 * next edge. A SPILL write snoops the prefetch queue. The microword's own transaction is left
 * to unit_poll, which also reports ERROR on own, FILL and SPILL transactions.
 */
BusOutcome unit_sample(Cpu *cpu, uint64_t response);

/*
 * Fault point 1, registers only, so it never waits on a fill. Reports Bad_Instruction (invalid
 * NEXT_WORD read, or a taken NATIVE outside native mode without an NPC write) as a fault, or a
 * vector. The sequencer orders the fault before its own PC and return stack faults and the
 * vector after them.
 */
UnitStatus unit_entry_check(const Cpu *cpu, const Microinstruction *ins);

/*
 * Steps 2 to 4 of the bus unit edge rule, with what unit_sample ended on this edge. Called on
 * every edge the microword is in the MIR, after fault point 1.
 *
 * 2. When the microword's own transaction is ready, returns UNIT_OK with the read data, and the
 *    microword retires on this edge.
 * 3. Otherwise returns UNIT_OK when the stack entries are on chip and no own transaction is needed.
 * 4. Otherwise, with the bus free, latches by priority the rest of a started coherence
 *    write-back (SPILL), a FILL or the PUSH SPILL, then the start of the coherence write-back of
 *    a MEM microword (SPILL), then its own transaction (OWN: MEM, RPUSH or RPOP). The write-back
 *    happens once per microword. Entries it drops that the microword needs are refilled afterwards.
 *
 * On an edge where a FILL or SPILL ended, the updated buffer is usable from the next edge: the
 * microword does not retire and does not latch its own transaction, but the next FILL or SPILL
 * may latch. After a FILL ended, the coherence check also waits, since the MEM address may use
 * the filled entry. UNIT_FAULT reports Memory_Error on the response edge of an own, FILL or
 * SPILL transaction. A stall changes no architectural state.
 */
UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, BusOutcome ended);

/* Operand reads before the edge. They do not consume. RPOP reads as zero here. */
uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins);
uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins);

/* The M operand on the retire edge: the loaded word for RPOP, else unit_read_m. */
uint32_t unit_operand_m(const Cpu *cpu, const Microinstruction *ins, uint32_t loaded);

/*
 * Ordering steps 1 and 3 to 5 for everything the sequencer does not own: consume the decoded
 * operand latch on NEXT_WORD or advance RSP for RPOP, apply STACK and write the data stack
 * destinations, snoop the microword's own write (STORE, STOREB or RPUSH) against the stack buffer
 * and the prefetch queue, then write NPC (enables native mode and flushes the queue, cancelling
 * a latched prefetch), RSP, RPUSH (RSP - 4) and the RS registers. m is the M operand and loaded
 * the data unit_poll returned. For LOAD and LOADB the unit replaces result->value with the loaded
 * value. The sequencer then writes A and M0-M15 destinations and commits flags from
 * result->flags, which for MEM come from the address. Called only once the microword is certain
 * to retire.
 */
void unit_apply(Cpu *cpu, const Microinstruction *ins, uint32_t m, uint32_t loaded,
                bool refused, DatapathResult *result);

/*
 * NATIVE dispatch: after unit_apply on the edge a taken NATIVE retires, and on each Fetch wait
 * edge. UNIT_OK sets *next to the dispatch target, having latched IR, IR_ADDRESS, the operand
 * and length, and advanced NPC.
 * UNIT_VECTOR sets *next to 6 for a taken interrupt (IE cleared), or 5. UNIT_STALL means the
 * instruction is incomplete, so the sequencer waits in Fetch with an empty MIR. UNIT_FAULT is
 * Dispatch_Missing or Memory_Error (odd NPC or poisoned fetch, which may vector).
 * Vectors 5 and 6 and the faults leave NPC, IR and the queue unchanged and never suppress the
 * microword that carried NATIVE.
 */
UnitStatus unit_native(Cpu *cpu, uint32_t *next);

/*
 * Step 5, at the end of every edge that neither halts nor faults: latches a prefetch at
 * (NPC & ~3) + 4 * queued when native mode is on, the bus is free and the queue has room. Returns true
 * when a transaction is latched afterwards.
 */
bool unit_prefetch(Cpu *cpu);

/* HALT drops a latched prefetch and the decoded operand. */
void unit_halt(Cpu *cpu);

/*
 * Vector 7 abandons a microword that was suppressed after its coherence write-back started. The
 * next microword starts its own. Fills and spills that already ended stay done.
 */
void unit_abandon(Cpu *cpu);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
