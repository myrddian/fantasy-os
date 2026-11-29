#include "native_decode.h"

#define LONG_PREFIX UINT32_C(0xfe)
#define BYTE_MASK UINT32_C(0xff)

typedef enum {
    NO_OPERAND,
    SIGNED_BYTE,
    BRANCH_DELTA,
    STACK_DEPTH,
    FRAME_BYTES,
    FRAME_OFFSET,
    CONTEXT_SELECTOR,
} OperandKind;

static OperandKind operand_kind(uint32_t opcode)
{
    switch (opcode) {
    case 0x01:
        return SIGNED_BYTE; /* LIT */
    case 0x0e:              /* JMP */
    case 0x0f:              /* JZ */
    case 0x10:
        return BRANCH_DELTA; /* CALL */
    case 0x2d: /* PICK */
    case 0x49: /* XCH */
    case 0x4a:
        return STACK_DEPTH; /* PUT */
    case 0x30:
        return FRAME_BYTES; /* ENTER */
    case 0x32:              /* LDL */
    case 0x33:              /* STL */
    case 0x34:
        return FRAME_OFFSET; /* LEAL */
    case 0x39:               /* RDCTX */
    case 0x3a:
        return CONTEXT_SELECTOR; /* WRCTX */
    default:
        return NO_OPERAND;
    }
}

bool native_operand_opcode(uint32_t opcode)
{
    return operand_kind(opcode) != NO_OPERAND;
}

uint32_t native_dispatch_index(const NativeInstruction *instruction)
{
    bool far = operand_kind(instruction->opcode) == STACK_DEPTH &&
               instruction->operand > NATIVE_NEAR_DEPTH;
    return instruction->opcode + (far ? NATIVE_FAR_DISPATCH : 0u);
}

static uint32_t decode_short(OperandKind kind, uint32_t byte, uint32_t pc)
{
    /* Unsigned arithmetic gives a sign-extended byte and modulo-2^32 control addresses. */
    uint32_t signed_byte = (byte ^ UINT32_C(0x80)) - UINT32_C(0x80);
    switch (kind) {
    case SIGNED_BYTE:
        return signed_byte;
    case BRANCH_DELTA:
        return pc + NATIVE_SLOT_BYTES + NATIVE_SLOT_BYTES * signed_byte;
    case FRAME_BYTES:
        return 4u * byte;
    case FRAME_OFFSET:
        return 0u - 4u * (byte + 1u);
    default:
        return byte;
    }
}

bool native_decode_header(uint32_t slot, uint32_t pc, NativeInstruction *instruction)
{
    uint32_t opcode = slot & BYTE_MASK;
    uint32_t byte = slot >> 8;
    if (opcode == LONG_PREFIX) {
        if (!native_operand_opcode(byte)) {
            return false;
        }
        *instruction =
            (NativeInstruction){.opcode = byte, .length = NATIVE_LONG_BYTES, .has_operand = true};
        return true;
    }

    OperandKind kind = operand_kind(opcode);
    if (opcode > NATIVE_LAST_OPCODE || (kind == NO_OPERAND && byte != 0)) {
        return false;
    }
    *instruction = (NativeInstruction){.opcode = opcode,
                                       .length = NATIVE_SLOT_BYTES,
                                       .operand = decode_short(kind, byte, pc),
                                       .has_operand = kind != NO_OPERAND};
    return true;
}
