#ifndef CONS32_CPU_STATE_H
#define CONS32_CPU_STATE_H

#include "components.h"

/* Private CPU layout shared by the files in hardware/cpu. Hosts see it as opaque storage. */
typedef struct {
    uint32_t a[CONS32_SCRATCH_WORDS];
    uint32_t m[CONS32_SCRATCH_WORDS];
    uint8_t returns[CONS32_RETURN_WORDS];
    uint8_t return_depth, dispatch_index;
    uint16_t dispatch_target;
    uint32_t pc, phase, flags, fault, a_operand, m_operand;
    uint32_t bus_waited;
    uint64_t instruction, clocks;
    Microinstruction decoded;
} ExecutionState;

typedef struct {
    uint64_t control[CONS32_CONTROL_WORDS];
    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    ExecutionState exec;
} Cpu;

#endif
