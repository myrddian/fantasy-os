/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"

#include <string.h>

/*
 * The host-only bus-idle counters (ABI v18). An idle edge presents no transaction and latches
 * none for the MIR's own needs. Its prefetch subset latches a prefetch, and its empty subset
 * latches nothing. Expected values follow the processor-v1 timing table.
 */

typedef struct {
    uint64_t idle, prefetch, empty;
} Idle;

static Idle idle_counts(const Bench *bench)
{
    return (Idle){bench_observe(bench, CONS32_IDLE_EDGES),
                  bench_observe(bench, CONS32_IDLE_PREFETCH_EDGES),
                  bench_observe(bench, CONS32_IDLE_EMPTY_EDGES)};
}

static void expect_idle(const Bench *bench, uint64_t idle, uint64_t prefetch, uint64_t empty)
{
    Idle counts = idle_counts(bench);
    assert(counts.idle == idle);
    assert(counts.prefetch == prefetch);
    assert(counts.empty == empty);
}

/*
 * Edge 1 fill, 2 PASS_M FOUR -> A0, 3 STORE latches, 4-5 the RAM write, 6 ADD, 7 LOAD latches,
 * 8-9 the RAM read, 10 HALT. Edges 1, 2, 6 and 10 leave the bus empty.
 */
static void build_mixed(Program *program)
{
    program_init(program);
    emit(program, to(word(ALU_PASS_M, L_A, 0, M_FOUR), DEST_A, 0));
    Microinstruction store = word(ALU_PASS_L, L_A, 0, M_ZERO);
    store.mem = MEM_STORE;
    emit(program, store);
    emit(program, to(word(ALU_ADD, L_A, 0, M_ONE), DEST_A, 1));
    Microinstruction load = to(word(ALU_PASS_L, L_A, 0, M_ZERO), DEST_A, 2);
    load.mem = MEM_LOAD;
    emit(program, load);
}

static void mixed_microprogram_counts(void)
{
    Program program;
    build_mixed(&program);
    Bench bench;
    bench_init(&bench, &program);
    expect_idle(&bench, 0, 0, 0);
    assert(run_edges(&bench, 3) == 3);
    expect_idle(&bench, 2, 0, 2);
    assert(run_edges(&bench, 100) == 7);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 10);
    expect_idle(&bench, 4, 0, 4);
    assert(run_edges(&bench, 5) == 0);
    expect_idle(&bench, 4, 0, 4);
    bench_free(&bench);
}

/*
 * native_init retires on edges 1-5 with an empty bus. Edge 6 writes NPC, waits in Fetch and
 * latches the prefetch of word 0 on the free bus. Edges 7-8 read it, and edge 8 latches word 1.
 * Edge 9 dispatches HALT (opcode 0), and edge 10 retires it as word 1 arrives.
 */
static void native_prefetch_counts(void)
{
    Program program;
    native_init(&program, false, false);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    assert(run_edges(&bench, 6) == 6);
    expect_idle(&bench, 6, 1, 5);
    assert(run_edges(&bench, 100) == 4);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 10);
    expect_idle(&bench, 6, 1, 5);
    bench_free(&bench);
}

static void reset_zeroes_counts(void)
{
    Program program;
    build_mixed(&program);
    Bench bench;
    bench_init(&bench, &program);
    run_edges(&bench, 100);
    expect_idle(&bench, 4, 0, 4);
    cons32_cpu_reset(bench.cpu);
    expect_idle(&bench, 0, 0, 0);
    bench_free(&bench);
}

/* Reading the counters on every edge changes no guest-visible signal, RAM or edge count. */
static void observing_changes_nothing(void)
{
    Program program;
    build_mixed(&program);
    Bench watched, plain;
    bench_init(&watched, &program);
    bench_init(&plain, &program);
    uint32_t edges = 0;
    while (run_edges(&watched, 1) == 1) {
        (void)idle_counts(&watched);
        edges++;
    }
    assert(run_edges(&plain, 100) == edges);
    for (uint32_t signal = CONS32_MICRO_PC; signal <= CONS32_FAULT_PC; signal++) {
        assert(bench_observe(&watched, signal) == bench_observe(&plain, signal));
    }
    assert(memcmp(watched.ram, plain.ram, CONS32_RAM_BYTES) == 0);
    assert(watched.logged == plain.logged);
    Idle a = idle_counts(&watched);
    Idle b = idle_counts(&plain);
    assert(a.idle == b.idle && a.prefetch == b.prefetch && a.empty == b.empty);
    bench_free(&plain);
    bench_free(&watched);
}

void test_bus_idle(void)
{
    assert(CONS32_IDLE_EDGES == 41 && CONS32_IDLE_EMPTY_EDGES == 43);
    mixed_microprogram_counts();
    native_prefetch_counts();
    reset_zeroes_counts();
    observing_changes_nothing();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
