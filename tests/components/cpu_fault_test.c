/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"

/*
 * ABI v7: vector 7 for a native-mode Memory_Error with FAULT_VECTOR set, the fault-address latch
 * (M source 28) and IR_ADDRESS (M source 29). Test opcodes: FV sets FAULT_VECTOR, LOAD replaces
 * TOS with the word it addresses, SETDSP writes DSP from the next word, PEEK reads TOS into A1,
 * READIR reads IR_ADDRESS into A1 and TRAPOP traps with reason 9. The vector 7 word copies the
 * latch into A2 and jumps to a HALT.
 */
enum {
    OP_LOAD = 0x0c,
    OP_SETDSP = 0x39,
    OP_PEEK = 0x44,
    OP_READIR = 0x45,
    OP_TRAPOP = 0x46,
    OP_FV = 0x36,
    OP_UNSET = 0x3F,
    FAULT_VECTOR_ADDRESS = 7,
    VECTOR_HALT = 0x7F0,
    UNMAPPED = 0x01000000
};

static Microinstruction from_m(uint32_t m, uint32_t dest_kind, uint32_t dest)
{
    return to(word(ALU_PASS_M, L_A, 0, m), dest_kind, dest);
}

static void fault_program(Program *program)
{
    native_init(program, false, false);
    lit_handler(program);
    jmp_handler(program);
    halt_handler(program);
    handler(program, OP_FV, native(from_m(M_ONE, DEST_M_SPACE, DEST_FAULT_VECTOR)));
    Microinstruction load = to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_M_SPACE, DEST_TOS);
    load.mem = MEM_LOAD;
    handler(program, OP_LOAD, native(load));
    handler(program, OP_SETDSP, native(from_m(M_NEXT_WORD, DEST_M_SPACE, DEST_DSP)));
    handler(program, OP_PEEK, native(to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_A, 1)));
    handler(program, OP_READIR, native(from_m(M_IR_ADDRESS, DEST_A, 1)));
    Microinstruction trap = with_seq(word(ALU_PASS_L, L_A, 0, M_ZERO), SEQ_TRAP);
    trap.target = 9;
    handler(program, OP_TRAPOP, trap);
    Microinstruction vector = from_m(M_FAULT_ADDRESS, DEST_A, 2);
    vector.seq = SEQ_JUMP;
    vector.target = VECTOR_HALT;
    program->control[FAULT_VECTOR_ADDRESS] = mw(vector);
}

static void start(Bench *bench, const uint16_t *code, size_t n)
{
    Program program;
    fault_program(&program);
    bench_init(bench, &program);
    poke_slots(bench, 0, code, n);
}

/* Steps until the micro-PC is 7, which is the edge vector 7 is entered on. */
static void run_to_vector(Bench *bench)
{
    for (uint32_t edge = 0; edge < 200; edge++) {
        assert(run_edges(bench, 1) == 1);
        if (bench_observe(bench, CONS32_MICRO_PC) == FAULT_VECTOR_ADDRESS) {
            break;
        }
    }
    assert(bench_observe(bench, CONS32_MICRO_PC) == FAULT_VECTOR_ADDRESS);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_EXECUTE);
    assert(bench_observe(bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(bench_observe(bench, CONS32_FAULT_VECTOR) == 1);
}

/* The last logged transaction got ERROR at address on the edge that entered the vector. */
static void expect_error_edge(const Bench *bench, uint32_t address)
{
    assert(bench->logged > 0);
    const BusEvent *last = &bench->log[bench->logged - 1];
    assert(last->address == address && (last->response & CONS32_BUS_ERROR));
    assert(last->clock == bench_observe(bench, CONS32_CLOCKS));
}

static void expect_halt_at_vector(Bench *bench, uint32_t address)
{
    run_edges(bench, 50);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(bench, CONS32_MICRO_PC) == VECTOR_HALT);
    assert(bench_a(bench, 2) == address);
}

static void fault_own_load_enters_vector7(void)
{
    Bench bench;
    const uint16_t code[] = {OP_FV, LONG_SLOTS(OP_LIT, UNMAPPED), OP_LOAD, OP_HALT};
    start(&bench, code, sizeof code / sizeof *code);
    run_to_vector(&bench);
    expect_error_edge(&bench, UNMAPPED);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == UNMAPPED);
    /* The LOAD microword is suppressed: no destination write, no NATIVE dispatch. */
    assert(bench_observe(&bench, CONS32_TOS) == UNMAPPED);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 3);
    assert(bench_observe(&bench, CONS32_IR) == OP_LOAD);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 8);
    assert(bench_observe(&bench, CONS32_NPC) == 10);
    uint32_t value = 1;
    assert(cons32_cpu_stack_buffer(bench.cpu, 0, &value) && value == UNMAPPED);
    assert(!cons32_cpu_stack_buffer(bench.cpu, 1, &value) && value == 0);
    assert(!cons32_cpu_stack_buffer(bench.cpu, CONS32_STACK_BUFFER_WORDS, &value));
    expect_halt_at_vector(&bench, UNMAPPED);
    bench_free(&bench);
}

/* The LOAD at 3EFFFD overlaps 5 at 3EFFFC: the write-back spills it, then the LOAD errors. */
static void fault_after_write_back_resets_coherence(void)
{
    Bench bench;
    const uint16_t code[] = {OP_FV, SHORT_SLOT(OP_LIT, 5), LONG_SLOTS(OP_LIT, 0x3EFFFD), OP_LOAD, OP_HALT};
    start(&bench, code, sizeof code / sizeof *code);
    run_to_vector(&bench);
    expect_error_edge(&bench, 0x3EFFFD);
    assert(peek(&bench, 0x3EFFFC) == 5);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(words);
    cons32_cpu_save(bench.cpu, words);
    assert(words[29] == 0 && words[30] == 0);
    free(words);
    bench_free(&bench);
}

/* JMP to an unmapped address: the poisoned opcode is consumed by NATIVE, which retires. */
static void fault_poisoned_prefetch_enters_vector7(void)
{
    Bench bench;
    const uint16_t code[] = {OP_FV, LONG_SLOTS(OP_JMP, UNMAPPED)};
    start(&bench, code, sizeof code / sizeof *code);
    run_to_vector(&bench);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == UNMAPPED);
    assert(bench_observe(&bench, CONS32_NPC) == UNMAPPED);
    assert(bench_observe(&bench, CONS32_IR) == OP_JMP);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);
    expect_halt_at_vector(&bench, UNMAPPED);
    bench_free(&bench);

    /* A long LIT at FFFFFC faults before admission and retains the previous IR. */
    const uint16_t edge[] = {OP_FV, LONG_SLOTS(OP_JMP, 0xFFFFFC)};
    start(&bench, edge, sizeof edge / sizeof *edge);
    poke(&bench, 0xFFFFFC, 0x01fe);
    run_to_vector(&bench);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == UNMAPPED);
    assert(bench_observe(&bench, CONS32_NPC) == 0xFFFFFC);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3F0000);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);
    bench_free(&bench);
}

/* DSP 3EFFFA has depth 1 with its TOS home misaligned, so PEEK's fill errors. */
static const uint16_t fill_code[] = {OP_FV, LONG_SLOTS(OP_SETDSP, 0x3EFFFA), OP_PEEK, OP_HALT};

static void fault_stack_fill_enters_vector7(void)
{
    Bench bench;
    start(&bench, fill_code, sizeof fill_code / sizeof *fill_code);
    run_to_vector(&bench);
    expect_error_edge(&bench, 0x3EFFFA);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == 0x3EFFFA);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_IR) == OP_PEEK);
    assert(bench_a(&bench, 1) == 0);
    bench_free(&bench);
}

static void m_source_28_reads_latch(void)
{
    Bench bench;
    start(&bench, fill_code, sizeof fill_code / sizeof *fill_code);
    expect_halt_at_vector(&bench, 0x3EFFFA);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == 0x3EFFFA);
    bench_free(&bench);
}

static void m_source_29_reads_ir_address(void)
{
    Bench bench;
    const uint16_t code[] = {SHORT_SLOT(OP_LIT, 7), OP_READIR, OP_HALT};
    start(&bench, code, sizeof code / sizeof *code);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_a(&bench, 1) == 2);
    bench_free(&bench);
}

static void expect_stopped(Bench *bench, uint32_t fault)
{
    run_edges(bench, 200);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_FAULTED);
    assert(bench_observe(bench, CONS32_FAULT) == fault);
    assert(bench_observe(bench, CONS32_FAULT_ADDRESS) == 0);
}

/* FAULT_VECTOR clear in native mode: the v1 and v2 behaviour. */
static void fault_vector_clear_still_faults(void)
{
    Bench bench;
    const uint16_t code[] = {LONG_SLOTS(OP_LIT, UNMAPPED), OP_LOAD, OP_HALT};
    start(&bench, code, sizeof code / sizeof *code);
    expect_stopped(&bench, CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_FAULT_VECTOR) == 0);
    assert(bench_observe(&bench, CONS32_TOS) == UNMAPPED);
    /* With FAULT_VECTOR set, that Memory_Error would have entered vector 7. */
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(words);
    cons32_cpu_save(bench.cpu, words);
    assert(cons32_cpu_restore(bench.cpu, words) == 1);
    words[40] = 1;
    assert(cons32_cpu_restore(bench.cpu, words) == 0);
    free(words);
    bench_free(&bench);
}

/* FAULT_VECTOR set by a microcode-only program, which never enters native mode. */
static void fault_outside_native_mode_still_faults(void)
{
    Program program;
    program_init(&program);
    emit(&program, from_m(M_ONE, DEST_M_SPACE, DEST_FAULT_VECTOR));
    emit(&program, from_m(M_ONE, DEST_A, 0));
    emit(&program, to(word(ALU_ADD, L_A, 0, M_ONE), DEST_A, 0));
    Microinstruction load = to(word(ALU_PASS_L, L_A, 0, M_ZERO), DEST_A, 3);
    load.mem = MEM_LOAD;
    emit(&program, load);
    Bench bench;
    bench_init(&bench, &program);
    expect_stopped(&bench, CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_FAULT_VECTOR) == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_MODE) == 0);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 3);
    bench_free(&bench);
}

static void fault_other_faults_unchanged(void)
{
    Bench bench;
    const uint16_t missing[] = {OP_FV, OP_UNSET};
    start(&bench, missing, sizeof missing / sizeof *missing);
    expect_stopped(&bench, CONS32_DISPATCH_MISSING);
    bench_free(&bench);

    const uint16_t trap[] = {OP_FV, OP_TRAPOP};
    start(&bench, trap, sizeof trap / sizeof *trap);
    expect_stopped(&bench, CONS32_MICRO_TRAP);
    assert(bench_observe(&bench, CONS32_FAULT_VECTOR) == 1);
    bench_free(&bench);
}

static void fault_decode_and_signals(void)
{
    Microinstruction out;
    assert(cons32_cpu_abi_version() == 22);
    assert(cons32_decode(mw((Microinstruction){.m = 28, .width = 1}), &out));
    assert(out.m == M_FAULT_ADDRESS);
    assert(cons32_decode(mw((Microinstruction){.m = 29, .width = 1}), &out));
    assert(out.m == M_IR_ADDRESS);
    assert(!cons32_decode(mw((Microinstruction){.m = 30, .width = 1}), &out));
    assert(cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 27)), &out));
    assert(out.dest == DEST_FAULT_VECTOR);
    assert(!cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 29)), &out));

    /* ONE -> FAULT_VECTOR sets it, FOUR (bit 0 clear) clears it, reset clears it. */
    Program program;
    program_init(&program);
    emit(&program, from_m(M_ONE, DEST_M_SPACE, DEST_FAULT_VECTOR));
    emit(&program, from_m(M_FOUR, DEST_M_SPACE, DEST_FAULT_VECTOR));
    Bench bench;
    bench_init(&bench, &program);
    assert(run_edges(&bench, 2) == 2);
    assert(bench_observe(&bench, CONS32_FAULT_VECTOR) == 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_FAULT_VECTOR) == 0);
    assert(run_edges(&bench, 2) == 1);
    assert(bench_observe(&bench, CONS32_BUS_PROFILE) == 1);
    bench_free(&bench);
}

/* Block words 39 (fault address) and 40 (FAULT_VECTOR) of snapshot format v5. */
static void snapshot_v5_round_trip_keeps_latch(void)
{
    Bench bench;
    start(&bench, fill_code, sizeof fill_code / sizeof *fill_code);
    run_to_vector(&bench);
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    void *copy = calloc(1, cons32_cpu_size());
    assert(words && copy);
    cons32_cpu_save(bench.cpu, words);
    assert(words[39] == 0x3EFFFA && words[40] == 1);
    cons32_cpu_init(copy);
    assert(cons32_cpu_restore(copy, words) == 1);
    assert(cons32_cpu_observe(copy, CONS32_FAULT_ADDRESS) == 0x3EFFFA);
    assert(cons32_cpu_observe(copy, CONS32_FAULT_VECTOR) == 1);
    assert(cons32_cpu_observe(copy, CONS32_MICRO_PC) == FAULT_VECTOR_ADDRESS);

    words[40] = 2;
    assert(cons32_cpu_restore(copy, words) == 0);
    words[40] = 1;
    words[39] = UINT64_C(1) << 32;
    assert(cons32_cpu_restore(copy, words) == 0);
    words[39] = 0x3EFFFA;
    words[53] = 1;
    assert(cons32_cpu_restore(copy, words) == 0);

    /* A reset CPU holds neither. */
    cons32_cpu_reset(copy);
    cons32_cpu_save(copy, words);
    assert(words[39] == 0 && words[40] == 0);
    words[39] = 4;
    assert(cons32_cpu_restore(copy, words) == 0);
    words[39] = 0;
    words[40] = 1;
    assert(cons32_cpu_restore(copy, words) == 0);
    assert(cons32_cpu_observe(copy, CONS32_FAULT_ADDRESS) == 0);
    free(copy);
    free(words);
    bench_free(&bench);
}

void test_fault(void)
{
    fault_decode_and_signals();
    fault_own_load_enters_vector7();
    fault_after_write_back_resets_coherence();
    fault_poisoned_prefetch_enters_vector7();
    fault_stack_fill_enters_vector7();
    m_source_28_reads_latch();
    m_source_29_reads_ir_address();
    fault_vector_clear_still_faults();
    fault_outside_native_mode_still_faults();
    fault_other_faults_unchanged();
    snapshot_v5_round_trip_keeps_latch();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
