#include "units.h"

static bool plain_datapath(const Microinstruction *ins)
{
    bool plain_dest = ins->dest_kind == DEST_NONE || ins->dest_kind == DEST_A ||
                      (ins->dest_kind == DEST_M_SPACE && ins->dest < CONS32_M_WORDS);
    return ins->l == L_A && ins->m <= M_FOUR && plain_dest && ins->stack == STACK_NONE &&
           ins->mem == MEM_NONE && ins->seq != SEQ_NATIVE;
}

/* Tasks 4 and 5 replace these stubs with the bus, stack and fetch units. */

UnitStatus unit_entry_check(const Cpu *cpu, const Microinstruction *ins)
{
    (void)cpu;
    if (!plain_datapath(ins)) {
        return (UnitStatus){UNIT_FAULT, CONS32_BAD_INSTRUCTION};
    }
    return (UnitStatus){UNIT_OK, 0};
}

UnitStatus unit_poll(Cpu *cpu, const Microinstruction *ins, uint64_t response)
{
    (void)cpu;
    (void)ins;
    (void)response;
    return (UnitStatus){UNIT_OK, 0};
}

uint32_t unit_read_l(const Cpu *cpu, const Microinstruction *ins)
{
    return cpu->exec.a[ins->a];
}

uint32_t unit_read_m(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->m) {
    case M_ONE: return 1;
    case M_FOUR: return 4;
    case M_ZERO: return 0;
    default: return cpu->exec.m[ins->m];
    }
}

void unit_apply(Cpu *cpu, const Microinstruction *ins, DatapathResult *result)
{
    (void)cpu;
    (void)ins;
    (void)result;
}

UnitStatus unit_native(Cpu *cpu, const Microinstruction *ins, uint32_t *next)
{
    (void)cpu;
    (void)ins;
    *next = 0;
    return (UnitStatus){UNIT_FAULT, CONS32_BAD_INSTRUCTION};
}
