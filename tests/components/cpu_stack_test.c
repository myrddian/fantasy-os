/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_program.h"

#include <string.h>

static void stack_push_pop_basic(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, push_m(M_ONE));
    emit(&program, add_nos_tos_pop());
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 10);
    assert(bench_observe(&bench, CONS32_DS_LIMIT) == STACK_LIMIT);
    assert(bench_observe(&bench, CONS32_DS_BASE) == STACK_BASE);
    assert(bench_observe(&bench, CONS32_TOS) == 2);
    assert(bench_observe(&bench, CONS32_NOS) == 0);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 0);
    bench_free(&bench);
}

/* Pushes 100, 99, ..., 1, pops 99 of them into A5, then adds the last TOS without popping. */
static void deep_push_spills_and_refills(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 100);
    emit_constant(&program, 1, 99);
    uint32_t push_loop = emit(&program, push_a(2));
    Microinstruction count = to(word(ALU_SUB, L_A, 2, M_ONE), DEST_A, 2);
    count.flags = 1;
    emit(&program, count);
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = push_loop});
    uint32_t pop_loop =
        emit(&program, with_stack(to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5), STACK_POP));
    count.a = 1;
    count.dest = 1;
    emit(&program, count);
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = pop_loop});
    emit(&program, to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5));
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 5000);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_a(&bench, 5) == 5050);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 100);

    BusEvent events[40];
    assert(bench_ready(&bench, CONS32_BUS_WRITE, events, 40) == 36);
    for (uint32_t i = 0; i < 36; i++) {
        assert(events[i].address == 0x3EFFFC - 4 * i);
        assert(events[i].data == 100 - i);
        assert(events[i].lanes == 0xF);
    }
    assert(bench_ready(&bench, CONS32_BUS_READ, events, 40) == 36);
    for (uint32_t i = 0; i < 36; i++) {
        assert(events[i].address == 0x3EFF70 + 4 * i);
        assert((uint32_t)events[i].response == 65 + i);
    }
    for (uint32_t i = 0; i < 36; i++) {
        uint32_t home = 0x3EFF70 + 4 * i;
        assert(bench.ram[home] == 65 + i);
    }
    bench_free(&bench);
}

typedef struct {
    uint64_t signals[CONS32_IR_ADDRESS + 1];
    uint32_t a[CONS32_A_WORDS], m[CONS32_M_WORDS];
} Visible;

static void capture(const Bench *bench, Visible *out)
{
    for (uint32_t s = 0; s <= CONS32_IR_ADDRESS; s++) {
        bool moves = s == CONS32_MICRO_PC || s == CONS32_CLOCKS || s == CONS32_INSTRUCTION;
        out->signals[s] = moves ? 0 : bench_observe(bench, s);
    }
    for (uint32_t i = 0; i < CONS32_A_WORDS; i++) {
        out->a[i] = cons32_cpu_read_scratch(bench->cpu, CONS32_A, i);
    }
    for (uint32_t i = 0; i < CONS32_M_WORDS; i++) {
        out->m[i] = cons32_cpu_read_scratch(bench->cpu, CONS32_M, i);
    }
}

static void expect_vector(Program *program, uint32_t vector, uint64_t edges_before)
{
    Bench bench;
    bench_init(&bench, program);
    assert(run_edges(&bench, (uint32_t)edges_before) == edges_before);
    Visible before, after;
    capture(&bench, &before);
    assert(run_edges(&bench, 1) == 1);
    capture(&bench, &after);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == vector);
    assert(bench_observe(&bench, CONS32_CLOCKS) == edges_before + 1);
    assert(memcmp(&before, &after, sizeof before) == 0);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == vector);
    assert(bench.logged == 0);
    bench_free(&bench);
}

static void stack_limits_enter_vectors(void)
{
    Program program;
    /* DS_LIMIT equals DSP, so a PUSH overflows. */
    prelude(&program, 16, 6);
    emit(&program, push_m(M_ONE));
    expect_vector(&program, 2, 6);

    /* Underflow is checked before overflow. */
    prelude(&program, 16, 6);
    emit(&program, push_m(M_NOS));
    expect_vector(&program, 1, 6);

    /* Depth 1: reading NOS underflows. */
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, add_nos_tos_pop());
    expect_vector(&program, 1, 7);

    /* Depth 1: writing NOS is checked against the depth after the stack operation. */
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_NOS));
    expect_vector(&program, 1, 7);
}

void test_stack(void)
{
    stack_push_pop_basic();
    deep_push_spills_and_refills();
    stack_limits_enter_vectors();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
