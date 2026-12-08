/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_STACK_PROGRAM_H
#define CONS32_TEST_STACK_PROGRAM_H

#include "cpu_test.h"
#include "microword.h"

#define STACK_BASE UINT32_C(0x3F0000)
#define STACK_LIMIT UINT32_C(0x300000)
#define PROGRAM_START 8u

static inline Microinstruction word(uint32_t alu, uint32_t l, uint32_t a, uint32_t m)
{
    return (Microinstruction){.alu = alu, .l = l, .a = a, .m = m};
}

static inline Microinstruction to(Microinstruction w, uint32_t dest_kind, uint32_t dest)
{
    w.dest_kind = dest_kind;
    w.dest = dest;
    return w;
}

static inline Microinstruction with_stack(Microinstruction w, uint32_t stack)
{
    w.stack = stack;
    return w;
}

static inline Microinstruction deposit_ones(uint32_t position, uint32_t width, uint32_t dest)
{
    Microinstruction w = word(ALU_DEPOSIT, L_A, 0, 15);
    w.position = position;
    w.width = width;
    return to(w, DEST_M_SPACE, dest);
}

/*
 * Vectors 1-7 hold HALT. Address 0 jumps to the prelude at 8, which makes M15 all ones and sets
 * DS_LIMIT to the field (position, width) of ones, DS_BASE and DSP to 0x3F0000. The prelude
 * retires on edges 2 to 6.
 */
static inline void prelude(Program *program, uint32_t limit_position, uint32_t limit_width)
{
    program_init(program);
    program->control[0] = mw((Microinstruction){.seq = SEQ_JUMP, .target = PROGRAM_START});
    program->next = PROGRAM_START;
    emit(program, to(word(ALU_NOT, L_A, 255, M_ZERO), DEST_M_SPACE, 15));
    emit(program, deposit_ones(limit_position, limit_width, DEST_DS_LIMIT));
    emit(program, deposit_ones(16, 6, DEST_DS_BASE));
    emit(program, deposit_ones(16, 6, DEST_DSP));
}

static inline Microinstruction push_m(uint32_t m)
{
    return with_stack(to(word(ALU_PASS_M, L_A, 0, m), DEST_M_SPACE, DEST_TOS), STACK_PUSH);
}

static inline Microinstruction push_a(uint32_t a)
{
    return with_stack(to(word(ALU_PASS_L, L_A, a, M_ZERO), DEST_M_SPACE, DEST_TOS), STACK_PUSH);
}

static inline Microinstruction add_nos_tos_pop(void)
{
    return with_stack(to(word(ALU_ADD, L_NOS, 0, M_TOS), DEST_M_SPACE, DEST_TOS), STACK_POP);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
