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

/* The data stack buffer holds depths 1..count, with entries[0] at depth 1 (TOS). */
typedef struct {
    uint32_t dsp, rsp, ds_limit, ds_base, rs_limit, rs_base;
    uint32_t count;
    uint32_t entries[CONS32_STACK_BUFFER_WORDS];
} StackState;

typedef struct {
    uint32_t npc, ir, ir_address, native_mode;
    uint32_t queued, next_address;
    uint32_t words[CONS32_PREFETCH_WORDS];
    uint32_t poisoned[CONS32_PREFETCH_WORDS];
    uint64_t native_count;
} FetchState;

typedef struct {
    uint32_t command, address, data, lanes, waited, tag;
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
