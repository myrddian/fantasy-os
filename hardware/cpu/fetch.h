/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_FETCH_H
#define CONS32_FETCH_H

#include "cpu_state.h"

#define NATIVE_INTERRUPT_VECTOR UINT32_C(6)

/*
 * Native fetch and the return stack. The queue holds the words starting at NPC & ~3. An
 * in-flight prefetch is the latched BUS_PREFETCH transaction and reads the first unqueued aligned word.
 * A word that arrived on this edge (arrived) is usable from the next edge.
 */

/* Fault point 1: invalid operand read, or NATIVE/WAITIRQ outside native mode. */
bool fetch_bad_instruction(const Cpu *cpu, const Microinstruction *ins);

/* Fault point 1, after the data stack vectors: 3 for RPOP at RS_BASE, 4 for RPUSH at RS_LIMIT. */
uint32_t fetch_vector(const Cpu *cpu, const Microinstruction *ins);

/* The M sources NEXT_WORD, NPC, IR, IR_ADDRESS and RSP, read before the edge. */
uint32_t fetch_read_m(const Cpu *cpu, const Microinstruction *ins);

/* Step 4: latches the MIR's RPUSH of value at RSP - 4 or its RPOP at RSP. Needs a free bus. */
void fetch_latch_return(Cpu *cpu, const Microinstruction *ins, uint32_t value);

/* Step 1 for an ended prefetch: appends the word, poisoned on ERROR. */
void fetch_settle(Cpu *cpu, bool error, uint32_t data);

/* Clears the arrival mark. Called at the start of each sampled edge. */
void fetch_begin_edge(Cpu *cpu);

/* On retirement, consume an operand latch read or advance RSP for RPOP. */
void fetch_consume(Cpu *cpu, const Microinstruction *ins);

/* Ordering step 4: NPC (native mode and flush), RSP, RPUSH (RSP - 4), RS_LIMIT and RS_BASE. */
void fetch_apply(Cpu *cpu, const Microinstruction *ins, uint32_t result);

/* Drops a decoded operand without advancing NPC. */
void fetch_discard_operand(Cpu *cpu);

/* Clears queued words and cancels pending prefetch without changing NPC. */
void fetch_flush(Cpu *cpu);

/* Address of the ith aligned word from the head, with native address wrap. */
uint32_t fetch_word_address(const FetchState *fetch, uint32_t index);

/* Flushes on overlap with a non-wrapping committed byte range. */
void fetch_snoop_write(Cpu *cpu, uint32_t address, uint32_t length);

/* Atomically admits a packed instruction or reports a wait, vector or fault. */
typedef enum { FETCH_DISPATCHED, FETCH_WAIT, FETCH_VECTOR, FETCH_FAULT } FetchKind;
FetchKind fetch_dispatch(Cpu *cpu, uint32_t *next_or_fault);

/* Step 5: latches a prefetch when the bus is free and the queue has room in native mode. */
void fetch_prefetch(Cpu *cpu);

/* Drops a latched prefetch. Used by HALT. */
void fetch_cancel(Cpu *cpu);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
