/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"

/*
 * The ABI v6 interrupt input. Expected edges are derived from processor-v1.md (interrupt input)
 * and the prefetch timing in cpu_native_test.c: a prefetch latched on edge L is ready on L + 2
 * and usable from L + 3. Test opcodes: EI (0x35) is PASS_M A0 ONE -> IE NATIVE, and IRET (0x37)
 * is PASS_M A0 ONE -> IE, then PASS_M A0 RPOP -> NPC NATIVE.
 */
enum { OP_EI = 0x35, OP_IRET = 0x37, ISR_ADDRESS = 0x40, INTERRUPT_VECTOR = 6 };

static void irq(Bench *bench, uint32_t level)
{
    cons32_cpu_set_irq(bench->cpu, level);
}

static Microinstruction ie_from(uint32_t m)
{
    return to(word(ALU_PASS_M, L_A, 0, m), DEST_M_SPACE, DEST_IE);
}

static void ei_handler(Program *program)
{
    handler(program, OP_EI, native(ie_from(M_ONE)));
}

/* Vector 6 pushes NPC and jumps to the native handler at 0x40. Word 7 is free in these tests. */
static void interrupt_program(Program *program)
{
    native_init(program, true, false);
    ei_handler(program);
    lit_handler(program);
    add_handler(program);
    halt_handler(program);
    handler(program, OP_IRET, ie_from(M_ONE));
    emit(program, native(to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_M_SPACE, DEST_NPC)));
    program->control[6] = mw(to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_M_SPACE, DEST_RPUSH));
    program->control[7] = mw(native(deposit_ones(6, 1, DEST_NPC)));
}

/* An interrupt sampled during a LIT handler waits until the instruction retires. */
static void irq_only_at_native_boundary(void)
{
    Program program;
    interrupt_program(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint16_t code[] = {OP_EI, SHORT_SLOT(OP_LIT, 2), SHORT_SLOT(OP_LIT, 3), OP_ADD, OP_HALT};
    poke_slots(&bench, 0, code, sizeof code / sizeof *code);
    poke(&bench, ISR_ADDRESS, OP_IRET);

    assert(run_edges(&bench, 13) == 13);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(bench_observe(&bench, CONS32_IR) == OP_LIT);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 2);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    irq(&bench, 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 2);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);

    irq(&bench, 0);
    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(peek(&bench, 0x3FFFFC) == 4);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 6);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 8);
    bench_free(&bench);
}

/* An asserted IRQ has no effect while IE is clear. */
static void irq_masked_when_ie_clear(void)
{
    Program program;
    native_init(&program, false, false);
    lit_handler(&program);
    add_handler(&program);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint16_t code[] = {SHORT_SLOT(OP_LIT, 2), SHORT_SLOT(OP_LIT, 3), OP_ADD, OP_HALT};
    poke_slots(&bench, 0, code, sizeof code / sizeof *code);
    irq(&bench, 7);
    assert(bench_observe(&bench, CONS32_IRQ) == 1);

    while (run_edges(&bench, 1) == 1) {
        assert(bench_observe(&bench, CONS32_MICRO_PC) != INTERRUPT_VECTOR);
    }
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 13);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 4);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_IRQ) == 1);
    bench_free(&bench);
}

/* EI takes the pending IRQ before validating or consuming the upper slot. */
static void irq_before_opcode_checks(uint16_t opcode)
{
    Program program;
    native_init(&program, false, false);
    ei_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint16_t code[] = {OP_EI, opcode};
    poke_slots(&bench, 0, code, sizeof code / sizeof *code);
    irq(&bench, 1);

    assert(run_edges(&bench, 9) == 9);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 11);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    assert(bench_observe(&bench, CONS32_IR) == OP_EI);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    bench_free(&bench);
}

/* ONE -> IE, IE -> A1, FOUR -> IE (bit 0 is 0), IE -> A2, HALT. Six clocks with the fill. */
static void ie_dest_and_source(void)
{
    Program program;
    program_init(&program);
    emit(&program, ie_from(M_ONE));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_IE), DEST_A, 1));
    emit(&program, ie_from(M_FOUR));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_IE), DEST_A, 2));
    void *cpu = calloc(1, cons32_cpu_size());
    assert(cpu);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_load_program(cpu, program.control, program.dispatch) == 1);

    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 1) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 0);
    for (uint32_t i = 0; i < 4; i++) {
        (void)cons32_cpu_tick(cpu);
    }
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 6);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 2) == 0);

    /* The sample is accepted while halted. Reset clears IE and the sample. */
    cons32_cpu_set_irq(cpu, 1);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ + 1) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 0);
    free(cpu);
}

static void irq_decode(void)
{
    Microinstruction out;
    assert(cons32_decode(mw((Microinstruction){.m = 27, .width = 1}), &out) && out.m == M_IE);
    assert(cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 26)), &out));
    assert(out.dest == DEST_IE);
    assert(!cons32_decode(mw((Microinstruction){.m = 30, .width = 1}), &out));
    assert(!cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 29)), &out));
}

/* Block words 37 (IE) and 38 (IRQ sample), defined since snapshot format v4. */
static void irq_snapshot_words(void)
{
    Program program;
    program_init(&program);
    emit(&program, ie_from(M_ONE));
    void *cpu = calloc(1, cons32_cpu_size());
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(cpu && words);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_load_program(cpu, program.control, program.dispatch) == 1);

    /* A reset CPU may hold IRQ 1 but not IE 1. */
    cons32_cpu_set_irq(cpu, 1);
    cons32_cpu_save(cpu, words);
    assert(words[37] == 0 && words[38] == 1);
    assert(cons32_cpu_restore(cpu, words) == 1);
    words[37] = 1;
    assert(cons32_cpu_restore(cpu, words) == 0);

    (void)cons32_cpu_tick(cpu);
    (void)cons32_cpu_tick(cpu);
    cons32_cpu_save(cpu, words);
    assert(words[37] == 1 && words[38] == 1);
    cons32_cpu_set_irq(cpu, 0);
    assert(cons32_cpu_restore(cpu, words) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1 && cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    words[37] = 2;
    assert(cons32_cpu_restore(cpu, words) == 0);
    words[37] = 1;
    words[38] = 2;
    assert(cons32_cpu_restore(cpu, words) == 0);
    words[38] = 0;
    words[53] = 1; /* Reserved after the v12 native fields. */
    assert(cons32_cpu_restore(cpu, words) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    free(words);
    free(cpu);
}

/* Restoring the same byte PC with IRQ still pending takes vector 6 a second time. */
static void irq_pending_at_ei_and_iret(void)
{
    Program program;
    interrupt_program(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint16_t code[] = {OP_EI, SHORT_SLOT(OP_LIT, 2), SHORT_SLOT(OP_LIT, 3), OP_ADD, OP_HALT};
    poke_slots(&bench, 0, code, sizeof code / sizeof *code);
    poke(&bench, ISR_ADDRESS, OP_IRET);
    irq(&bench, 1);

    assert(run_edges(&bench, 13) == 13);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);

    assert(run_edges(&bench, 1) == 1);
    for (uint32_t edge = 0; edge < 30; edge++) {
        assert(run_edges(&bench, 1) == 1);
        if (bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR &&
            bench_observe(&bench, CONS32_NATIVE_COUNT) == 2) {
            break;
        }
    }
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_IR) == OP_IRET);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);

    irq(&bench, 0);
    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(peek(&bench, 0x3FFFFC) == 2);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 7);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_IR) == OP_HALT);
    bench_free(&bench);
}

void test_irq(void)
{
    irq_decode();
    ie_dest_and_source();
    irq_masked_when_ie_clear();
    irq_only_at_native_boundary();
    irq_before_opcode_checks(0x105);
    irq_before_opcode_checks(0x99);
    irq_pending_at_ei_and_iret();
    irq_snapshot_words();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
