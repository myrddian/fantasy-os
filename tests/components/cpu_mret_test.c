/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_program.h"

/*
 * ABI v7: M-space DEST 28, MRET_CLEAR, empties the micro-return stack at the end of its
 * microword. The microprograms below call from 0 into 10 and from 10 into 20, so the microword at
 * 20 runs with return depth 2. Vectors 1-7 hold HALT.
 */
enum { FIRST = 10, SECOND = 20, AFTER = 30 };

static Microinstruction call(uint32_t target)
{
    return (Microinstruction){.seq = SEQ_CALL, .target = target};
}

static Microinstruction clear(Microinstruction w)
{
    return to(w, DEST_M_SPACE, DEST_MRET_CLEAR);
}

/* Runs to the edge on which the microword at SECOND is in the MIR with depth 2. */
static void start(Bench *bench, Microinstruction at_second)
{
    Program program;
    program_init(&program);
    program.control[0] = mw(call(FIRST));
    program.control[FIRST] = mw(call(SECOND));
    program.control[SECOND] = mw(at_second);
    bench_init(bench, &program);
    assert(run_edges(bench, 3) == 3);
    assert(bench_observe(bench, CONS32_MICRO_PC) == SECOND);
    assert(bench_observe(bench, CONS32_RETURN_DEPTH) == 2);
}

static void mret_decode(void)
{
    Microinstruction out;
    assert(cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 28)), &out));
    assert(out.dest == DEST_MRET_CLEAR);
    assert(!cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 29)), &out));
}

/* The clear retires on edge 4 and the HALT after it on 5. A snapshot with depth 0 restores. */
static void mret_clears(void)
{
    Bench bench;
    start(&bench, clear(word(ALU_PASS_M, L_A, 0, M_FOUR)));
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == SECOND + 1);
    assert(bench_observe(&bench, CONS32_RETURN_DEPTH) == 0);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 5);

    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(words);
    cons32_cpu_save(bench.cpu, words);
    assert(cons32_cpu_restore(bench.cpu, words) == 1);
    assert(bench_observe(&bench, CONS32_RETURN_DEPTH) == 0);
    free(words);
    bench_free(&bench);

    /* With CALL in the same microword, the clear comes after the push: the call cannot return. */
    Microinstruction jump = clear(call(AFTER));
    start(&bench, jump);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == AFTER);
    assert(bench_observe(&bench, CONS32_RETURN_DEPTH) == 0);
    bench_free(&bench);
}

/* A microword suppressed by vector 1 or by its own Memory_Error keeps the return stack. */
static void mret_suppressed(void)
{
    Bench bench;
    start(&bench, with_stack(clear(word(ALU_PASS_L, L_A, 0, M_ZERO)), STACK_POP));
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 1);
    assert(bench_observe(&bench, CONS32_RETURN_DEPTH) == 2);
    bench_free(&bench);

    Microinstruction unmapped = clear(word(ALU_DEPOSIT, L_A, 0, M_ONE));
    unmapped.position = 24;
    unmapped.width = 1;
    unmapped.mem = MEM_LOAD;
    start(&bench, unmapped);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FAULTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_MEMORY_ERROR);
    assert(bench_observe(&bench, CONS32_RETURN_DEPTH) == 2);
    bench_free(&bench);
}

void test_mret(void)
{
    mret_decode();
    mret_clears();
    mret_suppressed();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
