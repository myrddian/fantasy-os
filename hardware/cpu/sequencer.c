#include "sequencer.h"
#include "units.h"

#define LAST_MICRO_ADDRESS (CONS32_CONTROL_WORDS - 1u)
#define LAST_DISPATCH_INDEX (CONS32_DISPATCH_WORDS - 1u)

static void load_mir(Cpu *cpu, uint32_t address)
{
    ExecutionState *exec = &cpu->exec;
    exec->pc = address;
    exec->mir = cpu->control[address];
    exec->mir_valid = cons32_decode(exec->mir, &exec->decoded);
}

static uint32_t fault_edge(Cpu *cpu, uint32_t fault)
{
    cpu->exec.phase = CONS32_FAULTED;
    cpu->exec.fault = fault;
    cpu->exec.clocks++;
    cpu->bus = (BusState){0};
    return CONS32_TRAPPED;
}

/* Entering vectors 1-4 suppresses the microword. The vector word executes on the next edge. */
static uint32_t vector_edge(Cpu *cpu, uint32_t vector)
{
    load_mir(cpu, vector);
    cpu->exec.clocks++;
    return CONS32_ADVANCED;
}

static bool sequencing_taken(const Microinstruction *ins, uint32_t flags)
{
    return ins->seq != SEQ_NEXT && cons32_condition(ins->cond, flags);
}

/* Fault point 1 for the faults the sequencer owns, evaluated on the taken path. */
static uint32_t sequencing_fault(const Cpu *cpu, const Microinstruction *ins)
{
    const ExecutionState *exec = &cpu->exec;
    bool taken = sequencing_taken(ins, exec->flags);
    bool needs_next = !taken || ins->seq == SEQ_CALL;

    if (needs_next && exec->pc == LAST_MICRO_ADDRESS) {
        return CONS32_PC_OVERFLOW;
    }
    if (taken && ins->seq == SEQ_CALL && exec->return_depth == CONS32_RETURN_WORDS) {
        return CONS32_RETURN_OVERFLOW;
    }
    if (taken && ins->seq == SEQ_RET && exec->return_depth == 0) {
        return CONS32_RETURN_UNDERFLOW;
    }
    return CONS32_NO_FAULT;
}

static uint32_t dispatch_index(const Microinstruction *ins, uint32_t m)
{
    return ((m >> ins->position) & (UINT32_MAX >> (32 - ins->width))) + ins->target;
}

/* Fault point 2 for the faults the sequencer owns. Returns the fault, or None. */
static uint32_t retire_fault(const Cpu *cpu, const Microinstruction *ins, uint32_t m)
{
    if (!sequencing_taken(ins, cpu->exec.flags)) {
        return CONS32_NO_FAULT;
    }
    if (ins->seq == SEQ_DISPATCH) {
        uint32_t index = dispatch_index(ins, m);
        if (index > LAST_DISPATCH_INDEX) {
            return CONS32_DISPATCH_OVERFLOW;
        }
        if (cpu->dispatch[index] == CONS32_DISPATCH_UNSET) {
            return CONS32_DISPATCH_MISSING;
        }
    }
    return ins->seq == SEQ_TRAP ? CONS32_MICRO_TRAP : CONS32_NO_FAULT;
}

static void write_destination(ExecutionState *exec, const Microinstruction *ins, uint32_t value)
{
    if (ins->dest_kind == DEST_A) {
        exec->a[ins->dest] = value;
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest < CONS32_M_WORDS) {
        exec->m[ins->dest] = value;
    }
}

/* Where a microword that is not retiring a NATIVE dispatch goes next. */
static uint32_t next_address(Cpu *cpu, const Microinstruction *ins, uint32_t m)
{
    ExecutionState *exec = &cpu->exec;
    if (!sequencing_taken(ins, exec->flags)) {
        return exec->pc + 1;
    }
    switch (ins->seq) {
    case SEQ_JUMP: return ins->target;
    case SEQ_CALL:
        exec->returns[exec->return_depth++] = (uint16_t)(exec->pc + 1);
        return ins->target;
    case SEQ_RET: return exec->returns[--exec->return_depth];
    case SEQ_DISPATCH:
        exec->dispatch_index = dispatch_index(ins, m);
        return cpu->dispatch[exec->dispatch_index];
    default: return exec->pc + 1;
    }
}

/* Retires the MIR. All requirements are met and no fault applies. */
static uint32_t retire(Cpu *cpu, const Microinstruction *ins, uint32_t l, uint32_t m,
                       uint32_t loaded, DatapathResult result)
{
    ExecutionState *exec = &cpu->exec;
    uint32_t next = 0;
    bool wait = false;

    exec->a_operand = l;
    exec->m_operand = m;
    exec->phase = CONS32_EXECUTE;
    unit_apply(cpu, ins, m, loaded, &result);
    write_destination(exec, ins, result.value);
    if (ins->flags) {
        exec->flags = result.flags;
    }
    exec->clocks++;

    if (ins->seq == SEQ_HALT) {
        exec->phase = CONS32_HALTED;
        return CONS32_RETIRED;
    }
    if (ins->seq == SEQ_NATIVE && sequencing_taken(ins, exec->flags)) {
        UnitStatus status = unit_native(cpu, ins, &next);
        if (status.kind == UNIT_FAULT) {
            /* A NATIVE dispatch fault never suppresses the retiring microword. */
            exec->phase = CONS32_FAULTED;
            exec->fault = status.code;
            cpu->bus = (BusState){0};
            return CONS32_RETIRED;
        }
        wait = status.kind == UNIT_STALL;
    } else {
        next = next_address(cpu, ins, m);
    }
    if (wait) {
        exec->phase = CONS32_FETCH; /* Empty MIR. The pc stays on the NATIVE microword. */
    } else {
        load_mir(cpu, next);
    }
    return CONS32_RETIRED;
}

static uint32_t execute_edge(Cpu *cpu, uint64_t response)
{
    ExecutionState *exec = &cpu->exec;
    const Microinstruction *ins = &exec->decoded;

    if (!exec->mir_valid) {
        return fault_edge(cpu, CONS32_BAD_INSTRUCTION);
    }
    UnitStatus entry = unit_entry_check(cpu, ins);
    if (entry.kind == UNIT_FAULT) {
        return fault_edge(cpu, entry.code);
    }
    uint32_t fault = sequencing_fault(cpu, ins);
    if (fault != CONS32_NO_FAULT) {
        return fault_edge(cpu, fault);
    }
    if (entry.kind == UNIT_VECTOR) {
        return vector_edge(cpu, entry.code);
    }
    UnitStatus poll = unit_poll(cpu, ins, response);
    if (poll.kind == UNIT_FAULT) {
        return fault_edge(cpu, poll.code);
    }
    if (poll.kind == UNIT_STALL) {
        exec->clocks++;
        return CONS32_ADVANCED;
    }

    uint32_t l = unit_read_l(cpu, ins);
    uint32_t m = unit_read_m(cpu, ins);
    fault = retire_fault(cpu, ins, m);
    if (fault != CONS32_NO_FAULT) {
        return fault_edge(cpu, fault);
    }
    DatapathResult result = cons32_alu(ins->alu, l, m, ins->position, ins->width);
    return retire(cpu, ins, l, m, poll.code, result);
}

uint32_t cons32_sequencer_edge(Cpu *cpu, uint64_t response)
{
    ExecutionState *exec = &cpu->exec;
    if (exec->phase == CONS32_HALTED || exec->phase == CONS32_FAULTED) {
        return CONS32_IDLE;
    }
    if (exec->phase == CONS32_FETCH) {
        /* Reset fill. Task 5 distinguishes a NATIVE opcode wait here. */
        load_mir(cpu, exec->pc);
        exec->phase = CONS32_EXECUTE;
        exec->clocks++;
        return CONS32_ADVANCED;
    }
    return execute_edge(cpu, response);
}
