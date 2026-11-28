#include "components.h"

#include "context.h"

static bool indexed_context_valid(const Microinstruction *ins, uint32_t profile, bool writes)
{
    if (profile != CONS32_BUS_PROFILE_V5_1 || ins->alu != ALU_PASS_M ||
        ins->l != L_A || ins->mem != MEM_NONE || ins->m == M_RPOP ||
        (writes && ins->m == M_CTX)) {
        return false;
    }
    if (writes) {
        return (ins->a >= CTX_FAULT_COUNT && ins->a <= CTX_FAULT_CONTROL) ||
               ins->a == CTX_CLOCK_HIGH_LATCH;
    }
    return ins->a >= CTX_FAULT_COUNT && ins->a <= CTX_FAULT_CAUSE;
}

static bool valid_fields(const Microinstruction *ins, uint32_t profile)
{
    bool bitfield = ins->alu == ALU_EXTRACT || ins->alu == ALU_DEPOSIT || ins->seq == SEQ_DISPATCH;
    bool uses_rpush = ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_RPUSH;
    uint32_t bus_users = (ins->mem != MEM_NONE) + (ins->m == M_RPOP) + uses_rpush;

    if (ins->alu > ALU_DEPOSIT || ins->l > L_NOS || ins->m > M_CTX ||
        ins->dest_kind > DEST_M_SPACE || ins->mem > MEM_STOREB) {
        return false;
    }
    if ((ins->dest_kind == DEST_NONE && ins->dest != 0) ||
        (ins->dest_kind == DEST_M_SPACE && ins->dest > DEST_CTX)) {
        return false;
    }
    bool writes_context = ins->dest_kind == DEST_M_SPACE && ins->dest == DEST_CTX;
    if ((ins->m == M_CTX || writes_context) &&
        (!indexed_context_valid(ins, profile, writes_context) || uses_rpush)) {
        return false;
    }
    if (bitfield ? ins->position + ins->width > 32 : (ins->position != 0 || ins->width != 1)) {
        return false;
    }
    /*
     * An own bus transaction completes before a fault point 2 fault on the retire edge (TRAP,
     * DISPATCH, a poisoned NEXT_WORD), so it may not share a microword with any of them.
     */
    bool retire_faults = ins->seq == SEQ_TRAP || ins->seq == SEQ_DISPATCH || ins->m == M_NEXT_WORD;
    if (bus_users > 1 || (bus_users == 1 && retire_faults)) {
        return false;
    }
    return !(ins->dest_kind == DEST_M_SPACE &&
             (ins->dest == DEST_DSP || ins->dest == DEST_DS_BASE) && ins->stack != STACK_NONE);
}

static bool valid_sequencing(uint64_t word, const Microinstruction *ins)
{
    if (ins->seq > SEQ_TRAP || ins->cond > COND_NC ||
        (ins->cond != COND_ALWAYS && ins->seq == SEQ_NEXT)) {
        return false;
    }
    switch (ins->seq) {
    case SEQ_HALT: return word == MICRO_HALT_WORD;
    case SEQ_RET:
    case SEQ_NATIVE: return ins->target == 0;
    case SEQ_TRAP: return ins->target <= 255;
    case SEQ_DISPATCH:
        return ins->target <= 1023 && ins->width <= 10 && ins->alu != ALU_EXTRACT &&
               ins->alu != ALU_DEPOSIT && ins->mem == MEM_NONE;
    default: return true;
    }
}

bool cons32_decode_profile(uint64_t word, uint32_t profile, Microinstruction *out)
{
    Microinstruction ins = {
        .seq = (word >> 60) & 15u,
        .cond = (word >> 57) & 7u,
        .target = (word >> 45) & 4095u,
        .alu = (word >> 41) & 15u,
        .l = (word >> 39) & 3u,
        .a = (word >> 31) & 255u,
        .m = (word >> 26) & 31u,
        .dest_kind = (word >> 24) & 3u,
        .dest = (word >> 16) & 255u,
        .stack = (word >> 14) & 3u,
        .mem = (word >> 11) & 7u,
        .flags = (word >> 10) & 1u,
        .position = (word >> 5) & 31u,
        .width = (word & 31u) + 1u,
    };

    if (!valid_sequencing(word, &ins) || !valid_fields(&ins, profile)) {
        return false;
    }
    *out = ins;
    return true;
}

bool cons32_decode(uint64_t word, Microinstruction *out)
{
    return cons32_decode_profile(word, CONS32_BUS_PROFILE_LEGACY, out);
}

bool cons32_condition(enum cond condition, uint32_t flags)
{
    switch (condition) {
    case COND_ALWAYS: return true;
    case COND_Z: return (flags & CONS32_ZERO) != 0;
    case COND_NZ: return (flags & CONS32_ZERO) == 0;
    case COND_N: return (flags & CONS32_NEGATIVE) != 0;
    case COND_NN: return (flags & CONS32_NEGATIVE) == 0;
    case COND_C: return (flags & CONS32_CARRY) != 0;
    case COND_NC: return (flags & CONS32_CARRY) == 0;
    }
    return false;
}
