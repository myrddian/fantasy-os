#include "sequencer.h"

#include "context.h"
#include "units.h"

#define LAST_MICRO_ADDRESS (CONS32_CONTROL_WORDS - 1u)
#define LAST_DISPATCH_INDEX (CONS32_DISPATCH_WORDS - 1u)
#define MEMORY_ERROR_VECTOR UINT32_C(7)

static void load_mir(Cpu *cpu, uint32_t address)
{
    ExecutionState *exec = &cpu->exec;
    exec->pc = address;
    exec->mir = cpu->control[address];
    exec->mir_valid = cons32_decode_profile(exec->mir, exec->profile, &exec->decoded);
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
    cpu->exec.phase = CONS32_EXECUTE;
    unit_prefetch(cpu);
    cpu->exec.clocks++;
    return CONS32_ADVANCED;
}

/* ABI v7: a Memory_Error enters vector 7 in native mode with FAULT_VECTOR set. */
static bool memory_vectored(const Cpu *cpu, uint32_t fault)
{
    return fault == CONS32_MEMORY_ERROR && cpu->fetch.native_mode && cpu->exec.fault_vector;
}

/*
 * A fault of the microword in the MIR. address is the bus address of the failed access when the
 * fault is Memory_Error. Vector 7 suppresses the microword like vectors 1-4 and latches address.
 */
static uint32_t microword_fault(Cpu *cpu, uint32_t fault, uint32_t address, uint32_t refusal)
{
    if (!memory_vectored(cpu, fault)) {
        return fault_edge(cpu, fault);
    }
    cpu->exec.fault_address = address;
    cpu->exec.fault_cause = refusal;
    unit_abandon(cpu);
    return vector_edge(cpu, MEMORY_ERROR_VECTOR);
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

/* Fault point 2, except the NATIVE dispatch step. Returns the fault, or None. */
static uint32_t retire_fault(const Cpu *cpu, const Microinstruction *ins, uint32_t m)
{
    bool taken = sequencing_taken(ins, cpu->exec.flags);
    if (taken && ins->seq == SEQ_DISPATCH) {
        uint32_t index = dispatch_index(ins, m);
        if (index > LAST_DISPATCH_INDEX) {
            return CONS32_DISPATCH_OVERFLOW;
        }
        if (cpu->dispatch[index] == CONS32_DISPATCH_UNSET) {
            return CONS32_DISPATCH_MISSING;
        }
    }
    UnitStatus unit = unit_retire_check(cpu, ins);
    if (unit.kind == UNIT_FAULT) {
        return unit.code;
    }
    return taken && ins->seq == SEQ_TRAP ? CONS32_MICRO_TRAP : CONS32_NO_FAULT;
}

static void write_destination(ExecutionState *exec, const Microinstruction *ins, uint32_t value)
{
    if (ins->dest_kind == DEST_A) {
        exec->a[ins->dest] = value;
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest < CONS32_M_WORDS) {
        exec->m[ins->dest] = value;
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_IE) {
        exec->ie = value & 1u;
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_FAULT_VECTOR) {
        exec->fault_vector = value & 1u;
    } else if (ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_CTX) {
        context_write(exec, ins->a, value);
    }
}

/*
 * Where a microword that is not retiring a NATIVE dispatch goes next. taken uses the flags from
 * before the edge, since branches test flags committed by earlier microwords.
 */
static uint32_t next_address(Cpu *cpu, const Microinstruction *ins, uint32_t m, bool taken)
{
    ExecutionState *exec = &cpu->exec;
    if (!taken) {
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

/*
 * The NATIVE dispatch step, on the retire edge or a Fetch wait edge. It never suppresses the
 * microword that carried NATIVE. A fault leaves the micro-PC on that microword. A poisoned opcode
 * at NPC enters vector 7 instead when memory_vectored. Without a usable opcode the MIR is empty
 * and the sequencer waits in Fetch, with the micro-PC unchanged.
 */
static void native_step(Cpu *cpu)
{
    ExecutionState *exec = &cpu->exec;
    uint32_t next = 0;
    UnitStatus status = unit_native(cpu, &next);
    switch (status.kind) {
    case UNIT_STALL:
        cpu->fetch.waiting = 1;
        exec->phase = CONS32_FETCH;
        break;
    case UNIT_FAULT:
        cpu->fetch.waiting = 0;
        if (memory_vectored(cpu, status.code)) {
            exec->fault_address = cpu->fetch.npc;
            exec->fault_cause = 0;
            exec->phase = CONS32_EXECUTE;
            load_mir(cpu, MEMORY_ERROR_VECTOR);
            break;
        }
        exec->phase = CONS32_FAULTED;
        exec->fault = status.code;
        cpu->bus = (BusState){0};
        break;
    default:
        cpu->fetch.waiting = 0;
        exec->phase = CONS32_EXECUTE;
        load_mir(cpu, next);
        break;
    }
}

/* Retires the MIR. All requirements are met and no fault applies. */
static uint32_t retire(Cpu *cpu, const Microinstruction *ins, uint32_t l, uint32_t m,
                       uint32_t loaded, bool refused, DatapathResult result)
{
    ExecutionState *exec = &cpu->exec;
    bool taken = sequencing_taken(ins, exec->flags);

    exec->a_operand = l;
    exec->m_operand = m;
    exec->phase = CONS32_EXECUTE;
    unit_apply(cpu, ins, m, loaded, refused, &result);
    write_destination(exec, ins, result.value);
    if (ins->flags) {
        exec->flags = result.flags;
    }
    exec->clocks++;

    if (ins->seq == SEQ_HALT) {
        exec->phase = CONS32_HALTED;
        unit_halt(cpu);
        return CONS32_RETIRED;
    }
    /*
     * ABI v7: DEST MRET_CLEAR empties the micro-return stack at the end of the microword. ins is
     * the MIR, which loading the next microword replaces, so the test comes first.
     */
    bool clears = ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_MRET_CLEAR;
    if (ins->seq == SEQ_NATIVE && taken) {
        native_step(cpu);
    } else {
        load_mir(cpu, next_address(cpu, ins, m, taken));
    }
    if (clears) {
        exec->return_depth = 0;
    }
    if (exec->phase != CONS32_FAULTED) {
        unit_prefetch(cpu);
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
    BusOutcome ended = unit_sample(cpu, response);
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
    UnitStatus poll = unit_poll(cpu, ins, ended);
    if (poll.kind == UNIT_FAULT) {
        return microword_fault(cpu, poll.code, ended.address, ended.refusal);
    }
    if (poll.kind == UNIT_STALL) {
        exec->phase = unit_prefetch(cpu) ? CONS32_BUS_WAIT : CONS32_EXECUTE;
        exec->clocks++;
        return CONS32_ADVANCED;
    }

    uint32_t l = unit_read_l(cpu, ins);
    uint32_t m = unit_operand_m(cpu, ins, poll.code);
    /* The only Memory_Error here is a poisoned NEXT_WORD, the word at NPC. */
    fault = retire_fault(cpu, ins, m);
    if (fault != CONS32_NO_FAULT) {
        return microword_fault(cpu, fault, cpu->fetch.npc, 0);
    }
    DatapathResult result = cons32_alu(ins->alu, l, m, ins->position, ins->width);
    return retire(cpu, ins, l, m, poll.code, ended.refusal != 0, result);
}

/* The MIR is empty while a NATIVE dispatch waits for its opcode. */
static uint32_t wait_edge(Cpu *cpu, uint64_t response)
{
    (void)unit_sample(cpu, response);
    native_step(cpu);
    cpu->exec.clocks++;
    if (cpu->exec.phase == CONS32_FAULTED) {
        return CONS32_TRAPPED;
    }
    unit_prefetch(cpu);
    return CONS32_ADVANCED;
}

uint32_t cons32_sequencer_edge(Cpu *cpu, uint64_t response)
{
    ExecutionState *exec = &cpu->exec;
    if (exec->phase == CONS32_HALTED || exec->phase == CONS32_FAULTED) {
        return CONS32_IDLE;
    }
    if (exec->phase == CONS32_FETCH) {
        if (cpu->fetch.waiting) {
            return wait_edge(cpu, response);
        }
        /* Reset fill. */
        load_mir(cpu, exec->pc);
        exec->phase = CONS32_EXECUTE;
        exec->clocks++;
        return CONS32_ADVANCED;
    }
    return execute_edge(cpu, response);
}
