/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"
#include "microword.h"
#include "stack.h"

void test_alu_v1(void)
{
    const struct {
        enum alu_operation op;
        uint32_t l, m, value, flags;
    } cases[] = {
        {ALU_PASS_L, 0, UINT32_MAX, 0, CONS32_ZERO},
        {ALU_PASS_M, 0, UINT32_MAX, UINT32_MAX, CONS32_NEGATIVE},
        {ALU_ADD, UINT32_MAX, 1, 0, CONS32_ZERO | CONS32_CARRY},
        {ALU_ADD, 0x7fffffffu, 1, 0x80000000u, CONS32_NEGATIVE},
        {ALU_SUB, 1, 1, 0, CONS32_ZERO | CONS32_CARRY},
        {ALU_SUB, 0, 1, UINT32_MAX, CONS32_NEGATIVE},
        {ALU_AND, 0xf0u, 0x5au, 0x50u, 0},
        {ALU_OR, 0xf0u, 0x5au, 0xfau, 0},
        {ALU_XOR, 0xf0u, 0x5au, 0xaau, 0},
        {ALU_NOT, UINT32_MAX, 1, 0, CONS32_ZERO},
        {ALU_SHL, 1, 31, 0x80000000u, CONS32_NEGATIVE},
        {ALU_SHR, 0x80000000u, 31, 1, 0},
        {ALU_SAR, 0x80000000u, 4, 0xf8000000u, CONS32_NEGATIVE},
        {ALU_SHL, 1, 33, 2, 0},
        {ALU_MUL, 0x10000u, 0x10000u, 0, CONS32_ZERO},
        {ALU_MUL, 7, 6, 42, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        DatapathResult result = cons32_alu(cases[i].op, cases[i].l, cases[i].m, 0, 1);
        assert(result.value == cases[i].value);
        assert(result.flags == cases[i].flags);
    }

    uint32_t l = UINT32_C(0x5555aaaa), m = UINT32_C(0xa3c2f190);
    for (uint32_t position = 0; position < 32; position++) {
        for (uint32_t width = 1; width <= 32 - position; width++) {
            uint32_t extracted = 0, deposited = l;
            for (uint32_t bit = 0; bit < width; bit++) {
                extracted |= ((m >> (position + bit)) & 1u) << bit;
                uint32_t selected = UINT32_C(1) << (position + bit);
                if ((m >> bit) & 1u) {
                    deposited |= selected;
                } else {
                    deposited &= ~selected;
                }
            }
            DatapathResult extract = cons32_alu(ALU_EXTRACT, l, m, position, width);
            DatapathResult deposit = cons32_alu(ALU_DEPOSIT, l, m, position, width);
            assert(extract.value == extracted);
            assert(deposit.value == deposited);
            assert(extract.flags == (extracted == 0    ? CONS32_ZERO
                                     : extracted >> 31 ? CONS32_NEGATIVE
                                                       : 0));
            assert(deposit.flags == (deposited >> 31 ? CONS32_NEGATIVE : 0));
        }
    }
    assert(cons32_alu(ALU_DEPOSIT, l, 0, 0, 32).flags == CONS32_ZERO);
}

static void reject(Microinstruction ins)
{
    Microinstruction out;
    assert(!cons32_decode(mw(ins), &out));
}

static void accept(Microinstruction ins)
{
    Microinstruction out;
    assert(cons32_decode(mw(ins), &out));
}

static void test_decode_rules(void)
{
    /* 1: SEQ, COND range and COND with NEXT. */
    reject((Microinstruction){.seq = 8});
    reject((Microinstruction){.seq = 15});
    reject((Microinstruction){.seq = SEQ_JUMP, .cond = 7});
    reject((Microinstruction){.seq = SEQ_NEXT, .cond = COND_Z});
    accept((Microinstruction){.seq = SEQ_JUMP, .cond = COND_NC, .target = 0xfff});
    /* 2: HALT is one exact word. */
    reject((Microinstruction){.seq = SEQ_HALT, .cond = COND_Z});
    reject((Microinstruction){.seq = SEQ_HALT, .target = 1});
    reject((Microinstruction){.seq = SEQ_HALT, .alu = ALU_ADD});
    accept((Microinstruction){.seq = SEQ_WAIT_IRQ, .m = M_ZERO});
    reject((Microinstruction){.seq = SEQ_WAIT_IRQ, .m = M_ZERO, .cond = COND_Z});
    reject((Microinstruction){.seq = SEQ_WAIT_IRQ, .m = M_ZERO, .stack = STACK_POP});
    /* 3: RET and NATIVE have no target, TRAP has a byte. */
    reject((Microinstruction){.seq = SEQ_RET, .target = 1});
    reject((Microinstruction){.seq = SEQ_NATIVE, .target = 1});
    reject((Microinstruction){.seq = SEQ_TRAP, .target = 256});
    accept((Microinstruction){.seq = SEQ_TRAP, .target = 255});
    /* 4: DISPATCH. */
    reject((Microinstruction){.seq = SEQ_DISPATCH, .target = 1024});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .width = 11});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .alu = ALU_EXTRACT, .width = 1});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .alu = ALU_DEPOSIT, .width = 1});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .mem = MEM_LOAD});
    accept((Microinstruction){.seq = SEQ_DISPATCH, .target = 1023, .position = 22, .width = 10});
    /* 5: field ranges and destination kinds. */
    reject((Microinstruction){.alu = 14});
    reject((Microinstruction){.alu = 15});
    reject((Microinstruction){.l = L_DEEP, .a = 63});
    reject((Microinstruction){.m = 30});
    accept((Microinstruction){.m = M_FAULT_PC});
    reject((Microinstruction){.dest_kind = 3});
    reject((Microinstruction){.dest_kind = DEST_NONE, .dest = 1});
    reject((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = 29});
    accept((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = DEST_RS_BASE});
    accept((Microinstruction){.dest_kind = DEST_A, .dest = 255, .m = M_RPOP});
    /* 6: MEM. */
    reject((Microinstruction){.mem = 5});
    reject((Microinstruction){.mem = 7});
    /* 7: POSITION and WIDTH. */
    reject((Microinstruction){.position = 1});
    reject((Microinstruction){.width = 2});
    reject((Microinstruction){.alu = ALU_EXTRACT, .position = 25, .width = 8});
    reject((Microinstruction){.alu = ALU_DEPOSIT, .position = 31, .width = 2});
    accept((Microinstruction){.alu = ALU_DEPOSIT, .position = 24, .width = 8});
}

static void test_decode_transaction_rules(void)
{
    /* 8: at most one of MEM, RPOP and RPUSH. */
    reject((Microinstruction){.mem = MEM_LOAD, .m = M_RPOP});
    reject((Microinstruction){.mem = MEM_STORE, .dest_kind = DEST_M_SPACE, .dest = DEST_RPUSH});
    reject((Microinstruction){.m = M_RPOP, .dest_kind = DEST_M_SPACE, .dest = DEST_RPUSH});
    accept((Microinstruction){.mem = MEM_LOAD, .dest_kind = DEST_A, .dest = DEST_RPUSH});
    /* 9: DSP and DS_BASE writes carry no stack operation. */
    reject((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = DEST_DSP, .stack = STACK_PUSH});
    reject((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = DEST_DS_BASE, .stack = STACK_POP2});
    accept((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = DEST_DSP});
    accept((Microinstruction){.dest_kind = DEST_A, .dest = DEST_DSP, .stack = STACK_POP});
    /* 10: TRAP carries no own bus transaction. */
    reject((Microinstruction){.seq = SEQ_TRAP, .target = 3, .mem = MEM_STORE});
    reject((Microinstruction){.seq = SEQ_TRAP, .cond = COND_Z, .mem = MEM_LOAD});
    reject((Microinstruction){.seq = SEQ_TRAP, .dest_kind = DEST_M_SPACE, .dest = DEST_RPUSH});
    reject((Microinstruction){.seq = SEQ_TRAP, .m = M_RPOP});
    accept((Microinstruction){.seq = SEQ_TRAP, .dest_kind = DEST_A, .dest = DEST_RPUSH});
    accept((Microinstruction){.seq = SEQ_JUMP, .mem = MEM_STORE});
    /* 10 (R12): an own bus transaction carries no NEXT_WORD operand and no DISPATCH. */
    reject((Microinstruction){.mem = MEM_STORE, .m = M_NEXT_WORD});
    reject((Microinstruction){.m = M_NEXT_WORD, .dest_kind = DEST_M_SPACE, .dest = DEST_RPUSH});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .dest_kind = DEST_M_SPACE, .dest = DEST_RPUSH});
    reject((Microinstruction){.seq = SEQ_DISPATCH, .m = M_RPOP});
    accept((Microinstruction){.m = M_NEXT_WORD, .dest_kind = DEST_A, .dest = DEST_RPUSH});
    accept((Microinstruction){.seq = SEQ_DISPATCH, .m = M_NEXT_WORD});
}

/* 11 (ADR 0033): a depth in A_ADDR, 0 to 62 or 255 for the operand latch. */
static void test_decode_deep_rules(void)
{
    enum { OPERAND = 255 };
    accept((Microinstruction){.l = L_DEEP, .a = 62, .dest_kind = DEST_M_SPACE, .dest = DEST_TOS,
                              .stack = STACK_PUSH});
    accept((Microinstruction){.l = L_DEEP, .a = OPERAND, .dest_kind = DEST_M_SPACE,
                              .dest = DEST_XCHG});
    accept((Microinstruction){.l = L_TOS, .a = OPERAND, .dest_kind = DEST_M_SPACE,
                              .dest = DEST_DEEP, .stack = STACK_POP});
    accept((Microinstruction){.l = L_NOS, .a = 1, .dest_kind = DEST_M_SPACE, .dest = DEST_XCHG});
    reject((Microinstruction){.l = L_DEEP, .a = 100});
    reject((Microinstruction){.l = L_A, .a = 1, .dest_kind = DEST_M_SPACE, .dest = DEST_DEEP});
    reject((Microinstruction){.l = L_DEEP, .a = OPERAND, .m = M_NEXT_WORD});
    accept((Microinstruction){.l = L_DEEP, .a = 2, .m = M_NEXT_WORD});
    reject((Microinstruction){.l = L_DEEP, .a = 0, .m = M_CTX});
    reject((Microinstruction){.l = L_TOS, .dest_kind = DEST_M_SPACE, .dest = DEST_XCHG,
                              .stack = STACK_POP});
    reject((Microinstruction){.dest_kind = DEST_M_SPACE, .dest = DEST_XCHG + 1});
    /* With TOS in a register, PUSH and DEST DEEP would be two buffer writes on one edge. */
    reject((Microinstruction){.l = L_TOS, .a = 3, .dest_kind = DEST_M_SPACE, .dest = DEST_DEEP,
                              .stack = STACK_PUSH});
    accept((Microinstruction){.l = L_TOS, .a = 3, .dest_kind = DEST_M_SPACE, .dest = DEST_DEEP,
                              .stack = STACK_POP2});

    Microinstruction out;
    Microinstruction fixed = {.l = L_DEEP, .a = 9, .dest_kind = DEST_M_SPACE, .dest = DEST_TOS};
    assert(cons32_decode(mw(fixed), &out));
    assert(out.stack_depth == 10 && out.stack_buffer_depth == 10 && out.deep == DEEP_READS);
    fixed.a = OPERAND;
    assert(cons32_decode(mw(fixed), &out));
    assert(out.stack_depth == 1 && out.deep == (DEEP_READS | DEEP_FROM_OPERAND));
}

void test_decode_v1(void)
{
    Microinstruction out;
    assert(cons32_decode(UINT64_C(0x6000000000000000), &out));
    assert(out.seq == SEQ_HALT);
    assert(!cons32_decode(UINT64_C(0x6000000000000001), &out));

    uint64_t add = UINT64_C(4) << 60 | UINT64_C(2) << 41 | UINT64_C(2) << 39 |
                   UINT64_C(19) << 26 | UINT64_C(2) << 24 | UINT64_C(16) << 16 |
                   UINT64_C(2) << 14;
    assert(cons32_decode(add, &out));
    assert(out.alu == 2 && out.l == 2 && out.m == 19 && out.dest_kind == 2 && out.dest == 16);
    assert(out.stack == 2 && out.seq == 4);
    assert(out.cond == 0 && out.target == 0 && out.mem == 0 && out.flags == 0);
    assert(out.position == 0 && out.width == 1);

    test_decode_rules();
    test_decode_transaction_rules();
    test_decode_deep_rules();

    assert(cons32_condition(COND_ALWAYS, 0));
    assert(cons32_condition(COND_Z, CONS32_ZERO) && !cons32_condition(COND_Z, 0));
    assert(cons32_condition(COND_NZ, 0) && !cons32_condition(COND_NZ, CONS32_ZERO));
    assert(cons32_condition(COND_N, CONS32_NEGATIVE) && !cons32_condition(COND_N, 0));
    assert(cons32_condition(COND_NN, 0) && !cons32_condition(COND_NN, CONS32_NEGATIVE));
    assert(cons32_condition(COND_C, CONS32_CARRY) && !cons32_condition(COND_C, 0));
    assert(cons32_condition(COND_NC, 0) && !cons32_condition(COND_NC, CONS32_CARRY));
    assert(!cons32_condition((enum cond)7, 7));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
