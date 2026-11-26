#ifndef CONS32_FETCH_H
#define CONS32_FETCH_H

#include "cpu_state.h"

/*
 * Native fetch and the return stack. The queue holds the words at NPC, NPC + 4 in order. An
 * in-flight prefetch is the latched BUS_PREFETCH transaction and always reads NPC + 4 * queued.
 * A word that arrived on this edge (arrived) is usable from the next edge.
 */

/* Fault point 1: NEXT_WORD, or a taken NATIVE without an NPC write, outside native mode. */
bool fetch_bad_instruction(const Cpu *cpu, const Microinstruction *ins);

/* Fault point 1, after the data stack vectors: 3 for RPOP at RS_BASE, 4 for RPUSH at RS_LIMIT. */
uint32_t fetch_vector(const Cpu *cpu, const Microinstruction *ins);

/* Requirement for step 3: a NEXT_WORD operand is queued and usable. */
bool fetch_ready(const Cpu *cpu, const Microinstruction *ins);

/* Fault point 2: the NEXT_WORD operand is a poisoned entry. */
bool fetch_poisoned_operand(const Cpu *cpu, const Microinstruction *ins);

/* The M sources NEXT_WORD, NPC, IR, IR_ADDRESS and RSP, read before the edge. */
uint32_t fetch_read_m(const Cpu *cpu, const Microinstruction *ins);

/* Step 4: latches the MIR's RPUSH of value at RSP - 4 or its RPOP at RSP. Needs a free bus. */
void fetch_latch_return(Cpu *cpu, const Microinstruction *ins, uint32_t value);

/* Step 1 for an ended prefetch: appends the word, poisoned on ERROR. */
void fetch_settle(Cpu *cpu, bool error, uint32_t data);

/* Clears the arrival mark. Called at the start of each sampled edge. */
void fetch_begin_edge(Cpu *cpu);

/* Ordering step 1 on the retire edge: consumes a NEXT_WORD word (NPC + 4) or an RPOP (RSP + 4). */
void fetch_consume(Cpu *cpu, const Microinstruction *ins);

/* Ordering step 4: NPC (native mode and flush), RSP, RPUSH (RSP - 4), RS_LIMIT and RS_BASE. */
void fetch_apply(Cpu *cpu, const Microinstruction *ins, uint32_t result);

/* Write-match flush for a bus write that completed at address. */
void fetch_snoop_write(Cpu *cpu, uint32_t address);

/*
 * NATIVE: consumes the usable opcode at NPC into IR, counts it and sets *next_or_fault to its
 * dispatch target. FETCH_WAIT when no opcode is usable. With one usable, IE and the IRQ sample
 * take vector 6 (FETCH_VECTOR) and clear IE before any opcode check. FETCH_VECTOR (vector 5 or
 * 6) and FETCH_FAULT (Dispatch_Missing or Memory_Error for a poisoned opcode, in *next_or_fault)
 * leave NPC, IR and the queue unchanged.
 */
typedef enum { FETCH_DISPATCHED, FETCH_WAIT, FETCH_VECTOR, FETCH_FAULT } FetchKind;
FetchKind fetch_dispatch(Cpu *cpu, uint32_t *next_or_fault);

/* Step 5: latches a prefetch when the bus is free and the queue has room in native mode. */
void fetch_prefetch(Cpu *cpu);

/* Drops a latched prefetch. Used by HALT. */
void fetch_cancel(Cpu *cpu);

#endif
