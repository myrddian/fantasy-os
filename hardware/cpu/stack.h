#ifndef CONS32_STACK_H
#define CONS32_STACK_H

#include "cpu_state.h"

/* Compute the logical and buffered stack depth requirements of a decoded microword. */
void stack_decode(Microinstruction *ins);

/* Fault point 1 for the data stack, registers only: 1 for underflow, 2 for overflow, else 0. */
uint32_t stack_vector(const Cpu *cpu, const Microinstruction *ins);

/* The entries the microword reads, pops or writes are on chip and a PUSH has room. */
bool stack_ready(const Cpu *cpu, const Microinstruction *ins);

/* Latches the next fill (shallowest missing entry) or the PUSH spill. Needs a free bus. */
void stack_request(Cpu *cpu, const Microinstruction *ins);

/*
 * Coherence before the MIR's MEM at address, once per microword. When on-chip entries j..k
 * overlap the word at address, records j, latches the spill of the deepest entry and returns
 * true. Returns false when the write-back has already started or is unnecessary. Needs a free
 * bus.
 */
bool stack_write_back(Cpu *cpu, uint32_t address);

/* A started write-back has spills left. They take priority over fills. */
bool stack_writing_back(const Cpu *cpu);

/* Latches the next write-back spill (the deepest entry). Needs a free bus. */
void stack_continue_write_back(Cpu *cpu);

/* Step 1 update for an ended FILL (data joins the buffer) or SPILL (the deepest entry leaves). */
void stack_settle(Cpu *cpu, uint32_t purpose, uint32_t data);

/* An on-chip entry at depth 1 (TOS) or 2 (NOS). */
uint32_t stack_read(const Cpu *cpu, uint32_t depth);

/*
 * Steps 3 and 4 on the retire edge: the STACK operation, then a TOS, NOS, DSP, DS_LIMIT or
 * DS_BASE destination with value. Resets the write-back for the next microword.
 */
void stack_apply(Cpu *cpu, const Microinstruction *ins, uint32_t value);

/* Resets the coherence write-back for the next microword. */
void stack_reset_write_back(Cpu *cpu);

/* Merges the MIR's own store into any on-chip entry whose home is the written word. */
void stack_snoop_write(Cpu *cpu, uint32_t address, uint32_t data, uint32_t lanes);

#endif
