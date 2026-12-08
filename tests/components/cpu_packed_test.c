/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"

enum {
    OP_NOP = 0x43,
    OP_USER = 0x44,
    OP_IRET = 0x37,
    IRQ_HANDLER = 0x100,
    LONG_LIT = 0x01fe,
};

static void slot(Bench *bench, uint32_t address, uint32_t value)
{
    bench->ram[address] = (uint8_t)value;
    bench->ram[address + 1] = (uint8_t)(value >> 8);
}

/* The first six microaddresses include vectors. The native start retires at micro-PC minus five. */
static uint32_t start_at(Program *program, uint32_t pc, bool interrupt, bool fault_vector)
{
    program->next = native_init(program, interrupt, false);
    emit_constant(program, 6, pc);
    if (interrupt) {
        emit_constant(program, 8, IRQ_HANDLER);
        emit(program, to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_IE));
    }
    if (fault_vector) {
        emit(program, to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_FAULT_VECTOR));
    }
    uint32_t start =
        emit(program, native(to(word(ALU_PASS_L, L_A, 6, M_ZERO), DEST_M_SPACE, DEST_NPC)));
    program->next = HANDLERS;
    handler(program, OP_NOP, native(word(ALU_PASS_L, L_A, 0, M_ZERO)));
    lit_handler(program);
    halt_handler(program);
    return start - 5;
}

static void dispatch(const Bench *bench, uint32_t count, uint32_t pc, uint32_t length, uint32_t op)
{
    assert(bench_observe(bench, CONS32_NATIVE_COUNT) == count);
    assert(bench_observe(bench, CONS32_IR_ADDRESS) == pc);
    assert(bench_observe(bench, CONS32_IR) == op);
    assert(bench_observe(bench, CONS32_NPC) == pc + length);
    assert(bench_observe(bench, CONS32_NATIVE_LENGTH) == length);
}

static void sequential_slots(void)
{
    Program program;
    uint32_t start = start_at(&program, 0, false, false);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, 0, OP_NOP);
    slot(&bench, 2, OP_NOP);
    slot(&bench, 4, OP_NOP);
    slot(&bench, 6, OP_HALT);

    assert(run_edges(&bench, start + 2) == start + 2);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 1, 0, 2, OP_NOP);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 2, 2, 2, OP_NOP);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 3, 4, 2, OP_NOP);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 4, 6, 2, OP_HALT);

    BusEvent reads[4];
    assert(bench_ready(&bench, CONS32_BUS_READ, reads, 4) == 3);
    assert(reads[0].address == 0 && reads[0].clock == start + 2);
    assert(reads[1].address == 4 && reads[1].clock == start + 4);
    assert(reads[2].address == 8 && reads[2].clock == start + 6);
    bench_free(&bench);
}

static void long_literal(uint32_t pc)
{
    Program program;
    uint32_t start = start_at(&program, pc, false, false);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, pc, LONG_LIT);
    slot(&bench, pc + 2, 0x5678);
    slot(&bench, pc + 4, 0x1234);
    slot(&bench, pc + 6, OP_HALT);

    assert(run_edges(&bench, start + 4) == start + 4);
    assert(bench_observe(&bench, CONS32_NPC) == pc);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 1, pc, 6, OP_LIT);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND) == 0x12345678);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND_VALID) == 1);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);

    slot(&bench, pc + 4, 0xfedc);
    cons32_cpu_snoop_ram_write(bench.cpu, pc + 4, 2);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 0x12345678);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND_VALID) == 0);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND) == 0);
    bench_free(&bench);
}

static void poisoned_extension(uint32_t pc, uint32_t prefix, bool vectored)
{
    Program program;
    uint32_t start = start_at(&program, pc, false, vectored);
    Microinstruction trap = to(word(ALU_PASS_M, L_A, 0, M_FAULT_PC), DEST_A, 10);
    program.control[7] = mw(trap);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, pc, prefix);
    assert(run_edges(&bench, start + 4) == start + 4);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == pc);
    if (prefix == 0x05fe) {
        assert(bench_observe(&bench, CONS32_MICRO_PC) == 5);
    } else {
        if (vectored) {
            assert(bench_observe(&bench, CONS32_MICRO_PC) == 7);
            assert(run_edges(&bench, 1) == 1);
            assert(bench_a(&bench, 10) == pc);
        } else {
            assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FAULTED);
            assert(bench_observe(&bench, CONS32_FAULT) == CONS32_MEMORY_ERROR);
        }
        assert(bench_observe(&bench, CONS32_FAULT_PC) == pc);
        assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == CONS32_RAM_BYTES);
    }
    bench_free(&bench);
}

static void odd_target(void)
{
    Program program;
    uint32_t start = start_at(&program, 3, false, false);
    Bench bench;
    bench_init(&bench, &program);
    assert(run_edges(&bench, start) == start);
    assert(bench.logged == 0);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FAULTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_NPC) == 3);
    assert(bench_observe(&bench, CONS32_FAULT_PC) == 3);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == 3);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    bench_free(&bench);
}

static void install_interrupt(Program *program)
{
    uint32_t interrupt = emit(program, to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_A, 10));
    program->control[6] = mw((Microinstruction){.seq = SEQ_JUMP, .target = interrupt});
    emit(program, to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_M_SPACE, DEST_RPUSH));
    emit(program, native(to(word(ALU_PASS_L, L_A, 8, M_ZERO), DEST_M_SPACE, DEST_NPC)));

    handler(program, OP_IRET, to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_M_SPACE, DEST_NPC));
    emit(program, native(to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_IE)));
}

static void irq_resumes(bool long_form)
{
    Program program;
    uint32_t start = start_at(&program, 0, true, false);
    install_interrupt(&program);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, IRQ_HANDLER, OP_IRET);
    if (long_form) {
        slot(&bench, 0, LONG_LIT);
        slot(&bench, 2, 0x5678);
        slot(&bench, 4, 0x1234);
        slot(&bench, 6, OP_HALT);
    } else {
        slot(&bench, 0, OP_NOP);
        slot(&bench, 2, 0xff01);
        slot(&bench, 4, OP_HALT);
    }

    assert(run_edges(&bench, start + 3) == start + 3);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == (long_form ? 0 : 1));
    cons32_cpu_set_irq(bench.cpu, 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 6);
    assert(bench_observe(&bench, CONS32_NPC) == (long_form ? 0 : 2));
    assert(bench_observe(&bench, CONS32_IE) == 0);
    cons32_cpu_set_irq(bench.cpu, 0);
    run_edges(&bench, 60);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == (long_form ? 3 : 4));
    assert(bench_observe(&bench, CONS32_TOS) == (long_form ? 0x12345678 : 0xffffffff));
    assert(bench_a(&bench, 10) == (long_form ? 0 : 2));
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    bench_free(&bench);
}

static void debug_snoops_used_half(void)
{
    Program program;
    uint32_t start = start_at(&program, 0, false, false);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, 0, OP_NOP);
    slot(&bench, 2, OP_HALT);
    assert(run_edges(&bench, start + 3) == start + 3);
    dispatch(&bench, 1, 0, 2, OP_NOP);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    cons32_cpu_snoop_ram_write(bench.cpu, 8, 1);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    bench.ram[0] = OP_HALT;
    cons32_cpu_snoop_ram_write(bench.cpu, 0, 1);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 0);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    assert(run_edges(&bench, 3) == 3);
    dispatch(&bench, 2, 2, 2, OP_HALT);
    bench_free(&bench);
}

static void store_snoops_next_half(void)
{
    Program program;
    uint32_t start = start_at(&program, 0, false, false);
    Microinstruction store = word(ALU_ADD, L_A, 0, M_ONE);
    store.mem = MEM_STOREB;
    /* This writes 1 to the extension byte of its own lower slot. */
    handler(&program, OP_STORE, native(store));
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, 0, OP_STORE);
    slot(&bench, 2, OP_HALT);
    assert(run_edges(&bench, start + 3) == start + 3);
    dispatch(&bench, 1, 0, 2, OP_STORE);
    assert(run_edges(&bench, 5) == 5);
    assert(bench.ram[1] == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    assert(bench_observe(&bench, CONS32_NPC) == 2);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 2, 2, 2, OP_HALT);
    BusEvent reads[8];
    assert(bench_ready(&bench, CONS32_BUS_READ, reads, 8) >= 3);
    assert(reads[0].address == 0 && reads[2].address == 0);
    bench_free(&bench);
}

static void long_wraps_address_space(void)
{
    Program program;
    uint32_t start = start_at(&program, UINT32_C(0xfffffffe), false, false);
    Bench bench;
    bench_init(&bench, &program);
    bench.rom[CONS32_ROM_BYTES - 2] = 0xfe;
    bench.rom[CONS32_ROM_BYTES - 1] = 1;
    poke(&bench, 0, 0x12345678);
    slot(&bench, 4, OP_HALT);
    assert(run_edges(&bench, start + 5) == start + 5);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    assert(run_edges(&bench, 1) == 1);
    dispatch(&bench, 1, UINT32_C(0xfffffffe), 6, OP_LIT);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND) == 0x12345678);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 0x12345678);
    BusEvent reads[4];
    assert(bench_ready(&bench, CONS32_BUS_READ, reads, 4) == 2);
    assert(reads[0].address == UINT32_C(0xfffffffc) && reads[0].clock == start + 3);
    assert(reads[1].address == 0 && reads[1].clock == start + 5);
    bench_free(&bench);
}

static void writable_dispatch(void)
{
    Program program;
    uint32_t start = start_at(&program, 0, false, false);
    Bench bench;
    bench_init(&bench, &program);
    slot(&bench, 0, OP_USER);
    assert(run_edges(&bench, start + 3) == start + 3);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_DISPATCH_MISSING);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    cons32_cpu_reset(bench.cpu);
    assert(cons32_cpu_write_dispatch(bench.cpu, OP_USER, program.dispatch[OP_NOP]) == 1);
    assert(run_edges(&bench, start + 3) == start + 3);
    dispatch(&bench, 1, 0, 2, OP_USER);
    cons32_cpu_reset(bench.cpu);
    slot(&bench, 0, 0x0144);
    assert(run_edges(&bench, start + 3) == start + 3);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 5);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    bench_free(&bench);
}

static void store_writes_refused_while_waiting(void)
{
    Program program;
    native_init(&program, false, false);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);

    assert(run_edges(&bench, 7) == 7);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_write_control(bench.cpu, 100, MICRO_HALT_WORD) == 0);
    assert(cons32_cpu_write_dispatch(bench.cpu, 100, 5) == 0);
    assert(cons32_cpu_read_control(bench.cpu, 100) == program.control[100]);
    assert(cons32_cpu_read_dispatch(bench.cpu, 100) == program.dispatch[100]);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_write_control(bench.cpu, 100, MICRO_HALT_WORD) == 1);
    cons32_cpu_reset(bench.cpu);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_write_control(bench.cpu, 101, MICRO_HALT_WORD) == 1);
    assert(cons32_cpu_write_dispatch(bench.cpu, 100, 5) == 1);
    assert(cons32_cpu_read_dispatch(bench.cpu, 100) == 5);
    bench_free(&bench);
}

static void next_word_outside_native_mode_faults(void)
{
    Program program;
    program_init(&program);
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_A, 1));
    Bench bench;
    bench_init(&bench, &program);
    assert(run_edges(&bench, 2) == 2);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_BAD_INSTRUCTION);
    assert(bench_a(&bench, 1) == 0);
    assert(bench.logged == 0);
    bench_free(&bench);

    program_init(&program);
    emit(&program, native(to(word(ALU_ADD, L_A, 1, M_ONE), DEST_A, 1)));
    bench_init(&bench, &program);
    assert(run_edges(&bench, 2) == 2);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_BAD_INSTRUCTION);
    assert(bench_a(&bench, 1) == 0);
    bench_free(&bench);

    /* A NATIVE whose condition is false takes no SEQ effect, so it does not fault. */
    program_init(&program);
    Microinstruction skipped = native(word(ALU_PASS_L, L_A, 0, M_ZERO));
    skipped.cond = COND_Z;
    emit(&program, skipped);
    bench_init(&bench, &program);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 3);
    bench_free(&bench);
}

void test_packed_native(void)
{
    sequential_slots();
    store_writes_refused_while_waiting();
    next_word_outside_native_mode_faults();
    long_literal(0);
    long_literal(2);
    poisoned_extension(CONS32_RAM_BYTES - 4, LONG_LIT, true);
    poisoned_extension(CONS32_RAM_BYTES - 2, LONG_LIT, false);
    poisoned_extension(CONS32_RAM_BYTES - 2, 0x05fe, false);
    odd_target();
    irq_resumes(false);
    irq_resumes(true);
    debug_snoops_used_half();
    store_snoops_next_half();
    long_wraps_address_space();
    writable_dispatch();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
