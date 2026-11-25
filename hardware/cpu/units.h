#ifndef CONS32_UNITS_H
#define CONS32_UNITS_H

#include "cpu_state.h"

/*
 * Seams between the sequencer and the units (bus unit in bus_unit.c, data stack in stack.c, and
 * Task 5's native fetch). The sequencer calls these in the order below, once per Execute edge.
 * Task 5 still rejects NEXT_WORD, NPC, IR, RSP, RPOP, RPUSH, the RS registers and NATIVE with
 * Bad_Instruction in unit_entry_check.
 */

typedef enum { UNIT_OK, UNIT_STALL, UNIT_FAULT, UNIT_VECTOR } UnitKind;

/*
 * code is a cons32_fault for UNIT_FAULT and a vector number 1-5 for UNIT_VECTOR. For UNIT_OK from
 * unit_poll it is the read data of the microword's own transaction, or zero.
 */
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
 * Steps 1 to 5 of the bus unit edge rule. Called with the sampled bus response on every edge the
 * microword is in the MIR, after fault point 1.
 *
 * 1. The latched transaction samples the response. A FILL or SPILL updates the stack buffer.
 * 2. When the microword's own transaction is ready, returns UNIT_OK with the read data, and the
 *    microword retires on this edge.
 * 3. Otherwise returns UNIT_OK when every requirement is met and no own transaction is needed.
 * 4. Otherwise, with the bus free, latches by priority the rest of a started coherence
 *    write-back (SPILL), a FILL or the PUSH SPILL, then the start of the coherence write-back of
 *    a MEM microword (SPILL), then its own transaction (OWN). The write-back happens once per
 *    microword. Entries it drops that the microword needs are refilled afterwards. Task 5 adds
 *    the prefetch the microword waits for, and step 5.
 *
 * On an edge where a FILL or SPILL ended, the updated buffer is usable from the next edge: the
 * microword does not retire and does not latch its own transaction, but the next FILL or SPILL
 * may latch. After a FILL ended, the coherence check also waits, since the MEM address may use
 * the filled entry. UNIT_STALL sets the phase to Bus_Wait while a transaction is latched and to
 * Execute otherwise. UNIT_FAULT reports Memory_Error on the response edge of an own, FILL or
 * SPILL transaction. A stall changes no architectural state.
 */
UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, uint64_t response);

/* Operand reads before the edge. They do not consume. */
uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins);
uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins);

/*
 * Steps 3 to 5 of the ordering rules for everything the sequencer does not own: apply the STACK
 * operation, write TOS, NOS, DSP and the limit and base registers, and finish MEM. m is the M
 * operand and loaded the data unit_poll returned. For LOAD and LOADB the unit replaces
 * result->value with the loaded value. The sequencer then writes A and M0-M15 destinations and
 * commits flags from result->flags, which for MEM come from the address. Task 5 adds consuming
 * NEXT_WORD and RPOP and writing NPC and RPUSH. Called only once the microword is certain to
 * retire.
 */
void unit_apply(Cpu *cpu, const Microinstruction *ins, uint32_t m, uint32_t loaded,
                DatapathResult *result);

/*
 * NATIVE dispatch, called after unit_apply when the NATIVE condition is true. UNIT_OK sets
 * *next to the dispatch target (or vector 5). UNIT_STALL means the opcode is not queued yet and
 * the sequencer should wait in Fetch with an empty MIR. UNIT_FAULT is a dispatch fault that never
 * suppresses the retiring microword.
 */
UnitStatus unit_native(Cpu *cpu, const Microinstruction *ins, uint32_t *next);

#endif
