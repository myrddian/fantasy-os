#include "components.h"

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

uint32_t cons32_cpu_abi_version(void)
{
    return CONS32_ABI_VERSION;
}
uint32_t cons32_cpu_size(void)
{
    return (uint32_t)sizeof(Cpu);
}
uint32_t cons32_cpu_alignment(void)
{
    return (uint32_t)_Alignof(Cpu);
}

void cons32_cpu_init(void *state)
{
    Cpu *cpu = state;
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        cpu->control[address] = MICRO_HALT_WORD;
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        cpu->dispatch[address] = CONS32_DISPATCH_UNSET;
    }
    cons32_cpu_reset(cpu);
}

void cons32_cpu_reset(void *state)
{
    Cpu *cpu = state;
    cpu->exec = (ExecutionState){.phase = CONS32_FETCH};
}

uint32_t cons32_cpu_load_program(void *state, const uint64_t *control, const uint16_t *dispatch)
{
    Cpu *cpu = state;
    Microinstruction decoded;
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        if (!cons32_decode(control[address], &decoded)) {
            return 0;
        }
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        if (dispatch[address] > CONS32_DISPATCH_UNSET) {
            return 0;
        }
    }
    for (uint32_t address = 0; address < CONS32_CONTROL_WORDS; address++) {
        cpu->control[address] = control[address];
    }
    for (uint32_t address = 0; address < CONS32_DISPATCH_WORDS; address++) {
        cpu->dispatch[address] = dispatch[address];
    }
    cons32_cpu_reset(cpu);
    return 1;
}

static bool can_write_store(uint32_t phase)
{
    return phase == CONS32_FETCH || phase == CONS32_HALTED || phase == CONS32_FAULTED;
}

uint32_t cons32_cpu_write_control(void *state, uint32_t address, uint64_t word)
{
    Cpu *cpu = state;
    Microinstruction decoded;
    if (address >= CONS32_CONTROL_WORDS || !can_write_store(cpu->exec.phase) ||
        !cons32_decode(word, &decoded)) {
        return 0;
    }
    cpu->control[address] = word;
    return 1;
}

uint32_t cons32_cpu_write_dispatch(void *state, uint32_t address, uint32_t target)
{
    Cpu *cpu = state;
    if (address >= CONS32_DISPATCH_WORDS || target > CONS32_DISPATCH_UNSET ||
        !can_write_store(cpu->exec.phase)) {
        return 0;
    }
    cpu->dispatch[address] = (uint16_t)target;
    return 1;
}

uint64_t cons32_cpu_read_control(const void *state, uint32_t address)
{
    const Cpu *cpu = state;
    return address < CONS32_CONTROL_WORDS ? cpu->control[address] : 0;
}

uint32_t cons32_cpu_read_dispatch(const void *state, uint32_t address)
{
    const Cpu *cpu = state;
    return address < CONS32_DISPATCH_WORDS ? cpu->dispatch[address] : 0;
}

uint32_t cons32_cpu_read_scratch(const void *state, uint32_t bank, uint32_t address)
{
    const Cpu *cpu = state;
    if (address >= CONS32_SCRATCH_WORDS) {
        return 0;
    }
    switch (bank) {
    case CONS32_A:
        return cpu->exec.a[address];
    case CONS32_M:
        return cpu->exec.m[address];
    default:
        return 0;
    }
}

uint64_t cons32_cpu_observe(const void *state, uint32_t signal)
{
    const Cpu *cpu = state;
    const ExecutionState *exec = &cpu->exec;
    switch (signal) {
    case CONS32_MICRO_PC:
        return exec->pc;
    case CONS32_PHASE:
        return exec->phase;
    case CONS32_FLAGS:
        return exec->flags;
    case CONS32_CLOCKS:
        return exec->clocks;
    case CONS32_FAULT:
        return exec->fault;
    case CONS32_INSTRUCTION:
        return exec->instruction;
    case CONS32_A_OPERAND:
        return exec->a_operand;
    case CONS32_M_OPERAND:
        return exec->m_operand;
    case CONS32_DISPATCH_INDEX:
        return exec->dispatch_index;
    case CONS32_RETURN_DEPTH:
        return exec->return_depth;
    default:
        return 0;
    }
}

static uint32_t fault(ExecutionState *exec, enum cons32_fault reason)
{
    exec->phase = CONS32_FAULTED;
    exec->fault = reason;
    return CONS32_TRAPPED;
}

static void write_scratch(ExecutionState *exec, uint32_t destination, uint32_t value)
{
    if (destination >= 17) {
        exec->m[destination - 17] = value;
    } else if (destination != 0) {
        exec->a[destination - 1] = value;
    }
}

static uint32_t retire(ExecutionState *exec)
{
    const Microinstruction *ins = &exec->decoded;
    uint32_t next_pc = exec->pc + 1;
    if (ins->kind == MICRO_JUMP) {
        switch (ins->operation) {
        case JUMP_HALT:
            exec->phase = CONS32_HALTED;
            return CONS32_RETIRED;
        case JUMP_TRAP:
            return fault(exec, CONS32_MICRO_TRAP);
        case JUMP_CALL:
            if (next_pc >= CONS32_CONTROL_WORDS) {
                return fault(exec, CONS32_PC_OVERFLOW);
            }
            if (exec->return_depth == CONS32_RETURN_WORDS) {
                return fault(exec, CONS32_RETURN_OVERFLOW);
            }
            exec->returns[exec->return_depth++] = (uint8_t)next_pc;
            next_pc = ins->target;
            break;
        case JUMP_RETURN:
            if (exec->return_depth == 0) {
                return fault(exec, CONS32_RETURN_UNDERFLOW);
            }
            next_pc = exec->returns[--exec->return_depth];
            break;
        default:
            if (cons32_jump_taken(ins->operation, exec->flags)) {
                next_pc = ins->target;
            }
            break;
        }
    } else if (ins->kind == MICRO_DISPATCH) {
        next_pc = exec->dispatch_target;
    }

    if (next_pc >= CONS32_CONTROL_WORDS) {
        return fault(exec, CONS32_PC_OVERFLOW);
    }

    if (ins->kind == MICRO_ALU || ins->kind == MICRO_BYTE) {
        if (ins->kind == MICRO_ALU && (ins->operation == ALU_LOAD || ins->operation == ALU_STORE)) {
            exec->bus_waited = 0;
            exec->phase = CONS32_BUS_WAIT;
            return CONS32_ADVANCED;
        }
        DatapathResult result;
        if (ins->kind == MICRO_ALU) {
            result = cons32_alu(ins->operation, exec->a_operand, exec->m_operand);
        } else {
            result = cons32_byte(ins->operation, exec->a_operand, exec->m_operand, ins->position,
                                 ins->width);
        }
        write_scratch(exec, ins->destination, result.value);
        exec->flags = result.flags;
    }

    exec->pc = next_pc;
    exec->phase = CONS32_FETCH;
    return CONS32_RETIRED;
}

uint32_t cons32_cpu_tick(void *state)
{
    return cons32_cpu_tick_bus(state, CONS32_BUS_READY | CONS32_BUS_ERROR);
}

uint32_t cons32_cpu_bus_request(const void *state, uint32_t *address, uint32_t *data,
                                uint32_t *lanes, uint32_t *waited)
{
    const Cpu *cpu = state;
    const ExecutionState *exec = &cpu->exec;
    *address = 0;
    *data = 0;
    *lanes = 0;
    *waited = 0;
    if (exec->phase != CONS32_BUS_WAIT) {
        return CONS32_BUS_IDLE;
    }

    *address = exec->a_operand;
    *waited = exec->bus_waited;
    if (exec->decoded.operation == ALU_LOAD) {
        *lanes = 15;
        return CONS32_BUS_READ;
    }
    *data = exec->m_operand;
    *lanes = exec->decoded.lanes;
    return CONS32_BUS_WRITE;
}

uint32_t cons32_cpu_tick_bus(void *state, uint64_t response)
{
    Cpu *cpu = state;
    ExecutionState *exec = &cpu->exec;
    switch (exec->phase) {
    case CONS32_FETCH:
        exec->clocks++;
        exec->instruction = cpu->control[exec->pc];
        exec->phase = CONS32_READ;
        return CONS32_ADVANCED;
    case CONS32_READ: {
        exec->clocks++;
        if (!cons32_decode(exec->instruction, &exec->decoded)) {
            return fault(exec, CONS32_BAD_INSTRUCTION);
        }
        const Microinstruction *ins = &exec->decoded;
        if (ins->kind != MICRO_JUMP) {
            exec->m_operand = ins->m < CONS32_SCRATCH_WORDS ? exec->m[ins->m] : ins->m - 16;
        }
        if (ins->kind == MICRO_ALU || ins->kind == MICRO_BYTE) {
            exec->a_operand = exec->a[ins->a];
        }
        exec->phase = ins->kind == MICRO_DISPATCH ? CONS32_LOOKUP : CONS32_EXECUTE;
        return CONS32_ADVANCED;
    }
    case CONS32_LOOKUP: {
        exec->clocks++;
        const Microinstruction *ins = &exec->decoded;
        uint32_t field =
            cons32_byte(BYTE_EXTRACT, 0, exec->m_operand, ins->position, ins->width).value;
        uint32_t index = ins->target + field;
        if (index >= CONS32_DISPATCH_WORDS) {
            return fault(exec, CONS32_DISPATCH_OVERFLOW);
        }
        exec->dispatch_index = (uint8_t)index;
        uint16_t target = cpu->dispatch[index];
        if (target == CONS32_DISPATCH_UNSET) {
            return fault(exec, CONS32_DISPATCH_MISSING);
        }
        exec->dispatch_target = target;
        exec->phase = CONS32_EXECUTE;
        return CONS32_ADVANCED;
    }
    case CONS32_EXECUTE:
        exec->clocks++;
        return retire(exec);
    case CONS32_BUS_WAIT:
        exec->clocks++;
        if (!(response & CONS32_BUS_READY)) {
            if (exec->bus_waited != UINT32_MAX) {
                exec->bus_waited++;
            }
            return CONS32_ADVANCED;
        }
        if (response & CONS32_BUS_ERROR) {
            return fault(exec, CONS32_MEMORY_ERROR);
        }
        if (exec->decoded.operation == ALU_LOAD) {
            write_scratch(exec, exec->decoded.destination, (uint32_t)response);
        }
        exec->pc++;
        exec->phase = CONS32_FETCH;
        return CONS32_RETIRED;
    case CONS32_HALTED:
    case CONS32_FAULTED:
    default:
        return CONS32_IDLE;
    }
}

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
