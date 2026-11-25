#include "cpu_state.h"

/* Scalar snapshot transfer for ABI v3. Field order matches spec/snapshots/format-v1.md. */

enum snapshot_word {
    SNAP_PC,
    SNAP_PHASE,
    SNAP_FLAGS,
    SNAP_FAULT,
    SNAP_A_OPERAND,
    SNAP_M_OPERAND,
    SNAP_BUS_WAITED,
    SNAP_INSTRUCTION,
    SNAP_CLOCKS,
    SNAP_RETURN_DEPTH,
    SNAP_DISPATCH_INDEX,
    SNAP_DISPATCH_TARGET,
    SNAP_A,
    SNAP_M = SNAP_A + CONS32_SCRATCH_WORDS,
    SNAP_RETURNS = SNAP_M + CONS32_SCRATCH_WORDS,
    SNAP_CONTROL = SNAP_RETURNS + CONS32_RETURN_WORDS,
    SNAP_DISPATCH = SNAP_CONTROL + CONS32_CONTROL_WORDS,
    SNAP_END = SNAP_DISPATCH + CONS32_DISPATCH_WORDS
};

_Static_assert(SNAP_END == CONS32_CPU_SNAPSHOT_WORDS, "Snapshot field count");

void cons32_cpu_save(const void *state, uint64_t *words)
{
    const Cpu *cpu = state;
    const ExecutionState *exec = &cpu->exec;
    words[SNAP_PC] = exec->pc;
    words[SNAP_PHASE] = exec->phase;
    words[SNAP_FLAGS] = exec->flags;
    words[SNAP_FAULT] = exec->fault;
    words[SNAP_A_OPERAND] = exec->a_operand;
    words[SNAP_M_OPERAND] = exec->m_operand;
    words[SNAP_BUS_WAITED] = exec->bus_waited;
    words[SNAP_INSTRUCTION] = exec->instruction;
    words[SNAP_CLOCKS] = exec->clocks;
    words[SNAP_RETURN_DEPTH] = exec->return_depth;
    words[SNAP_DISPATCH_INDEX] = exec->dispatch_index;
    words[SNAP_DISPATCH_TARGET] = exec->dispatch_target;
    for (uint32_t i = 0; i < CONS32_SCRATCH_WORDS; i++) {
        words[SNAP_A + i] = exec->a[i];
        words[SNAP_M + i] = exec->m[i];
    }
    for (uint32_t i = 0; i < CONS32_RETURN_WORDS; i++) {
        words[SNAP_RETURNS + i] = exec->returns[i];
    }
    for (uint32_t i = 0; i < CONS32_CONTROL_WORDS; i++) {
        words[SNAP_CONTROL + i] = cpu->control[i];
    }
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        words[SNAP_DISPATCH + i] = cpu->dispatch[i];
    }
}

uint32_t cons32_cpu_restore(void *state, const uint64_t *words)
{
    if (words[SNAP_PC] >= CONS32_CONTROL_WORDS || words[SNAP_PHASE] > CONS32_BUS_WAIT ||
        words[SNAP_FLAGS] > 7 || words[SNAP_FAULT] > CONS32_MICRO_TRAP ||
        words[SNAP_A_OPERAND] > UINT32_MAX || words[SNAP_M_OPERAND] > UINT32_MAX ||
        words[SNAP_BUS_WAITED] > UINT32_MAX || words[SNAP_RETURN_DEPTH] > CONS32_RETURN_WORDS ||
        words[SNAP_DISPATCH_INDEX] >= CONS32_DISPATCH_WORDS ||
        words[SNAP_DISPATCH_TARGET] >= CONS32_CONTROL_WORDS ||
        ((words[SNAP_PHASE] == CONS32_FAULTED) != (words[SNAP_FAULT] != CONS32_NO_FAULT))) {
        return 0;
    }

    ExecutionState exec = {
        .pc = (uint32_t)words[SNAP_PC],
        .phase = (uint32_t)words[SNAP_PHASE],
        .flags = (uint32_t)words[SNAP_FLAGS],
        .fault = (uint32_t)words[SNAP_FAULT],
        .a_operand = (uint32_t)words[SNAP_A_OPERAND],
        .m_operand = (uint32_t)words[SNAP_M_OPERAND],
        .bus_waited = (uint32_t)words[SNAP_BUS_WAITED],
        .instruction = words[SNAP_INSTRUCTION],
        .clocks = words[SNAP_CLOCKS],
        .return_depth = (uint8_t)words[SNAP_RETURN_DEPTH],
        .dispatch_index = (uint8_t)words[SNAP_DISPATCH_INDEX],
        .dispatch_target = (uint16_t)words[SNAP_DISPATCH_TARGET],
    };
    bool decoded = cons32_decode(exec.instruction, &exec.decoded);
    if ((!decoded && !(exec.phase == CONS32_FAULTED && exec.fault == CONS32_BAD_INSTRUCTION)) ||
        (exec.phase == CONS32_LOOKUP && exec.decoded.kind != MICRO_DISPATCH) ||
        (exec.phase == CONS32_HALTED &&
         (exec.decoded.kind != MICRO_JUMP || exec.decoded.operation != JUMP_HALT)) ||
        (exec.fault == CONS32_MICRO_TRAP &&
         (exec.decoded.kind != MICRO_JUMP || exec.decoded.operation != JUMP_TRAP)) ||
        (exec.phase == CONS32_BUS_WAIT &&
         (exec.pc == CONS32_CONTROL_WORDS - 1 || exec.decoded.kind != MICRO_ALU ||
          (exec.decoded.operation != ALU_LOAD && exec.decoded.operation != ALU_STORE)))) {
        return 0;
    }

    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        if (words[SNAP_DISPATCH + i] > CONS32_DISPATCH_UNSET) {
            return 0;
        }
        dispatch[i] = (uint16_t)words[SNAP_DISPATCH + i];
    }
    for (uint32_t i = 0; i < CONS32_SCRATCH_WORDS; i++) {
        if (words[SNAP_A + i] > UINT32_MAX || words[SNAP_M + i] > UINT32_MAX) {
            return 0;
        }
        exec.a[i] = (uint32_t)words[SNAP_A + i];
        exec.m[i] = (uint32_t)words[SNAP_M + i];
    }
    for (uint32_t i = 0; i < CONS32_RETURN_WORDS; i++) {
        if (words[SNAP_RETURNS + i] >= CONS32_CONTROL_WORDS) {
            return 0;
        }
        exec.returns[i] = (uint8_t)words[SNAP_RETURNS + i];
    }
    if (!cons32_cpu_load_program(state, words + SNAP_CONTROL, dispatch)) {
        return 0;
    }
    ((Cpu *)state)->exec = exec;
    return 1;
}
