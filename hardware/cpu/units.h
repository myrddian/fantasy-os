#ifndef CONS32_UNITS_H
#define CONS32_UNITS_H

#include "cpu_state.h"

/*
 * Seams between the sequencer and the units that Tasks 4 and 5 add (bus unit, data stack, native
 * fetch). The sequencer calls these in the order below, once per Execute edge. The stubs in
 * units.c implement the plain datapath only: A scratchpad L, M0-M15/ZERO/ONE/FOUR M, A and M0-M15
 * destinations. Any other microword is rejected with Bad_Instruction by unit_entry_check.
 */

typedef enum { UNIT_OK, UNIT_STALL, UNIT_FAULT, UNIT_VECTOR } UnitKind;

/* code is a cons32_fault for UNIT_FAULT and a vector number 1-5 for UNIT_VECTOR. */
typedef struct {
    UnitKind kind;
    uint32_t code;
} UnitStatus;

/*
 * Fault point 1, registers only, so it never waits on a fill. Reports Bad_Instruction (such as
 * NEXT_WORD or NATIVE outside native mode) as a fault and vectors 1-4 as a vector. The sequencer
 * orders the fault before its own PC and return stack faults and the vector after them.
 */
UnitStatus unit_entry_check(const Cpu *cpu, const Microinstruction *ins);

/*
 * Requirements and the response edge. Called with the sampled bus response on every edge the
 * microword is in the MIR. UNIT_OK means every requirement is met and the microword retires on
 * this edge. UNIT_STALL means it waits (the unit may latch or sample a transaction and set the
 * phase). UNIT_FAULT reports Memory_Error on a response edge. Must not change architectural state
 * that a stall could expose.
 */
UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, uint64_t response);

/* Operand reads before the edge. They do not consume. */
uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins);
uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins);

/*
 * Steps 3 to 5 of the ordering rules for everything the sequencer does not own: consume
 * NEXT_WORD and RPOP, apply the STACK operation, write TOS, NOS, NPC, DSP, RSP, RPUSH and the
 * limit and base registers, and perform MEM. For LOAD and LOADB the unit replaces result->value
 * with the loaded data. The sequencer then writes A and M0-M15 destinations and commits flags
 * from result->flags. Called only once the microword is certain to retire.
 */
void unit_apply(Cpu *cpu, const Microinstruction *ins, DatapathResult *result);

/*
 * NATIVE dispatch, called after unit_apply when the NATIVE condition is true. UNIT_OK sets
 * *next to the dispatch target (or vector 5). UNIT_STALL means the opcode is not queued yet and
 * the sequencer should wait in Fetch with an empty MIR. UNIT_FAULT is a dispatch fault that never
 * suppresses the retiring microword.
 */
UnitStatus unit_native(Cpu *cpu, const Microinstruction *ins, uint32_t *next);

#endif
