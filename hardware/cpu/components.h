/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPONENTS_H
#define CONS32_COMPONENTS_H

#include "cons32.h"
#include <stdbool.h>

enum seq {
    SEQ_NEXT, SEQ_JUMP, SEQ_CALL, SEQ_RET, SEQ_NATIVE, SEQ_DISPATCH, SEQ_HALT, SEQ_TRAP, SEQ_WAIT_IRQ
};
enum cond { COND_ALWAYS, COND_Z, COND_NZ, COND_N, COND_NN, COND_C, COND_NC };
enum alu_operation {
    ALU_PASS_L,
    ALU_PASS_M,
    ALU_ADD,
    ALU_SUB,
    ALU_AND,
    ALU_OR,
    ALU_XOR,
    ALU_NOT,
    ALU_SHL,
    ALU_SHR,
    ALU_SAR,
    ALU_MUL,
    ALU_EXTRACT,
    ALU_DEPOSIT
};
/* L_DEEP and the DEEP and XCHG destinations take their depth from A_ADDR (ADR 0033). */
enum l_source { L_A, L_TOS, L_NOS, L_DEEP };
enum m_source {
    M_ZERO = 16,
    M_ONE,
    M_FOUR,
    M_TOS,
    M_NOS,
    M_NEXT_WORD,
    M_NPC,
    M_IR,
    M_DSP,
    M_RSP,
    M_RPOP,
    M_IE,
    M_FAULT_ADDRESS,
    M_IR_ADDRESS,
    M_CTX,
    M_FAULT_PC
};
enum dest_kind { DEST_NONE, DEST_A, DEST_M_SPACE };
enum m_dest {
    DEST_TOS = 16,
    DEST_NOS,
    DEST_NPC,
    DEST_DSP,
    DEST_RSP,
    DEST_RPUSH,
    DEST_DS_LIMIT,
    DEST_DS_BASE,
    DEST_RS_LIMIT,
    DEST_RS_BASE,
    DEST_IE,
    DEST_FAULT_VECTOR,
    DEST_MRET_CLEAR,
    DEST_CTX,
    DEST_DEEP,
    DEST_XCHG
};
enum stack_operation { STACK_NONE, STACK_PUSH, STACK_POP, STACK_POP2 };
enum memory_operation { MEM_NONE, MEM_LOAD, MEM_STORE, MEM_LOADB, MEM_STOREB };

#define MICRO_HALT_WORD (UINT64_C(6) << 60)
#define MICRO_WAIT_IRQ_WORD ((UINT64_C(8) << 60) | (UINT64_C(16) << 26))

typedef struct {
    uint32_t value;
    uint32_t flags;
} DatapathResult;

/* width holds the field width itself (the encoded WIDTH - 1 plus one). */
typedef struct {
    uint16_t target;
    uint8_t seq, cond, alu, l, a, m, dest_kind, dest, stack, mem, flags, position, width;
    uint8_t stack_depth, stack_buffer_depth, deep;
} Microinstruction;

/* EXTRACT and DEPOSIT need position + width <= 32. Other operations ignore both. */
DatapathResult cons32_alu(enum alu_operation operation, uint32_t l, uint32_t m, uint32_t position,
                          uint32_t width);
bool cons32_decode(uint64_t word, Microinstruction *out);
bool cons32_condition(enum cond condition, uint32_t flags);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
