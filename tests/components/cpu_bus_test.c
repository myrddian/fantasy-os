/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"

static const uint64_t READY = CONS32_BUS_READY;

static Microinstruction op(uint32_t alu, uint32_t a, uint32_t m)
{
    return (Microinstruction){.alu = alu, .a = a, .m = m};
}

static Microinstruction to_a(Microinstruction word, uint32_t dest)
{
    word.dest_kind = DEST_A;
    word.dest = dest;
    return word;
}

static Microinstruction with_mem(Microinstruction word, uint32_t mem)
{
    word.mem = mem;
    return word;
}

static void expect_event(const BusEvent *event, uint64_t clock, uint32_t command, uint32_t address,
                         uint32_t lanes, uint32_t data, uint32_t waited, uint64_t response)
{
    assert(event->clock == clock);
    assert(event->command == command);
    assert(event->address == address);
    assert(event->lanes == lanes);
    assert(event->data == data);
    assert(event->waited == waited);
    assert(event->response == response);
}

/* examples/memory.uasm, hand-encoded. */
static void memory_ops_timing(void)
{
    Program program;
    program_init(&program);
    emit(&program, to_a(op(ALU_PASS_M, 0, M_FOUR), 0));
    Microinstruction not_m0 = op(ALU_NOT, 1, M_ZERO);
    not_m0.dest_kind = DEST_M_SPACE;
    emit(&program, not_m0);
    emit(&program, with_mem(op(ALU_PASS_L, 0, 0), MEM_STORE));
    emit(&program, with_mem(op(ALU_ADD, 0, M_ONE), MEM_STOREB));
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 0, M_ZERO), MEM_LOAD), 2));
    Bench bench;
    bench_init(&bench, &program);

    assert(run_edges(&bench, 5) == 5);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 2);
    for (uint32_t i = 4; i < 8; i++) {
        assert(bench.ram[i] == 0);
    }

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 13);
    assert(bench_a(&bench, 2) == 0xFFFF01FF);
    assert(bench.ram[4] == 0xFF && bench.ram[5] == 0x01 && bench.ram[6] == 0xFF && bench.ram[7] == 0xFF);
    assert(bench.logged == 6);
    expect_event(&bench.log[0], 5, CONS32_BUS_WRITE, 4, 0xF, 0xFFFFFFFF, 0, 0);
    expect_event(&bench.log[1], 6, CONS32_BUS_WRITE, 4, 0xF, 0xFFFFFFFF, 1, READY);
    expect_event(&bench.log[2], 8, CONS32_BUS_WRITE, 4, 0x2, 0x00000100, 0, 0);
    expect_event(&bench.log[3], 9, CONS32_BUS_WRITE, 4, 0x2, 0x00000100, 1, READY);
    expect_event(&bench.log[4], 11, CONS32_BUS_READ, 4, 0xF, 0, 0, 0);
    expect_event(&bench.log[5], 12, CONS32_BUS_READ, 4, 0xF, 0, 1, READY | 0xFFFF01FF);
    uint32_t address, data, lanes, waited;
    assert(cons32_cpu_bus_request(bench.cpu, &address, &data, &lanes, &waited) == CONS32_BUS_IDLE);
    assert(address == 0 && data == 0 && lanes == 0 && waited == 0);
    bench_free(&bench);
}

static void rom_load_takes_four_edges(void)
{
    Program program;
    program_init(&program);
    Microinstruction ones = op(ALU_NOT, 255, M_ZERO);
    ones.dest_kind = DEST_M_SPACE;
    ones.dest = 15;
    emit(&program, ones);
    emit_constant(&program, 0, CONS32_ROM_BASE);
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 0, M_ZERO), MEM_LOAD), 1));
    Bench bench;
    bench_init(&bench, &program);
    bench.rom[0] = 0x78;
    bench.rom[1] = 0x56;
    bench.rom[2] = 0x34;
    bench.rom[3] = 0x12;

    run_edges(&bench, 100);
    /* Fill, NOT, DEPOSIT, then the LOAD issues on 4, waits on 5 and 6 and retires on 7. */
    assert(bench_observe(&bench, CONS32_CLOCKS) == 8);
    assert(bench_a(&bench, 1) == 0x12345678);
    assert(bench.logged == 3);
    expect_event(&bench.log[0], 5, CONS32_BUS_READ, CONS32_ROM_BASE, 0xF, 0, 0, 0);
    expect_event(&bench.log[1], 6, CONS32_BUS_READ, CONS32_ROM_BASE, 0xF, 0, 1, 0);
    expect_event(&bench.log[2], 7, CONS32_BUS_READ, CONS32_ROM_BASE, 0xF, 0, 2, READY | 0x12345678);
    bench_free(&bench);
}

static void device_load_takes_two_edges(void)
{
    Program program;
    program_init(&program);
    Microinstruction ones = op(ALU_NOT, 255, M_ZERO);
    ones.dest_kind = DEST_M_SPACE;
    ones.dest = 15;
    emit(&program, ones);
    emit_constant(&program, 0, 0xF0051000); /* input event count */
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 0, M_ZERO), MEM_LOAD), 1));
    Bench bench;
    bench_init(&bench, &program);
    assert(cons32_input_push(bench.devices, 0x41) == 1);

    run_edges(&bench, 100);
    /* Fill, NOT, four DEPOSITs (bits 12, 16, 18, 28-31), then the LOAD issues on 7 and retires on 8. */
    assert(bench_observe(&bench, CONS32_CLOCKS) == 9);
    assert(bench_a(&bench, 1) == 1);
    assert(bench.logged == 1);
    expect_event(&bench.log[0], 8, CONS32_BUS_READ, 0xF0051000, 0xF, 0, 0, READY | 1);
    bench_free(&bench);
}

static void unaligned_load_faults(void)
{
    Program program;
    program_init(&program);
    emit(&program, to_a(op(ALU_PASS_M, 0, M_ONE), 3));
    emit(&program, to_a(op(ALU_PASS_M, 0, M_ONE), 0));
    emit(&program, to_a(op(ALU_ADD, 0, M_ONE), 0));
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 0, M_ZERO), MEM_LOAD), 3));
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    /* The LOAD issues on edge 5 and faults on its first response edge, 6. */
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FAULTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 3);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 6);
    assert(bench_a(&bench, 3) == 1);
    assert(bench.logged == 1);
    expect_event(&bench.log[0], 6, CONS32_BUS_READ, 2, 0xF, 0, 0, READY | CONS32_BUS_ERROR);
    uint32_t address, data, lanes, waited;
    assert(cons32_cpu_bus_request(bench.cpu, &address, &data, &lanes, &waited) == CONS32_BUS_IDLE);
    bench_free(&bench);
}

static void rom_store_faults(void)
{
    Program program;
    program_init(&program);
    Microinstruction ones = op(ALU_NOT, 255, M_ZERO);
    ones.dest_kind = DEST_M_SPACE;
    ones.dest = 15;
    emit(&program, ones);
    emit_constant(&program, 0, CONS32_ROM_BASE);
    Microinstruction store = with_mem(op(ALU_PASS_L, 0, 15), MEM_STORE);
    store.flags = 1;
    emit(&program, store);
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 2);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 5);
    assert(bench_observe(&bench, CONS32_FLAGS) == 0);
    assert(bench.rom[0] == 0);
    assert(bench.logged == 1);
    expect_event(&bench.log[0], 5, CONS32_BUS_WRITE, CONS32_ROM_BASE, 0xF, 0xFFFFFFFF, 0,
                 READY | CONS32_BUS_ERROR);
    bench_free(&bench);
}

static void loadb_selects_the_byte(void)
{
    Program program;
    program_init(&program);
    emit(&program, to_a(op(ALU_PASS_M, 0, M_FOUR), 0));
    emit(&program, to_a(op(ALU_ADD, 0, M_ONE), 1));
    emit(&program, to_a(op(ALU_ADD, 1, M_ONE), 2));
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 2, M_ZERO), MEM_LOADB), 3));
    emit(&program, to_a(with_mem(op(ALU_PASS_L, 1, M_ZERO), MEM_LOADB), 4));
    Bench bench;
    bench_init(&bench, &program);
    bench.ram[4] = 0xFF;
    bench.ram[5] = 0x01;
    bench.ram[6] = 0xFF;
    bench.ram[7] = 0xFF;

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 11);
    assert(bench_a(&bench, 3) == 0xFF);
    assert(bench_a(&bench, 4) == 0x01);
    BusEvent reads[2];
    assert(bench_ready(&bench, CONS32_BUS_READ, reads, 2) == 2);
    assert(reads[0].address == 4 && reads[1].address == 4);
    assert(reads[0].lanes == 0xF);
    bench_free(&bench);
}

static void rom_and_device_and_error_timing(void)
{
    rom_load_takes_four_edges();
    device_load_takes_two_edges();
    unaligned_load_faults();
    rom_store_faults();
    loadb_selects_the_byte();
}

void test_bus(void)
{
    memory_ops_timing();
    rom_and_device_and_error_timing();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
