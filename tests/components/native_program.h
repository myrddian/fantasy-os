/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_NATIVE_PROGRAM_H
#define CONS32_TEST_NATIVE_PROGRAM_H

#include "stack_program.h"

/* Native opcodes from native-v1. NOP (2) is DUP's slot, used only where DUP is not needed. */
enum {
    OP_HALT = 0x00,
    OP_LIT = 0x01,
    OP_DUP = 0x02,
    OP_ADD = 0x05,
    OP_STORE = 0x0D,
    OP_JMP = 0x0E,
    OP_CALL = 0x10,
    OP_RET = 0x11
};

#define HANDLERS 0x20u

static inline Microinstruction with_seq(Microinstruction w, uint32_t seq)
{
    w.seq = seq;
    return w;
}

static inline Microinstruction native(Microinstruction w)
{
    return with_seq(w, SEQ_NATIVE);
}

/*
 * Address 0 makes M15 all ones and jumps to 8 (edge 2). From 8: DS_LIMIT 0x300000, DS_BASE and
 * DSP 0x3F0000 (edges 3-5). With return set, RS_LIMIT (0x3F0000, or 0x400000 when rs_full),
 * RS_BASE and RSP 0x400000 (edges 6-8). The last word is PASS_M A0 ZERO -> NPC NATIVE, which
 * retires on edge 6, or 9 with return. Returns its address. Handlers are emitted from HANDLERS.
 */
static inline uint32_t native_init(Program *program, bool with_return, bool rs_full)
{
    program_init(program);
    Microinstruction ones = to(word(ALU_NOT, L_A, 255, M_ZERO), DEST_M_SPACE, 15);
    ones.seq = SEQ_JUMP;
    ones.target = PROGRAM_START;
    program->control[0] = mw(ones);
    program->next = PROGRAM_START;
    emit(program, deposit_ones(20, 2, DEST_DS_LIMIT));
    emit(program, deposit_ones(16, 6, DEST_DS_BASE));
    emit(program, deposit_ones(16, 6, DEST_DSP));
    if (with_return) {
        emit(program, rs_full ? deposit_ones(22, 1, DEST_RS_LIMIT)
                              : deposit_ones(16, 6, DEST_RS_LIMIT));
        emit(program, deposit_ones(22, 1, DEST_RS_BASE));
        emit(program, deposit_ones(22, 1, DEST_RSP));
    }
    uint32_t start = emit(program, native(to(word(ALU_PASS_M, L_A, 0, M_ZERO), DEST_M_SPACE,
                                             DEST_NPC)));
    program->next = HANDLERS;
    return start;
}

/* Emits a handler and points the opcode's dispatch entry at it. */
static inline uint32_t handler(Program *program, uint32_t opcode, Microinstruction first)
{
    uint32_t address = emit(program, first);
    program->dispatch[opcode] = (uint16_t)address;
    return address;
}

/* LIT: PASS_M A0 NEXT_WORD -> TOS PUSH NATIVE */
static inline uint32_t lit_handler(Program *program)
{
    return handler(program, OP_LIT, native(push_m(M_NEXT_WORD)));
}

/* ADD: ADD NOS TOS -> TOS POP NATIVE */
static inline uint32_t add_handler(Program *program)
{
    return handler(program, OP_ADD, native(add_nos_tos_pop()));
}

static inline uint32_t halt_handler(Program *program)
{
    uint32_t address = program->next++;
    program->control[address] = MICRO_HALT_WORD;
    program->dispatch[OP_HALT] = (uint16_t)address;
    return address;
}

/* JMP: PASS_M A0 NEXT_WORD -> NPC NATIVE */
static inline uint32_t jmp_handler(Program *program)
{
    return handler(program, OP_JMP,
                   native(to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_NPC)));
}

static inline void poke(Bench *bench, uint32_t address, uint32_t value)
{
    for (uint32_t i = 0; i < 4; i++) {
        bench->ram[address + i] = (uint8_t)(value >> (8 * i));
    }
}

/* Literal slots in fixtures, independent of the production decoder and assembler. */
#define SHORT_SLOT(op, byte) ((uint16_t)(((uint16_t)(uint8_t)(byte) << 8) | (op)))
#define LONG_SLOTS(op, value) SHORT_SLOT(0xfe, (op)), (uint16_t)(value), (uint16_t)((value) >> 16)

static inline void poke_slots(Bench *bench, uint32_t address, const uint16_t *slots, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        bench->ram[address + 2 * i] = (uint8_t)slots[i];
        bench->ram[address + 2 * i + 1] = (uint8_t)(slots[i] >> 8);
    }
}

static inline uint32_t peek(const Bench *bench, uint32_t address)
{
    uint32_t value = 0;
    for (uint32_t i = 0; i < 4; i++) {
        value |= (uint32_t)bench->ram[address + i] << (8 * i);
    }
    return value;
}

/* Stores words at consecutive addresses from address. */
static inline void poke_words(Bench *bench, uint32_t address, const uint32_t *words, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        poke(bench, address + 4 * i, words[i]);
    }
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
