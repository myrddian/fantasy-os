#include "components.h"

DatapathResult cons32_alu(enum alu_operation operation, uint32_t a, uint32_t m)
{
    uint32_t value = 0;
    uint32_t flags = 0;

    switch (operation) {
    case ALU_A: value = a; break;
    case ALU_M: value = m; break;
    case ALU_ADD:
        value = a + m;
        if (value < a) flags |= CONS32_CARRY;
        break;
    case ALU_SUB:
        value = a - m;
        if (a >= m) flags |= CONS32_CARRY;
        break;
    case ALU_AND: value = a & m; break;
    case ALU_OR: value = a | m; break;
    case ALU_XOR: value = a ^ m; break;
    case ALU_NOT: value = ~a; break;
    }

    if (value == 0) flags |= CONS32_ZERO;
    if (value >> 31) flags |= CONS32_NEGATIVE;
    return (DatapathResult){value, flags};
}
