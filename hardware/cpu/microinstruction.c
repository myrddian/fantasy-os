#include "components.h"

bool cons32_decode(uint64_t word, Microinstruction *out)
{
    Microinstruction ins = {
        .kind = (word >> 46) & 3u,
        .operation = (word >> 42) & 15u,
        .a = (word >> 38) & 15u,
        .m = (word >> 33) & 31u,
        .destination = (word >> 27) & 63u,
        .position = (word >> 22) & 31u,
        .width = ((word >> 17) & 31u) + 1u,
        .target = word & 255u,
        .lanes = (word >> 13) & 15u,
    };

    if ((word >> 48) || (word & UINT64_C(0x1f00)) ||
        (ins.lanes != 0 && !(ins.kind == MICRO_ALU && ins.operation == ALU_STORE))) {
        return false;
    }

    switch (ins.kind) {
    case MICRO_ALU:
        if (ins.operation > ALU_STORE || ins.position != 0 || ins.width != 1 || ins.target != 0 ||
            (ins.operation == ALU_LOAD && ins.m != 0) ||
            (ins.operation == ALU_STORE && (ins.destination != 0 || ins.lanes == 0))) {
            return false;
        }
        break;
    case MICRO_BYTE:
        if (ins.operation > BYTE_DEPOSIT || ins.position + ins.width > 32 || ins.target != 0) {
            return false;
        }
        break;
    case MICRO_JUMP:
        if (ins.a || ins.m || ins.destination || ins.position || ins.width != 1) {
            return false;
        }
        if (ins.operation > JUMP_NC && ins.operation != JUMP_CALL && ins.operation != JUMP_TRAP &&
            !((ins.operation == JUMP_HALT || ins.operation == JUMP_RETURN) && ins.target == 0)) {
            return false;
        }
        break;
    case MICRO_DISPATCH:
        if (ins.operation != 0 || ins.a || ins.destination || ins.width > 8 ||
            ins.position + ins.width > 32) {
            return false;
        }
        break;
    }

    if (ins.m > 17 || ins.destination > 32) {
        return false;
    }
    *out = ins;
    return true;
}

bool cons32_jump_taken(enum jump_operation operation, uint32_t flags)
{
    switch (operation) {
    case JUMP_ALWAYS:
        return true;
    case JUMP_Z:
        return (flags & CONS32_ZERO) != 0;
    case JUMP_NZ:
        return (flags & CONS32_ZERO) == 0;
    case JUMP_N:
        return (flags & CONS32_NEGATIVE) != 0;
    case JUMP_NN:
        return (flags & CONS32_NEGATIVE) == 0;
    case JUMP_C:
        return (flags & CONS32_CARRY) != 0;
    case JUMP_NC:
        return (flags & CONS32_CARRY) == 0;
    case JUMP_HALT:
    case JUMP_CALL:
    case JUMP_RETURN:
    case JUMP_TRAP:
        return false;
    }
    return false;
}
