/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_refresh_test.h"

#include <string.h>

/*
 * The refresh rule of bus memory v9 on the CPU's own edges. Each edge-level test runs through
 * the machine loop (cons32_machine_step) and through cons32_cpu_tick_bus. The RAM load loop
 * latches on edge 2, presents a wait on 3 and completes on 4, and repeats every three edges.
 */

#define RAM_WORD UINT32_C(0x40)

/* Ready replies in edges counted edges of the RAM load loop. */
static uint32_t loop_completions(uint32_t contract, uint32_t edges)
{
    Program program;
    refresh_load_loop(&program, RAM_WORD);
    Bench bench;
    refresh_bench(&bench, &program, contract);
    uint32_t ready = 0;
    for (uint32_t i = 0; i < edges; i++) {
        ready += (refresh_edge(&bench, true) & CONS32_BUS_READY) != 0;
        assert(contract == 9 || refresh_age(&bench) == 0);
    }
    bench_free(&bench);
    return ready;
}

static void park_program(Program *program)
{
    program_init(program);
    program->control[0] = MICRO_WAIT_IRQ_WORD;
}

static void park_bench(Bench *bench, uint32_t contract)
{
    Program program;
    park_program(&program);
    refresh_bench(bench, &program, contract);
    refresh_cpu(bench)->exec.ie = 1;
    refresh_cpu(bench)->fetch.native_mode = 1;
}

/* Runs edges batched, so a parked CPU's quiet edges are skipped. */
static void run_batched(Bench *bench, uint32_t edges)
{
    uint32_t clocks = 0, retired = 0;
    (void)cons32_machine_run(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                             bench->devices, edges, 1, &clocks, &retired);
    assert(clocks == edges);
}

static void refresh_contract_8(void)
{
    /* The NOT edge, then the loop: R on edges 5, 8, ..., 1,000 - 2. */
    assert(loop_completions(8, 1000) == 332);
    assert(loop_completions(9, 1000) < 332);

    Bench bench;
    park_bench(&bench, 8);
    for (uint32_t i = 0; i < 1000; i++) {
        refresh_edge(&bench, i % 2 == 0);
        assert(refresh_age(&bench) == 0);
    }
    run_batched(&bench, 1000);
    assert(refresh_age(&bench) == 0);
    assert(refresh_cpu(&bench)->exec.phase == CONS32_INTERRUPT_WAIT);
    bench_free(&bench);
}

/* The fill and WAIT_IRQ edges are bus-free too, so the count starts at reset. */
static void free_idle_on(int path)
{
    Bench bench;
    park_bench(&bench, 9);
    static const uint32_t spans[] = {63, 1, 136};
    static const uint32_t ages[] = {63, 0, 8};
    for (uint32_t s = 0; s < 3; s++) {
        if (path == 2) {
            run_batched(&bench, spans[s]);
        } else {
            for (uint32_t i = 0; i < spans[s]; i++) {
                refresh_edge(&bench, path == 0);
            }
        }
        assert(refresh_age(&bench) == ages[s]);
    }
    assert(refresh_cpu(&bench)->exec.phase == CONS32_INTERRUPT_WAIT);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 200);
    bench_free(&bench);
}

static void refresh_free_idle(void)
{
    for (int path = 0; path < 3; path++) {
        free_idle_on(path);
    }
}

static uint32_t stepped_free(uint32_t age, uint32_t edges)
{
    Cpu cpu = {.bus_contract_9 = true, .refresh_age = age};
    for (uint32_t i = 0; i < edges; i++) {
        refresh_settle(&cpu, false, true);
    }
    return cpu.refresh_age;
}

static uint32_t quiet(uint32_t age, uint32_t edges)
{
    Cpu cpu = {.bus_contract_9 = true, .refresh_age = age};
    refresh_quiet(&cpu, edges);
    return cpu.refresh_age;
}

static void refresh_quiet_closed_form(void)
{
    static const uint32_t cases[][3] = {{0, 200, 8}, {100, 1, 0}, {100, 10, 9}, {63, 1, 0},
                                        {10, 53, 63}};
    for (uint32_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        assert(quiet(cases[i][0], cases[i][1]) == cases[i][2]);
        assert(stepped_free(cases[i][0], cases[i][1]) == cases[i][2]);
    }
    for (uint32_t age = 0; age <= 114; age++) {
        for (uint32_t edges = 0; edges < 300; edges++) {
            assert(quiet(age, edges) == stepped_free(age, edges));
        }
    }
    Cpu contract_8 = {.refresh_age = 0};
    refresh_quiet(&contract_8, 1000);
    assert(contract_8.refresh_age == 0);
}

/* Thirty straight-line loads cover edges 2 to 91; edge 92 retires a word with no access. */
static void needs_idle_edge_on(bool machine)
{
    Program program;
    program_init(&program);
    for (uint32_t i = 0; i < 30; i++) {
        Microinstruction load = to(word(ALU_PASS_L, L_A, 0, M_ZERO), DEST_A, 1);
        load.mem = MEM_LOAD;
        emit(&program, load);
    }
    emit(&program, to(word(ALU_PASS_L, L_A, 1, M_ZERO), DEST_A, 2));
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_ALWAYS, .target = 31});
    Bench bench;
    refresh_bench(&bench, &program, 9);
    for (uint32_t edge = 1; edge <= 91; edge++) {
        refresh_edge(&bench, machine);
        assert(refresh_age(&bench) == edge);
    }
    assert(bus_free(refresh_cpu(&bench)) && refresh_cpu(&bench)->exec.pc == 30);
    refresh_edge(&bench, machine);
    assert(refresh_age(&bench) == 0);
    assert(refresh_cpu(&bench)->exec.pc == 31);
    refresh_edge(&bench, machine);
    assert(refresh_age(&bench) == 1);
    bench_free(&bench);
}

static void refresh_free_needs_idle_edge(void)
{
    needs_idle_edge_on(true);
    needs_idle_edge_on(false);
}

static Bench forced_bench(bool machine, uint32_t waited)
{
    Program program;
    refresh_load_loop(&program, RAM_WORD);
    Bench bench;
    refresh_bench(&bench, &program, 9);
    poke(&bench, RAM_WORD, 0x11111111);
    do {
        refresh_edge(&bench, machine);
    } while (bus_free(refresh_cpu(&bench)) || refresh_cpu(&bench)->bus.waited != waited);
    refresh_cpu(&bench)->refresh_age = 110;
    return bench;
}

/* The deadline edge would latch the next load: it is the stall edge and latches nothing. */
static void stall_on_issue(bool machine)
{
    Bench bench = forced_bench(machine, 1);
    Cpu *cpu = refresh_cpu(&bench);
    uint64_t clocks = cpu->exec.clocks;
    assert(refresh_edge(&bench, machine) & CONS32_BUS_READY);
    assert(cpu->refresh_age == 111 && bus_free(cpu));
    assert(refresh_edge(&bench, machine) == 0);
    assert(cpu->refresh_age == 0 && bus_free(cpu) && cpu->list_bus.deny == 0);
    assert(cpu->exec.clocks == clocks + 2);
    assert(refresh_edge(&bench, machine) == 0);
    assert(cpu->bus.command == CONS32_BUS_READ && cpu->bus.waited == 0);
    assert(refresh_edge(&bench, machine) == 0);
    assert((refresh_edge(&bench, machine) & CONS32_BUS_READY) != 0);
    assert(cpu->refresh_age == 3 && cpu->exec.clocks == clocks + 5);
    assert(bench_a(&bench, 1) == 0x11111111);
    bench_free(&bench);
}

/* The deadline edge completes a load: the data arrives and only the next issue moves. */
static void complete_on_forced(bool machine)
{
    Bench bench = forced_bench(machine, 0);
    Cpu *cpu = refresh_cpu(&bench);
    poke(&bench, RAM_WORD, 0x22222222);
    assert(refresh_edge(&bench, machine) == 0);
    assert(cpu->refresh_age == 111);
    uint64_t reply = refresh_edge(&bench, machine);
    assert(reply == (CONS32_BUS_READY | 0x22222222));
    assert(cpu->refresh_age == 0 && bench_a(&bench, 1) == 0x22222222);
    assert(refresh_edge(&bench, machine) == 0);
    assert(cpu->bus.command == CONS32_BUS_READ && cpu->refresh_age == 1);
    bench_free(&bench);
}

static void refresh_forced_stall(void)
{
    stall_on_issue(true);
    stall_on_issue(false);
    complete_on_forced(true);
    complete_on_forced(false);
}

/* A ROM read holds the latch through two waits: the refresh takes its completion edge. */
static void forced_waits_on(bool machine)
{
    Program program;
    refresh_load_loop(&program, CONS32_ROM_BASE);
    Bench bench;
    refresh_bench(&bench, &program, 9);
    static const uint8_t word_bytes[] = {0x78, 0x56, 0x34, 0x12};
    memcpy(bench.rom, word_bytes, sizeof word_bytes);
    Cpu *cpu = refresh_cpu(&bench);
    do {
        refresh_edge(&bench, machine);
    } while (bus_free(cpu) || cpu->bus.waited != 0);
    cpu->refresh_age = 111;
    cpu->exec.a[1] = 0;
    assert(refresh_edge(&bench, machine) == 0 && cpu->refresh_age == 112);
    assert(refresh_edge(&bench, machine) == 0 && cpu->refresh_age == 113);
    assert(refresh_edge(&bench, machine) == (CONS32_BUS_READY | 0x12345678));
    assert(cpu->refresh_age == 0 && bench_a(&bench, 1) == 0x12345678);
    assert(refresh_edge(&bench, machine) == 0);
    assert(cpu->bus.command == CONS32_BUS_READ && cpu->refresh_age == 1);
    bench_free(&bench);
}

static void refresh_forced_waits_for_latch(void)
{
    forced_waits_on(true);
    forced_waits_on(false);
}

static void refresh_reset(void)
{
    Program program;
    refresh_load_loop(&program, RAM_WORD);
    Bench bench;
    refresh_bench(&bench, &program, 9);
    for (uint32_t i = 0; i < 50; i++) {
        refresh_edge(&bench, true);
    }
    assert(refresh_age(&bench) == 50);
    cons32_cpu_reset(bench.cpu);
    assert(refresh_age(&bench) == 0 && refresh_cpu(&bench)->bus_contract_9);
    bench_free(&bench);
}

/* ABI v22 signals: the contract, REFRESH_AGE and the host-only refresh counts. */
static void refresh_observe(void)
{
    Program program;
    park_program(&program);
    Bench bench;
    bench_init(&bench, &program);
    assert(bench_observe(&bench, CONS32_BUS_CONTRACT) == 8);
    assert(bench_observe(&bench, CONS32_REFRESH_AGE) == 0);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(bench_observe(&bench, CONS32_BUS_CONTRACT) == 9);
    refresh_cpu(&bench)->exec.ie = 1;
    refresh_cpu(&bench)->fetch.native_mode = 1;
    for (uint32_t i = 0; i < 200; i++) {
        refresh_edge(&bench, i % 2 == 0);
    }
    assert(bench_observe(&bench, CONS32_REFRESH_AGE) == 8);
    assert(bench_observe(&bench, CONS32_REFRESH_EDGES) == 3);
    assert(bench_observe(&bench, CONS32_REFRESH_STALL_EDGES) == 0);
    run_batched(&bench, 200);
    assert(bench_observe(&bench, CONS32_REFRESH_EDGES) == 6);
    cons32_cpu_reset(bench.cpu);
    assert(bench_observe(&bench, CONS32_REFRESH_EDGES) == 0);
    assert(bench_observe(&bench, CONS32_REFRESH_STALL_EDGES) == 0);
    assert(bench_observe(&bench, CONS32_BUS_CONTRACT) == 9);
    bench_free(&bench);

    /* The Stage 2 stall scene: one forced edge denies the next load. complete_on_forced and
     * the ROM wait scene deny nothing. */
    for (int machine = 0; machine < 2; machine++) {
        Bench stalled = forced_bench(machine, 1);
        refresh_edge(&stalled, machine);
        assert(bench_observe(&stalled, CONS32_REFRESH_STALL_EDGES) == 0);
        refresh_edge(&stalled, machine);
        assert(bench_observe(&stalled, CONS32_REFRESH_STALL_EDGES) == 1);
        assert(bench_observe(&stalled, CONS32_REFRESH_EDGES) >= 1);
        cons32_cpu_reset(stalled.cpu);
        assert(bench_observe(&stalled, CONS32_REFRESH_STALL_EDGES) == 0);
        bench_free(&stalled);
        Bench completing = forced_bench(machine, 0);
        refresh_edge(&completing, machine);
        refresh_edge(&completing, machine);
        assert(bench_observe(&completing, CONS32_REFRESH_STALL_EDGES) == 0);
        bench_free(&completing);
    }
}

void test_cpu_refresh(void)
{
    refresh_contract_8();
    refresh_free_idle();
    refresh_quiet_closed_form();
    refresh_free_needs_idle_edge();
    refresh_forced_stall();
    refresh_forced_waits_for_latch();
    refresh_reset();
    refresh_observe();
    test_cpu_refresh_mixed();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
