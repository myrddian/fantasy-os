/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"
#include <string.h>

/*
 * Word indices of the CPU block, written from spec/abi/packed-native-v6.md and not from the
 * implementation.
 */
enum {
    W_PHASE = 0,
    W_FAULT = 3,
    W_MIR = 7,
    W_MIR_VALID = 8,
    W_IR = 12,
    W_IR_ADDRESS = 13,
    W_QUEUED = 15,
    W_WAITING = 16,
    W_WORD0 = 18,
    W_POISON0 = 20,
    W_DSP = 22,
    W_BUFFERED = 28,
    W_WRITE_BACK = 29,
    W_BUS_COMMAND = 31,
    W_BUS_ADDRESS = 32,
    W_BUS_PURPOSE = 36,
    W_PROFILE = 41,
    W_OPERAND = 49,
    W_OPERAND_VALID = 50,
    W_NATIVE_LENGTH = 51,
    W_FAULT_PC = 52,
    W_RESERVED = 53,
    W_STACK = 64,
    W_RETURNS = 400,
    W_DISPATCH = 432,
    W_CONTROL = 1456,
    WORDS = CONS32_CPU_SNAPSHOT_WORDS
};

typedef struct {
    uint32_t address, value;
} Poke;

static void save_words(const Bench *bench, uint64_t *words)
{
    cons32_cpu_save(bench->cpu, words);
}

static void expect_same_observation(const Bench *a, const Bench *b)
{
    for (uint32_t signal = CONS32_MICRO_PC; signal <= CONS32_FAULT_PC; signal++) {
        assert(bench_observe(a, signal) == bench_observe(b, signal));
    }
    for (uint32_t i = 0; i < CONS32_A_WORDS; i++) {
        assert(bench_a(a, i) == bench_a(b, i));
    }
    assert(memcmp(a->ram, b->ram, CONS32_RAM_BYTES) == 0);
}

static void load_ram(Bench *bench, const Poke *pokes, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        poke(bench, pokes[i].address, pokes[i].value);
    }
}

/* Restores words into other with the RAM of bench, checks the edge state, runs to the end. */
static void restore_and_finish(const Bench *bench, Bench *other, const uint64_t *words,
                               const Bench *reference)
{
    static uint64_t again[WORDS], end_a[WORDS], end_b[WORDS];
    assert(cons32_cpu_restore(other->cpu, words) == 1);
    memcpy(other->ram, bench->ram, CONS32_RAM_BYTES);
    cons32_cpu_save(other->cpu, again);
    assert(memcmp(words, again, sizeof again) == 0);
    expect_same_observation(bench, other);
    uint32_t request[5], twin[5];
    request[0] = cons32_cpu_bus_request(bench->cpu, &request[1], &request[2], &request[3], &request[4]);
    twin[0] = cons32_cpu_bus_request(other->cpu, &twin[1], &twin[2], &twin[3], &twin[4]);
    assert(memcmp(request, twin, sizeof request) == 0);
    run_edges(other, 5000);
    expect_same_observation(reference, other);
    cons32_cpu_save(reference->cpu, end_a);
    cons32_cpu_save(other->cpu, end_b);
    assert(memcmp(end_a, end_b, sizeof end_a) == 0);
}

/* Snapshots at every edge of the run, restores into a second CPU and compares completions. */
static void round_trip_every_edge(const Program *program, const Poke *pokes, uint32_t n)
{
    static uint64_t words[WORDS];
    Bench bench, other, reference;
    bench_init(&bench, program);
    bench_init(&other, program);
    bench_init(&reference, program);
    load_ram(&bench, pokes, n);
    load_ram(&reference, pokes, n);
    uint32_t total = run_edges(&reference, 5000);
    assert(bench_observe(&reference, CONS32_PHASE) == CONS32_HALTED);
    assert(total > 5);

    for (uint32_t edge = 0; edge <= total; edge++) {
        save_words(&bench, words);
        /* The twin starts from a cold CPU that holds no program at all. */
        cons32_cpu_init(other.cpu);
        other.logged = 0;
        restore_and_finish(&bench, &other, words, &reference);
        assert(run_edges(&bench, 1) == (edge < total ? 1u : 0u));
    }
    bench_free(&bench);
    bench_free(&other);
    bench_free(&reference);
}

static void deep_push_program(Program *program)
{
    prelude(program, 20, 2);
    emit_constant(program, 2, 100);
    emit_constant(program, 1, 99);
    uint32_t push_loop = emit(program, push_a(2));
    Microinstruction count = to(word(ALU_SUB, L_A, 2, M_ONE), DEST_A, 2);
    count.flags = 1;
    emit(program, count);
    emit(program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = push_loop});
    uint32_t pop_loop =
        emit(program, with_stack(to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5), STACK_POP));
    count.a = 1;
    count.dest = 1;
    emit(program, count);
    emit(program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = pop_loop});
    emit(program, to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5));
}

/* Spills the aliased entries deepest first, refills them and merges the store: write-back state. */
static void write_back_program(Program *program)
{
    prelude(program, 20, 2);
    emit_constant(program, 2, 0x3EFFF8);
    emit(program, push_m(M_ONE));
    emit(program, push_m(M_FOUR));
    Microinstruction store = word(ALU_PASS_L, L_A, 2, M_NOS);
    store.mem = MEM_STORE;
    emit(program, store);
}

/* Three entries, and a LOAD at the home of the middle one: the write-back floor is above zero. */
static void floor_program(Program *program)
{
    prelude(program, 20, 2);
    emit_constant(program, 2, 0x3EFFF8);
    emit(program, push_m(M_ONE));
    emit(program, push_m(M_FOUR));
    emit(program, push_m(M_ONE));
    Microinstruction load = to(word(ALU_PASS_L, L_A, 2, M_ZERO), DEST_A, 5);
    load.mem = MEM_LOAD;
    emit(program, load);
}

static void write_back_floor_is_stored(void)
{
    Program program;
    floor_program(&program);
    Bench bench;
    bench_init(&bench, &program);
    uint64_t words[WORDS];
    bool seen = false;
    while (run_edges(&bench, 1) == 1) {
        save_words(&bench, words);
        seen = seen || (words[W_WRITE_BACK] == 1 && words[W_WRITE_BACK + 1] == 1);
    }
    assert(seen);
    bench_free(&bench);
    round_trip_every_edge(&program, NULL, 0);
}

static void snapshot_round_trip_every_edge(void)
{
    Program program;
    deep_push_program(&program);
    round_trip_every_edge(&program, NULL, 0);
    write_back_program(&program);
    round_trip_every_edge(&program, NULL, 0);
    write_back_floor_is_stored();
}

static void native_round_trip_every_edge(void)
{
    Program program;
    native_init(&program, true, false);
    lit_handler(&program);
    add_handler(&program);
    halt_handler(&program);
    /* Short 2, upper-slot long 3 (the operand at 4), then ADD and HALT. */
    const Poke code[] = {{0, 0x01fe0201}, {4, 3}, {8, OP_ADD}};
    round_trip_every_edge(&program, code, 3);

    /* Queue entries that the bus rejected, and a refetch of the words behind NPC. */
    Program edge;
    native_init(&edge, false, false);
    jmp_handler(&edge);
    handler(&edge, OP_DUP, native(word(ALU_PASS_L, L_A, 0, M_ZERO)));
    halt_handler(&edge);
    const Poke far[] = {{0, 0xFFF80EFE}, {4, 0x000000FF}, {0xFFFFF8, 0x00020002}, {0xFFFFFC, 0x00000002}};
    round_trip_every_edge(&edge, far, 4);
}

/* A FILL is latched with waited = 0 on the edge after the last of the 100 pushes begins to drain. */
static void restore_mid_fill_replays(void)
{
    static uint64_t words[WORDS];
    Program program;
    deep_push_program(&program);
    Bench bench, other, reference;
    bench_init(&bench, &program);
    bench_init(&other, &program);
    bench_init(&reference, &program);
    bool found = false;
    for (uint32_t edge = 0; edge < 5000 && !found; edge++) {
        uint32_t address, data, lanes, waited;
        run_edges(&bench, 1);
        uint32_t command = cons32_cpu_bus_request(bench.cpu, &address, &data, &lanes, &waited);
        found = command == CONS32_BUS_READ && waited == 0 && address >= 0x3EFF70 &&
                address < STACK_BASE;
    }
    assert(found);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);
    save_words(&bench, words);
    assert(words[W_BUS_COMMAND] == CONS32_BUS_READ);
    assert(words[W_BUS_ADDRESS] >= 0x3EFF70 && words[W_BUS_ADDRESS] < STACK_BASE);
    assert(words[W_BUS_PURPOSE] == 2);
    run_edges(&reference, 5000);
    restore_and_finish(&bench, &other, words, &reference);
    assert(bench_observe(&other, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_a(&other, 5) == 5050);
    bench_free(&bench);
    bench_free(&other);
    bench_free(&reference);
}

static void expect_rejected(const Bench *target, const uint64_t *words)
{
    uint32_t size = cons32_cpu_size();
    unsigned char *before = malloc(size);
    assert(before);
    memcpy(before, target->cpu, size);
    assert(cons32_cpu_restore(target->cpu, words) == 0);
    assert(memcmp(before, target->cpu, size) == 0);
    free(before);
}

static void reject_with(const Bench *target, const uint64_t *good, uint32_t index, uint64_t value)
{
    static uint64_t words[WORDS];
    memcpy(words, good, sizeof words);
    words[index] = value;
    expect_rejected(target, words);
}

static void restore_rejects_invalid(void)
{
    static uint64_t good[WORDS], words[WORDS];
    Program program, other;
    deep_push_program(&program);
    native_init(&other, true, false);
    halt_handler(&other);
    Bench bench, target;
    bench_init(&bench, &program);
    bench_init(&target, &other);
    run_edges(&bench, 60);
    assert(bench_observe(&bench, CONS32_BUFFERED) > 1);
    save_words(&bench, good);
    run_edges(&target, 9);

    reject_with(&target, good, W_PHASE, 1);
    reject_with(&target, good, W_PHASE, 5);
    reject_with(&target, good, W_PHASE, 7);
    reject_with(&target, good, W_BUFFERED, 65);
    reject_with(&target, good, W_QUEUED, 3);
    reject_with(&target, good, W_CONTROL + 100, UINT64_C(8) << 60);
    reject_with(&target, good, W_DISPATCH + 7, 4097);
    reject_with(&target, good, W_DISPATCH + 7, UINT64_C(1) << 32);
    reject_with(&target, good, W_MIR_VALID, 0);
    reject_with(&target, good, W_MIR, UINT64_C(8) << 60);
    reject_with(&target, good, W_WAITING, 1);
    reject_with(&target, good, W_FAULT, 3);
    reject_with(&target, good, W_WRITE_BACK, 3);
    reject_with(&target, good, W_RESERVED, 1);
    reject_with(&target, good, W_STACK + 63, 9);
    reject_with(&target, good, W_RETURNS, 4096);
    reject_with(&target, good, W_POISON0, 1);
    reject_with(&target, good, W_BUS_PURPOSE, 9);
    reject_with(&target, good, W_BUS_COMMAND, 3);
    reject_with(&target, good, W_DSP, UINT64_C(1) << 32);

    memcpy(words, good, sizeof words);
    words[W_BUS_COMMAND] = CONS32_BUS_WRITE;
    words[W_BUS_PURPOSE] = 2;
    words[W_BUS_ADDRESS] = 0;
    expect_rejected(&target, words);
    bench_free(&bench);
    bench_free(&target);
}

static void debugger_flush_wait_replays(void)
{
    Program program;
    native_init(&program, true, false);
    handler(&program, 0x43, native(word(ALU_PASS_L, L_A, 0, M_ZERO)));
    handler(&program, OP_LIT, to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_RPUSH));
    emit(&program, native(push_m(M_NEXT_WORD)));
    halt_handler(&program);
    static uint64_t words[WORDS];
    Bench bench, other, reference;
    bench_init(&bench, &program);
    bench_init(&other, &program);
    bench_init(&reference, &program);
    poke(&bench, 0, 0x01fe0043); /* NOP, long LIT */
    poke(&bench, 4, 0x12345678);
    assert(run_edges(&bench, 15) == 15);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND) == 0x12345678);

    bench.ram[8] = 0x43;
    cons32_cpu_snoop_ram_write(bench.cpu, 8, 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_EXECUTE);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 15);
    assert(bench_observe(&bench, CONS32_NATIVE_OPERAND_VALID) == 1);
    save_words(&bench, words);
    assert(words[W_BUS_COMMAND] == 0);
    assert(words[W_OPERAND] == 0x12345678 && words[W_OPERAND_VALID] == 1);
    assert(words[W_NATIVE_LENGTH] == 6 && words[W_FAULT_PC] == 0);

    reject_with(&other, words, W_PROFILE, 0);
    reject_with(&other, words, W_OPERAND_VALID, 0);
    reject_with(&other, words, W_OPERAND_VALID, 2);
    reject_with(&other, words, W_NATIVE_LENGTH, 4);
    reject_with(&other, words, W_IR, 0x43);
    reject_with(&other, words, W_IR_ADDRESS, 3);

    memcpy(reference.ram, bench.ram, CONS32_RAM_BYTES);
    assert(cons32_cpu_restore(reference.cpu, words) == 1);
    run_edges(&reference, 100);
    assert(bench_observe(&reference, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&reference, CONS32_TOS) == 0x12345678);
    restore_and_finish(&bench, &other, words, &reference);
    bench_free(&reference);
    bench_free(&other);
    bench_free(&bench);
}

void test_snapshot(void)
{
    assert(CONS32_CPU_SNAPSHOT_WORDS == WORDS);
    snapshot_round_trip_every_edge();
    native_round_trip_every_edge();
    debugger_flush_wait_replays();
    restore_mid_fill_replays();
    restore_rejects_invalid();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
