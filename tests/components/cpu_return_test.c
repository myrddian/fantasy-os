/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"

/*
 * CALL pushes the NPC after admission, then transfers to the decoded operand.
 * RET: PASS_M A0 RPOP -> NPC NATIVE. DUP: PASS_L TOS ZERO -> TOS PUSH NATIVE. Returns the
 * address of CALL's RPUSH word.
 */
static uint32_t return_program(Program *program, bool rs_full)
{
    native_init(program, true, rs_full);
    lit_handler(program);
    add_handler(program);
    halt_handler(program);
    Microinstruction dup = to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_M_SPACE, DEST_TOS);
    handler(program, OP_DUP, native(with_stack(dup, STACK_PUSH)));
    uint32_t rpush =
        handler(program, OP_CALL, to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_M_SPACE, DEST_RPUSH));
    emit(program, native(to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_NPC)));
    handler(program, OP_RET, native(to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_M_SPACE, DEST_NPC)));
    return rpush;
}

/*
 * nested.s32 from tests/integration/native.sh:
 *     LIT 20 / CALL outer / HALT / outer: CALL inner / LIT 2 / ADD / RET / inner: DUP / ADD / RET
 */
static const uint16_t NESTED[] = {
    SHORT_SLOT(OP_LIT, 20), LONG_SLOTS(OP_CALL, 10), OP_HALT,
    SHORT_SLOT(OP_CALL, 3), SHORT_SLOT(OP_LIT, 2), OP_ADD, OP_RET,
    OP_DUP, OP_ADD, OP_RET,
};

static void return_stack_call_ret(void)
{
    Program program;
    return_program(&program, false);
    Bench bench;
    bench_init(&bench, &program);
    poke_slots(&bench, 0, NESTED, sizeof NESTED / sizeof NESTED[0]);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_TOS) == 42);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_RS_BASE) == 0x400000);
    assert(bench_observe(&bench, CONS32_RS_LIMIT) == 0x3F0000);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_NPC) == 10);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 8);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 10);
    assert(peek(&bench, 0x3FFFFC) == 8);
    assert(peek(&bench, 0x3FFFF8) == 12);
    BusEvent events[4];
    assert(bench_ready(&bench, CONS32_BUS_WRITE, events, 4) == 2);
    assert(events[0].address == 0x3FFFFC && events[0].data == 8);
    assert(events[1].address == 0x3FFFF8 && events[1].data == 12);
    bench_free(&bench);
}

static void expect_vector_halt(Bench *bench, uint32_t vector, uint64_t clocks)
{
    run_edges(bench, 100);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(bench, CONS32_MICRO_PC) == vector);
    assert(bench_observe(bench, CONS32_CLOCKS) == clocks);
    assert(bench_observe(bench, CONS32_RSP) == 0x400000);
    assert(bench_ready(bench, CONS32_BUS_WRITE, NULL, 0) == 0);
    /* HALT cancels the prefetch latched on the vector edge. */
    uint32_t address, data, lanes, waited;
    assert(cons32_cpu_bus_request(bench->cpu, &address, &data, &lanes, &waited) ==
           CONS32_BUS_IDLE);
}

static void return_stack_vectors(void)
{
    /* RET dispatches on 12. RPOP with RSP = RS_BASE enters vector 3 on 13. HALT retires on 14. */
    Program program;
    return_program(&program, false);
    Bench bench;
    bench_init(&bench, &program);
    poke(&bench, 0, OP_RET);
    expect_vector_halt(&bench, 3, 14);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    bench_free(&bench);

    /* With no return room, the admitted short CALL reaches its push at edge 13. */
    uint32_t rpush = return_program(&program, true);
    bench_init(&bench, &program);
    poke(&bench, 0, SHORT_SLOT(OP_CALL, 31));
    assert(run_edges(&bench, 12) == 12);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == rpush);
    expect_vector_halt(&bench, 4, 14);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND_VALID) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    bench_free(&bench);
}

void test_return_stack(void)
{
    return_stack_call_ret();
    return_stack_vectors();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
