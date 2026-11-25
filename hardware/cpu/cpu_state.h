#ifndef CONS32_CPU_STATE_H
#define CONS32_CPU_STATE_H

#include "components.h"

/* Private CPU layout shared by the files in hardware/cpu. Hosts see it as opaque storage. */
typedef struct {
    uint32_t a[CONS32_A_WORDS];
    uint32_t m[CONS32_M_WORDS];
    uint16_t returns[CONS32_RETURN_WORDS];
    uint32_t return_depth, pc, phase, flags, fault;
    uint32_t a_operand, m_operand, dispatch_index;
    uint64_t mir, clocks;
    bool mir_valid;
    Microinstruction decoded;
} ExecutionState;

/* Progress of the MIR's coherence write-back. It returns to PENDING when the microword retires. */
enum write_back { WRITE_BACK_PENDING, WRITE_BACK_ACTIVE, WRITE_BACK_DONE };

/*
 * The data stack buffer holds depths 1..count, with entries[0] at depth 1 (TOS). Entries at and
 * beyond count are zero. While a write-back is ACTIVE, entries down to index write_back_floor
 * (depth j - 1) remain to be spilled. write_back_floor is zero unless a write-back has started.
 */
typedef struct {
    uint32_t dsp, rsp, ds_limit, ds_base, rs_limit, rs_base;
    uint32_t count, write_back, write_back_floor;
    uint32_t entries[CONS32_STACK_BUFFER_WORDS];
} StackState;

typedef struct {
    uint32_t npc, ir, ir_address, native_mode;
    uint32_t queued, next_address;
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

typedef struct {
    uint64_t control[CONS32_CONTROL_WORDS];
    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    ExecutionState exec;
    StackState stack;
    FetchState fetch;
    BusState bus;
} Cpu;

#endif
