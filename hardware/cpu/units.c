#include "units.h"
#include "bus_unit.h"
#include "stack.h"

/* Sources and destinations that Task 5's fetch and return stack units add. */
static bool fetch_feature(const Microinstruction *ins)
{
    bool source = ins->m == M_NEXT_WORD || ins->m == M_NPC || ins->m == M_IR ||
                  ins->m == M_RSP || ins->m == M_RPOP;
    bool dest = ins->dest_kind == DEST_M_SPACE &&
                (ins->dest == DEST_NPC || ins->dest == DEST_RSP || ins->dest == DEST_RPUSH ||
                 ins->dest == DEST_RS_LIMIT || ins->dest == DEST_RS_BASE);
    return source || dest || ins->seq == SEQ_NATIVE;
}

UnitStatus unit_entry_check(const Cpu *cpu, const Microinstruction *ins)
{
    if (fetch_feature(ins)) {
        return (UnitStatus){UNIT_FAULT, CONS32_BAD_INSTRUCTION};
    }
    uint32_t vector = stack_vector(cpu, ins);
    if (vector != 0) {
        return (UnitStatus){UNIT_VECTOR, vector};
    }
    return (UnitStatus){UNIT_OK, 0};
}

uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->l) {
    case L_TOS: return stack_read(cpu, 1);
    case L_NOS: return stack_read(cpu, 2);
    default: return cpu->exec.a[ins->a];
    }
}

uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->m) {
    case M_ZERO: return 0;
    case M_ONE: return 1;
    case M_FOUR: return 4;
    case M_TOS: return stack_read(cpu, 1);
    case M_NOS: return stack_read(cpu, 2);
    case M_DSP: return cpu->stack.dsp;
    default: return ins->m < CONS32_M_WORDS ? cpu->exec.m[ins->m] : 0;
    }
}

/* Step 4 for MEM: the coherence write-back, then the microword's own transaction. */
static void latch_memory(Cpu *cpu, const Microinstruction *ins, bool own_allowed)
{
    uint32_t m = unit_read_m(cpu, ins);
    uint32_t address =
        cons32_alu(ins->alu, unit_read_l(cpu, ins), m, ins->position, ins->width).value;
    if (stack_write_back(cpu, address) || !own_allowed) {
        return;
    }
    BusRequest request = bus_memory_request(ins, address, m);
    bus_latch(cpu, BUS_OWN, request.command, request.address, request.data, request.lanes);
}

UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, uint64_t response)
{
    BusOutcome ended = bus_sample(cpu, response);
    if (ended.error && ended.purpose != BUS_PREFETCH) {
        return (UnitStatus){UNIT_FAULT, CONS32_MEMORY_ERROR};
    }
    if (ended.purpose == BUS_OWN) {
        return (UnitStatus){UNIT_OK, ended.data};
    }
    stack_settle(cpu, ended.purpose, ended.data);

    /* A fill or spill that ended on this edge is usable from the next one. */
    bool settling = ended.purpose == BUS_FILL || ended.purpose == BUS_SPILL;
    bool ready = stack_ready(cpu, ins);
    bool needs_own = ins->mem != MEM_NONE;
    if (ready && !settling && !needs_own) {
        return (UnitStatus){UNIT_OK, 0};
    }
    if (bus_free(cpu)) {
        if (stack_writing_back(cpu)) {
            stack_continue_write_back(cpu);
        } else if (!ready) {
            stack_request(cpu, ins);
        } else if (needs_own && ended.purpose != BUS_FILL) {
            latch_memory(cpu, ins, !settling);
        }
    }
    cpu->exec.phase = bus_free(cpu) ? CONS32_EXECUTE : CONS32_BUS_WAIT;
    return (UnitStatus){UNIT_STALL, 0};
}

void unit_apply(Cpu *cpu, const Microinstruction *ins, uint32_t m, uint32_t loaded,
                DatapathResult *result)
{
    uint32_t address = result->value;
    if (ins->mem == MEM_LOAD || ins->mem == MEM_LOADB) {
        result->value = bus_loaded_value(ins, address, loaded);
    }
    stack_apply(cpu, ins, result->value);
    if (ins->mem == MEM_STORE || ins->mem == MEM_STOREB) {
        BusRequest store = bus_memory_request(ins, address, m);
        stack_snoop_write(cpu, store.address, store.data, store.lanes);
    }
}

UnitStatus unit_native(Cpu *cpu, const Microinstruction *ins, uint32_t *next)
{
    (void)cpu;
    (void)ins;
    *next = 0;
    return (UnitStatus){UNIT_FAULT, CONS32_BAD_INSTRUCTION};
}
