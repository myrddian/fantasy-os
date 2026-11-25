#ifndef CONS32_COMPONENTS_H
#define CONS32_COMPONENTS_H

#include "cons32.h"
#include <stdbool.h>

enum micro_class { MICRO_ALU, MICRO_JUMP, MICRO_DISPATCH, MICRO_BYTE };
enum alu_operation { ALU_A, ALU_M, ALU_ADD, ALU_SUB, ALU_AND, ALU_OR, ALU_XOR, ALU_NOT };
enum memory_operation { ALU_LOAD = 8, ALU_STORE };
enum byte_operation { BYTE_EXTRACT, BYTE_DEPOSIT };
enum jump_operation {
    JUMP_ALWAYS,
    JUMP_Z,
    JUMP_NZ,
    JUMP_N,
    JUMP_NN,
    JUMP_C,
    JUMP_NC,
    JUMP_HALT = 8,
    JUMP_CALL,
    JUMP_RETURN,
    JUMP_TRAP
};

#define MICRO_HALT_WORD (UINT64_C(1) << 46 | UINT64_C(8) << 42)

typedef struct {
    uint32_t value;
    uint32_t flags;
} DatapathResult;

typedef struct {
    uint32_t kind, operation, a, m, destination, position, width, target, lanes;
} Microinstruction;

DatapathResult cons32_alu(enum alu_operation operation, uint32_t a, uint32_t m);
/* Signals must describe a valid operation and a field wholly within the word. */
DatapathResult cons32_byte(enum byte_operation operation, uint32_t a, uint32_t m, uint32_t position,
                           uint32_t width);
bool cons32_decode(uint64_t word, Microinstruction *out);
bool cons32_jump_taken(enum jump_operation operation, uint32_t flags);

#endif
