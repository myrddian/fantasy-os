/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_refresh_test.h"

#include <string.h>

/*
 * CPU block v8 (spec/snapshots/format-v19.md): the eight words after the v7 block. The indices
 * are written from the specification and not from the implementation.
 */
enum {
    W_PROFILE = 41,
    W_FAULT_CONTROL = 45,
    W_DISPATCH = 432,
    W_CONTROL = 1456,
    W_LIST = 5552,
    W_V7_END = 6016,
    W_CONTRACT = 6016,
    W_REFRESH_AGE = 6017,
    W_RESERVED = 6018,
    WORDS = 6024
};

static void abi_version(void)
{
    assert(cons32_cpu_abi_version() == 22 && CONS32_ABI_VERSION == 22);
    assert(CONS32_CPU_SNAPSHOT_WORDS == WORDS);
}

/* The v7 words of a CPU that has only been created: both stores unloaded, everything else zero. */
static void expect_reset_v7_words(const uint64_t *words)
{
    for (uint32_t i = 0; i < W_V7_END; i++) {
        uint64_t expected = 0;
        if (i == W_PROFILE || i == W_FAULT_CONTROL) {
            expected = 1;
        } else if (i >= W_DISPATCH && i < W_CONTROL) {
            expected = CONS32_DISPATCH_UNSET;
        } else if (i >= W_CONTROL && i < W_LIST) {
            expected = MICRO_HALT_WORD;
        }
        assert(words[i] == expected);
    }
}

static void expect_reserved_zero(const uint64_t *words)
{
    for (uint32_t i = W_RESERVED; i < WORDS; i++) {
        assert(words[i] == 0);
    }
}

static void block_v8_save(void)
{
    static uint64_t words[WORDS], v8[WORDS];
    void *cpu = calloc(1, cons32_cpu_size());
    assert(cpu != NULL);
    cons32_cpu_init(cpu);
    memset(words, 0xff, sizeof words);
    cons32_cpu_save(cpu, words);
    expect_reset_v7_words(words);
    assert(words[W_CONTRACT] == 8 && words[W_REFRESH_AGE] == 0);
    expect_reserved_zero(words);
    free(cpu);

    /* 70 bus-free edges: a free refresh on the edge of age 64, then six more. */
    Bench bench, twin;
    park_bench(&bench, 9);
    park_bench(&twin, 8);
    for (uint32_t i = 0; i < 70; i++) {
        refresh_edge(&bench, true);
        refresh_edge(&twin, true);
    }
    assert(refresh_cpu(&bench)->exec.phase == CONS32_INTERRUPT_WAIT);
    cons32_cpu_save(bench.cpu, words);
    cons32_cpu_save(twin.cpu, v8);
    assert(words[W_CONTRACT] == 9 && words[W_REFRESH_AGE] == 6);
    assert(v8[W_CONTRACT] == 8 && v8[W_REFRESH_AGE] == 0);
    expect_reserved_zero(words);
    /* The v7 words do not depend on the contract of a parked CPU. */
    assert(memcmp(words, v8, W_V7_END * sizeof *words) == 0);
    bench_free(&bench);
    bench_free(&twin);
}

static void expect_refused(const Bench *target, const uint64_t *good, uint32_t index, uint64_t value)
{
    static uint64_t words[WORDS];
    uint32_t size = cons32_cpu_size();
    unsigned char *before = malloc(size);
    assert(before != NULL);
    memcpy(words, good, sizeof words);
    words[index] = value;
    memcpy(before, target->cpu, size);
    assert(cons32_cpu_restore(target->cpu, words) == 0);
    assert(memcmp(before, target->cpu, size) == 0);
    free(before);
}

static void expect_restores(const Bench *target, const uint64_t *good, uint32_t index, uint64_t value)
{
    static uint64_t words[WORDS], again[WORDS];
    memcpy(words, good, sizeof words);
    words[index] = value;
    assert(cons32_cpu_restore(target->cpu, words) == 1);
    cons32_cpu_save(target->cpu, again);
    assert(memcmp(words, again, sizeof words) == 0);
}

/* Parks a CPU for 70 edges and saves it. The bench stays live for the caller to free. */
static void parked_block(Bench *bench, uint32_t contract, uint64_t *words)
{
    park_bench(bench, contract);
    for (uint32_t i = 0; i < 70; i++) {
        refresh_edge(bench, true);
    }
    cons32_cpu_save(bench->cpu, words);
}

static void block_v8_restore(void)
{
    static uint64_t nine[WORDS], eight[WORDS];
    Bench source, old, target;
    parked_block(&source, 9, nine);
    parked_block(&old, 8, eight);
    Program program;
    park_program(&program);
    bench_init(&target, &program);

    /* The target takes the contract of the block, and the list engine's selection with it. */
    expect_restores(&target, nine, W_REFRESH_AGE, 6);
    assert(bench_observe(&target, CONS32_BUS_CONTRACT) == 9);
    assert(bench_observe(&target, CONS32_REFRESH_AGE) == 6);
    assert(refresh_cpu(&target)->list.graphics_v2);
    expect_refused(&target, nine, W_CONTRACT, 7);
    expect_refused(&target, nine, W_CONTRACT, 10);
    expect_refused(&target, nine, W_CONTRACT, 0);
    expect_refused(&target, nine, W_REFRESH_AGE, 115);
    expect_refused(&target, nine, W_REFRESH_AGE, UINT64_C(1) << 32);
    expect_refused(&target, nine, W_REFRESH_AGE, UINT64_C(1) << 32 | 6);
    expect_refused(&target, nine, W_RESERVED, 1);
    expect_refused(&target, nine, WORDS - 1, 1);
    expect_refused(&target, eight, W_REFRESH_AGE, 1);
    expect_restores(&target, nine, W_REFRESH_AGE, 114);
    expect_restores(&target, nine, W_REFRESH_AGE, 0);

    expect_restores(&target, eight, W_REFRESH_AGE, 0);
    assert(bench_observe(&target, CONS32_BUS_CONTRACT) == 8);
    assert(!refresh_cpu(&target)->list.graphics_v2);
    bench_free(&source);
    bench_free(&old);
    bench_free(&target);
}

/* Ruling H3: a block in the reset state has made no edge, so its REFRESH_AGE is zero. */
static void reset_block_age(void)
{
    static uint64_t words[WORDS];
    Program program;
    park_program(&program);
    Bench bench, target;
    refresh_bench(&bench, &program, 9);
    bench_init(&target, &program);
    cons32_cpu_save(bench.cpu, words);
    assert(words[W_CONTRACT] == 9 && words[W_REFRESH_AGE] == 0);
    expect_restores(&target, words, W_REFRESH_AGE, 0);
    expect_refused(&target, words, W_REFRESH_AGE, 1);
    bench_free(&bench);
    bench_free(&target);
}

static void restore_zeroes_counters(void)
{
    static uint64_t words[WORDS];
    Bench source, target;
    parked_block(&source, 9, words);
    assert(bench_observe(&source, CONS32_REFRESH_EDGES) == 1);
    park_bench(&target, 9);
    Cpu *cpu = target.cpu;
    for (uint32_t i = 0; i < 200; i++) {
        refresh_edge(&target, true);
    }
    cpu->refresh_stall_edges = 5;
    assert(bench_observe(&target, CONS32_REFRESH_EDGES) == 3);
    assert(bench_observe(&target, CONS32_IDLE_EDGES) != 0);
    assert(cons32_cpu_restore(target.cpu, words) == 1);
    assert(bench_observe(&target, CONS32_REFRESH_EDGES) == 0);
    assert(bench_observe(&target, CONS32_REFRESH_STALL_EDGES) == 0);
    assert(bench_observe(&target, CONS32_IDLE_EDGES) == 0);
    assert(bench_observe(&target, CONS32_REFRESH_AGE) == 6);
    bench_free(&source);
    bench_free(&target);
}

/*
 * Ruling H3, for a bench that has reached a state only bus memory v8 has: the saved block names
 * contract 8, holds value in word index and restores, and the same words under contract 9 are
 * refused. The bench is left as it was.
 */
void snapshot_contract_9_refuses(const Bench *bench, uint32_t index, uint64_t value)
{
    static uint64_t words[WORDS], again[WORDS];
    void *fork = calloc(1, cons32_cpu_size());
    assert(fork != NULL);
    cons32_cpu_init(fork);
    cons32_cpu_save(bench->cpu, words);
    assert(words[W_CONTRACT] == 8 && words[index] == value);
    assert(cons32_cpu_restore(fork, words) == 1);
    cons32_cpu_save(fork, again);
    assert(memcmp(words, again, sizeof words) == 0);
    Bench target = {.cpu = fork};
    expect_refused(&target, words, W_CONTRACT, 9);
    free(fork);
}

void test_snapshot_v8(void)
{
    abi_version();
    block_v8_save();
    block_v8_restore();
    reset_block_age();
    restore_zeroes_counters();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
