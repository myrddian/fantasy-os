/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_program.h"

#include <string.h>

enum { CLOCK_WORD = 9, LATCH_WORD = 48 };

static Microinstruction read_clock(uint32_t selector, uint32_t destination)
{
    return to(word(ALU_PASS_M, L_A, selector, 30), DEST_A, destination);
}

static Microinstruction write_latch(uint32_t source)
{
    return to(word(ALU_PASS_M, L_A, 17, source), DEST_M_SPACE, 29);
}

static void spill_stalls_sampling_until_retirement(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit(&program, write_latch(M_ONE));
    for (uint32_t depth = 0; depth < CONS32_STACK_BUFFER_WORDS; depth++) {
        emit(&program, push_m(M_FOUR));
    }
    Microinstruction low =
        with_stack(to(word(ALU_PASS_M, L_A, 15, 30), DEST_M_SPACE, DEST_TOS), STACK_PUSH);
    uint32_t address = emit(&program, low);
    emit(&program, read_clock(16, 1));
    emit(&program, read_clock(17, 2));

    Bench bench, fork;
    bench_init_profile(&bench, &program, CONS32_BUS_PROFILE_V5_1);
    bench_init_profile(&fork, &program, CONS32_BUS_PROFILE_V5_1);
    assert(run_edges(&bench, 71) == 71);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == address);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 64);
    uint64_t words[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(bench.cpu, words);
    words[CLOCK_WORD] = UINT64_C(0x00000008fffffffe);
    assert(cons32_cpu_restore(bench.cpu, words));

    assert(run_edges(&bench, 1) == 1); /* Issue the spill just before rollover. */
    assert(bench_observe(&bench, CONS32_CLOCKS) == UINT64_C(0x00000008ffffffff));
    cons32_cpu_save(bench.cpu, words);
    assert(words[LATCH_WORD] == 1 && cons32_cpu_restore(fork.cpu, words));
    for (uint32_t stalled = 0; stalled < 2; stalled++) {
        assert(run_edges(&bench, 1) == 1 && run_edges(&fork, 1) == 1);
        assert(bench_observe(&bench, CONS32_CLOCK_HIGH_LATCH) == 1);
        assert(bench_observe(&fork, CONS32_CLOCK_HIGH_LATCH) == 1);
        assert(bench_observe(&bench, CONS32_MICRO_PC) == address);
    }
    assert(bench_observe(&bench, CONS32_CLOCKS) == UINT64_C(0x0000000900000001));

    assert(run_edges(&bench, 4) == 4 && run_edges(&fork, 4) == 4);
    assert(bench_observe(&bench, CONS32_TOS) == 1 && bench_observe(&fork, CONS32_TOS) == 1);
    assert(bench_observe(&bench, CONS32_CLOCK_HIGH_LATCH) == 9);
    assert(bench_a(&bench, 1) == 9 && bench_a(&bench, 2) == 9);
    assert(bench.log[1].clock == UINT64_C(0x0000000900000001) &&
           (bench.log[1].response & CONS32_BUS_READY));

    uint64_t replay[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(bench.cpu, words);
    cons32_cpu_save(fork.cpu, replay);
    assert(words[LATCH_WORD] == 9 && memcmp(words, replay, sizeof words) == 0);
    assert(cons32_cpu_restore(fork.cpu, words));
    words[LATCH_WORD] = UINT64_C(0x100000000);
    assert(!cons32_cpu_restore(fork.cpu, words));
    assert(bench_observe(&fork, CONS32_CLOCK_HIGH_LATCH) == 9);
    cons32_cpu_reset(fork.cpu);
    assert(bench_observe(&fork, CONS32_CLOCK_HIGH_LATCH) == 0);
    assert(bench_observe(&fork, CONS32_BUS_PROFILE) == CONS32_BUS_PROFILE_V5_1);
    bench_free(&fork);
    bench_free(&bench);
}

static void suppressed_sample_and_index_checks(void)
{
    Program program;
    program_init(&program);
    emit(&program, write_latch(M_ONE));
    Microinstruction suppressed = read_clock(15, 1);
    suppressed.seq = SEQ_TRAP;
    suppressed.target = 23;
    emit(&program, suppressed);

    Bench bench;
    bench_init_profile(&bench, &program, CONS32_BUS_PROFILE_V5_1);
    assert(run_edges(&bench, 2) == 2);
    uint64_t words[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(bench.cpu, words);
    words[CLOCK_WORD] = UINT64_C(0x0000000800000010);
    assert(cons32_cpu_restore(bench.cpu, words));
    assert(run_edges(&bench, 1) == 1 && bench_observe(&bench, CONS32_FAULT) == CONS32_MICRO_TRAP);
    assert(bench_observe(&bench, CONS32_CLOCK_HIGH_LATCH) == 1 && bench_a(&bench, 1) == 0);
    assert(cons32_cpu_write_control(bench.cpu, 4, mw(read_clock(16, 1))));
    assert(!cons32_cpu_write_control(bench.cpu, 4,
                                     mw(to(word(ALU_PASS_M, L_A, 16, M_ONE), DEST_M_SPACE, 29))));
    assert(!cons32_cpu_load_program_profile(bench.cpu, program.control, program.dispatch, 0));

    program_init(&program);
    assert(cons32_cpu_load_program(bench.cpu, program.control, program.dispatch));
    cons32_cpu_save(bench.cpu, words);
    assert(words[LATCH_WORD] == 0 && bench_observe(&bench, CONS32_CLOCK_HIGH_LATCH) == 0);
    words[LATCH_WORD] = 1;
    assert(!cons32_cpu_restore(bench.cpu, words));
    bench_free(&bench);
}

void test_clock_context(void)
{
    spill_stalls_sampling_until_retirement();
    suppressed_sample_and_index_checks();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
