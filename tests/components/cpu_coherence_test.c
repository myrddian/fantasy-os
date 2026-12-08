/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_program.h"
#include "stack.h"

static const uint64_t READY = CONS32_BUS_READY;

static void expect_event(const BusEvent *event, uint64_t clock, uint32_t command, uint32_t address,
                         uint32_t data, uint32_t waited, uint64_t response)
{
    assert(event->clock == clock);
    assert(event->command == command);
    assert(event->address == address);
    assert(event->lanes == 0xF);
    assert(event->data == data);
    assert(event->waited == waited);
    assert(event->response == response);
}

static void load_aliasing_buffer_writes_back(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 1, 0xAAAA);   /* edges 7-14 */
    emit_constant(&program, 2, 0x3EFFFC); /* edges 15-16 */
    emit(&program, push_a(1)); /* 17 */
    Microinstruction load = to(word(ALU_PASS_L, L_A, 2, M_ZERO), DEST_A, 5);
    load.mem = MEM_LOAD;
    emit(&program, load);
    uint32_t read_tos = emit(&program, to(word(ALU_PASS_M, L_A, 0, M_TOS), DEST_A, 6));
    Bench bench;
    bench_init(&bench, &program);

    /*
     * The PUSH retires on 17. The LOAD latches the coherence spill on 18, which waits on 19 and
     * is ready on 20. The LOAD latches its own read on 21, waits on 22 and retires on 23.
     */
    assert(run_edges(&bench, 23) == 23);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == read_tos);
    assert(bench_a(&bench, 5) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench.ram[0x3EFFFC] == 0xAA && bench.ram[0x3EFFFD] == 0xAA);

    /* The TOS read fills on 24-26 and retires on 27. HALT retires on 28. */
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 28);
    assert(bench_a(&bench, 6) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_TOS) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 6);
    expect_event(&bench.log[0], 19, CONS32_BUS_WRITE, 0x3EFFFC, 0xAAAA, 0, 0);
    expect_event(&bench.log[1], 20, CONS32_BUS_WRITE, 0x3EFFFC, 0xAAAA, 1, READY);
    expect_event(&bench.log[2], 22, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[3], 23, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 0xAAAA);
    expect_event(&bench.log[4], 25, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[5], 26, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 0xAAAA);
    bench_free(&bench);
}

/* Writes back two entries deepest first, then fills both shallowest first. */
static void aliasing_tos_spills_and_fills_two(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFF8); /* edges 7-8 */
    emit(&program, push_m(M_ONE));        /* 9 */
    emit(&program, push_m(M_FOUR));       /* 10 */
    Microinstruction load = to(word(ALU_PASS_L, L_A, 2, M_ZERO), DEST_A, 5);
    load.mem = MEM_LOAD;
    emit(&program, load);
    emit(&program, add_nos_tos_pop());
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    /*
     * LOAD: spill depth 2 latched on 11, ready on 13, where the depth 1 spill latches. It is ready
     * on 15. The read latches on 16 and retires on 18. ADD: fill depth 1 latched on 19, ready on
     * 21, where the depth 2 fill latches. It is ready on 23 and the ADD retires on 24. HALT on 25.
     */
    assert(bench_observe(&bench, CONS32_CLOCKS) == 25);
    assert(bench_a(&bench, 5) == 4);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 10);
    expect_event(&bench.log[0], 12, CONS32_BUS_WRITE, 0x3EFFFC, 1, 0, 0);
    expect_event(&bench.log[1], 13, CONS32_BUS_WRITE, 0x3EFFFC, 1, 1, READY);
    expect_event(&bench.log[2], 14, CONS32_BUS_WRITE, 0x3EFFF8, 4, 0, 0);
    expect_event(&bench.log[3], 15, CONS32_BUS_WRITE, 0x3EFFF8, 4, 1, READY);
    expect_event(&bench.log[4], 17, CONS32_BUS_READ, 0x3EFFF8, 0, 0, 0);
    expect_event(&bench.log[5], 18, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 4);
    expect_event(&bench.log[6], 20, CONS32_BUS_READ, 0x3EFFF8, 0, 0, 0);
    expect_event(&bench.log[7], 21, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 4);
    expect_event(&bench.log[8], 22, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[9], 23, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 1);
    bench_free(&bench);
}

static uint32_t ram_word(const Bench *bench, uint32_t address)
{
    const uint8_t *bytes = &bench->ram[address];
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

/*
 * The write-back of depths 1-2 runs ahead of the refill of NOS, which the STORE reads as data.
 * Spills latch on 11 and 13 (ready 13 and 15), fills on 15 and 17 (ready 17 and 19), the STORE
 * latches on 20 and retires on 22, merging into the refilled TOS. HALT retires on 23.
 */
static void store_nos_over_tos_home_completes(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFF8); /* edges 7-8 */
    emit(&program, push_m(M_ONE));        /* 9 */
    emit(&program, push_m(M_FOUR));       /* 10 */
    Microinstruction store = word(ALU_PASS_L, L_A, 2, M_NOS);
    store.mem = MEM_STORE;
    emit(&program, store);
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 23);
    assert(ram_word(&bench, 0x3EFFF8) == 1);
    assert(ram_word(&bench, 0x3EFFFC) == 1);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFF8);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 2);
    assert(bench_observe(&bench, CONS32_TOS) == 1);
    assert(bench_observe(&bench, CONS32_NOS) == 1);
    assert(bench.logged == 10);
    expect_event(&bench.log[1], 13, CONS32_BUS_WRITE, 0x3EFFFC, 1, 1, READY);
    expect_event(&bench.log[3], 15, CONS32_BUS_WRITE, 0x3EFFF8, 4, 1, READY);
    expect_event(&bench.log[5], 17, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 4);
    expect_event(&bench.log[7], 19, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 1);
    expect_event(&bench.log[9], 22, CONS32_BUS_WRITE, 0x3EFFF8, 1, 1, READY);
    bench_free(&bench);
}

/*
 * Native ! with the address equal to DSP: PASS_L TOS NOS STORE POP2. Spills latch on 12 and 14,
 * fills on 16 and 18, the STORE latches on 21 and retires on 23 with the stack empty. HALT on 24.
 */
static void native_store_at_dsp_completes(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFF8); /* edges 7-8 */
    emit_constant(&program, 3, 7);        /* 9 */
    emit(&program, push_a(3));            /* 10 */
    emit(&program, push_a(2));            /* 11 */
    Microinstruction store = with_stack(word(ALU_PASS_L, L_TOS, 0, M_NOS), STACK_POP2);
    store.mem = MEM_STORE;
    emit(&program, store);
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 24);
    assert(ram_word(&bench, 0x3EFFF8) == 7);
    assert(ram_word(&bench, 0x3EFFFC) == 7);
    assert(bench_observe(&bench, CONS32_DSP) == STACK_BASE);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench.logged == 10);
    expect_event(&bench.log[1], 14, CONS32_BUS_WRITE, 0x3EFFFC, 7, 1, READY);
    expect_event(&bench.log[3], 16, CONS32_BUS_WRITE, 0x3EFFF8, 0x3EFFF8, 1, READY);
    expect_event(&bench.log[5], 18, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 0x3EFFF8);
    expect_event(&bench.log[7], 20, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 7);
    expect_event(&bench.log[9], 23, CONS32_BUS_WRITE, 0x3EFFF8, 7, 1, READY);
    bench_free(&bench);
}

/*
 * An own STOREB with PUSH writes the low byte of M to lane 0 of the address that becomes the new
 * TOS home. The push puts the address 0x003EFFFC in TOS, then the snoop merges the byte 1 into
 * lane 0, giving 0x003EFF01. RAM holds only the written lane, so it is 1 until TOS spills.
 */
static void own_storeb_merges_into_new_tos(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFFC);
    Microinstruction store = with_stack(to(word(ALU_PASS_L, L_A, 2, M_ONE), DEST_M_SPACE, DEST_TOS),
                                        STACK_PUSH);
    store.mem = MEM_STOREB;
    emit(&program, store);
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(ram_word(&bench, 0x3EFFFC) == 0x00000001);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 0x003EFF01);
    bench_free(&bench);
}

/*
 * An own STORE with PUSH writes M15 to the address that becomes the new TOS home. The push
 * commits the address into TOS first, then the store's write snoops over it with all four lanes.
 */
static void own_store_push_into_new_tos_home(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFFC);
    Microinstruction store = with_stack(to(word(ALU_PASS_L, L_A, 2, 15), DEST_M_SPACE, DEST_TOS),
                                        STACK_PUSH);
    store.mem = MEM_STORE;
    emit(&program, store);
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(ram_word(&bench, 0x3EFFFC) == 0xFFFFFFFF);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 0xFFFFFFFF);
    bench_free(&bench);
}

/* Check both sides of a four-byte MEM word against unaligned and wrapping stack homes. */
static void wrapped_write_back_floor(void)
{
    Cpu cpu = {0};
    uint32_t count = CONS32_STACK_BUFFER_WORDS;
    for (uint32_t skew = 0; skew < 4; skew++) {
        cpu.stack.dsp = UINT32_C(0xffffff80) + skew;
        cpu.stack.count = count;
        for (uint32_t offset = 0; offset <= 4 * count + 12; offset += 4) {
            uint32_t word = UINT32_C(0xffffff78) + offset;
            uint32_t expected = count;
            for (uint32_t index = 0; index < count; index++) {
                uint32_t home = cpu.stack.dsp + 4u * index;
                if (word - home < 4 || home - word < 4) {
                    expected = index;
                    break;
                }
            }
            cpu.bus = (BusState){0};
            stack_reset_write_back(&cpu);
            assert(stack_write_back(&cpu, word) == (expected < count));
            if (expected < count) {
                assert(cpu.stack.write_back_floor == expected);
            }
        }
    }
}

void test_coherence(void)
{
    wrapped_write_back_floor();
    own_storeb_merges_into_new_tos();
    own_store_push_into_new_tos_home();
    load_aliasing_buffer_writes_back();
    aliasing_tos_spills_and_fills_two();
    store_nos_over_tos_home_completes();
    native_store_at_dsp_completes();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
