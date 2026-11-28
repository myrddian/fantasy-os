#ifndef CONS32_NATIVE_DECODE_H
#define CONS32_NATIVE_DECODE_H

#include <stdbool.h>
#include <stdint.h>

#define NATIVE_SLOT_BYTES UINT32_C(2)
#define NATIVE_LONG_BYTES UINT32_C(6)
#define NATIVE_LAST_OPCODE UINT32_C(0xfd)

typedef struct {
    uint32_t opcode, length, operand;
    bool has_operand;
} NativeInstruction;

/* A valid long header supplies its opcode and length. Fetch supplies its two operand slots. */
bool native_decode_header(uint32_t slot, uint32_t pc, NativeInstruction *instruction);
bool native_operand_opcode(uint32_t opcode);

#endif
