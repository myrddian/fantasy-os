/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#define WORKER_SPINS 400000u
#define PAIR_BYTES 8u
#define REASON_DIVIDE 9u

static volatile uint32_t ready[2];
static volatile uint32_t revisits[2];
static volatile int zero;
static volatile int quotient;

static bool tuple_is(uint32_t base, uint32_t cursor, uint32_t limit)
{
    return __builtin_rdctx(8) == base && __builtin_rdctx(9) == cursor && __builtin_rdctx(10) == limit;
}

static bool tuple_is_empty(void)
{
    uint32_t empty = RAM_END - STACK_SLOTS_BYTES;

    return tuple_is(empty, empty, empty);
}

bool test_code_runs(void)
{
    KMemInfo baseline;
    KMemInfo during;
    uint32_t lowest;
    uint32_t code;
    uint32_t data;
    bool untouched;

    CHECK(MemInfo(&baseline) == 0);
    CHECK(PagesTakeCode(0) == 0 && PagesTakeCode(baseline.pool_pages_total + 1u) == 0);
    kernel_lock();
    lowest = pool_take_low(2);
    if (lowest != 0) {
        PagesFree(lowest, 2);
    }
    code = PagesTakeCode(2);
    data = PagesTake(1);
    kernel_unlock();

    CHECK(lowest != 0 && code == lowest && data > code + PAGE_SIZE);
    CHECK(MemInfo(&during) == 0 && during.code_pages_used == baseline.code_pages_used + 2u);
    CHECK(during.pool_pages_used == baseline.pool_pages_used + 3u);
    CHECK(PairArenaConfigure(code) == KERR_INVALID && tuple_is_empty());
    PagesGive(code);
    PagesGive(data);

    untouched = MemInfo(&during) == 0 && during.code_pages_used == baseline.code_pages_used &&
                during.pool_pages_used == baseline.pool_pages_used &&
                during.pool_largest_free_run == baseline.pool_largest_free_run;
    CHECK(untouched);
    CHECK(PagesTakeCode(2) == code);
    PagesGive(code);
    return true;
}

static void pair_worker(uint32_t index)
{
    uint32_t tuple[3];
    uint32_t run = PagesTake(index + 1u);
    uint32_t limit = run + (index + 1u) * PAGE_SIZE;
    uint32_t cursor = run + PAIR_BYTES;
    uint32_t other = 1u - index;
    uint32_t spins = 0;

    if (!tuple_is_empty() || run == 0 || PairArenaConfigure(run) != 0 ||
        !tuple_is(run, limit, limit)) {
        TaskExit(2);
    }
    tuple[0] = run;
    tuple[1] = cursor;
    tuple[2] = limit;
    __builtin_pairset(tuple);
    ready[index] = 1;

    /* Neither worker yields while reaching this barrier: reaching it from both tasks requires
     * the real timer to switch between two different live tuples. */
    while (!ready[other] && spins++ < WORKER_SPINS) {
    }
    if (!ready[other] || !tuple_is(run, cursor, limit)) {
        TaskExit(3);
    }
    revisits[index] = 1;
    TaskYield();
    if (!tuple_is(run, cursor, limit)) {
        TaskExit(4);
    }
    if (index == 0) {
        if (PairArenaConfigure(0) != 0 || !tuple_is_empty()) {
            TaskExit(5);
        }
        PagesGive(run);
    }
    /* Worker 1 exits with its binding and run still live. */
}

static void first_worker(void)
{
    pair_worker(0);
}

static void second_worker(void)
{
    pair_worker(1);
}

bool test_pair_context(void)
{
    LoadSnapshot baseline;
    int32_t first;
    int32_t second;

    load_snapshot(&baseline);
    ready[0] = 0;
    ready[1] = 0;
    revisits[0] = 0;
    revisits[1] = 0;
    first = TaskSpawnFn(first_worker, "pair first", TASK_BACKGROUND, 1);
    second = TaskSpawnFn(second_worker, "pair second", TASK_BACKGROUND, 1);
    CHECK(first > 0 && second > 0);
    CHECK(TaskWait(first) == 0 && TaskWait(second) == 0);
    CHECK(revisits[0] == 1u && revisits[1] == 1u && tuple_is_empty());
    CHECK(load_unchanged(&baseline));
    return true;
}

static void trap_with_pair(void)
{
    uint32_t run = PagesTake(1);

    if (run == 0 || PagesTakeCode(1) == 0 || PairArenaConfigure(run) != 0) {
        TaskExit(2);
    }
    quotient = 1 / zero;
}

bool test_pair_trap(void)
{
    LoadSnapshot baseline;
    uint32_t sequence = kernel_crash_record[0];
    int32_t id;

    load_snapshot(&baseline);
    id = TaskSpawnFn(trap_with_pair, "pair trap", TASK_BACKGROUND, 1);
    CHECK(id > 0 && TaskWait(id) == -1);
    CHECK(kernel_crash_record[0] == sequence + 1u && kernel_crash_record[6] == REASON_DIVIDE);
    CHECK(tuple_is_empty() && task_get((uint32_t)id)->pair_base == 0 && load_unchanged(&baseline));
    return true;
}

bool test_pair_pins(void)
{
    LoadSnapshot baseline;
    int32_t id;

    load_snapshot(&baseline);
    id = TaskRun("/BIN/TST/PAIRPIN", TASK_INTERACTIVE);
    CHECK(id > 0 && TaskWait(id) == 0);
    CHECK(load_unchanged(&baseline));
    return true;
}

bool test_pair_foreign(void)
{
    typedef int (*ForeignCall)(void);
    LoadSnapshot baseline;
    KMemInfo loaded;
    KMemInfo during;
    int32_t id;
    uint32_t own;
    uint32_t end;
    ForeignCall call;

    load_snapshot(&baseline);
    id = TaskRun("/BIN/TST/PAIRLIB", TASK_INTERACTIVE);
    CHECK(id > 0);
    call = (ForeignCall)SymLookup("PairForeign");
    CHECK(call != NULL);
    own = PagesTake(1);
    CHECK(own != 0 && PairArenaConfigure(own) == 0);
    end = own + PAGE_SIZE;
    CHECK(MemInfo(&loaded) == 0 && call() == 0 && tuple_is(own, end, end));
    CHECK(MemInfo(&during) == 0 && during.code_pages_used == loaded.code_pages_used + 2u &&
          during.pool_pages_used == loaded.pool_pages_used + 3u);
    CHECK(PairArenaConfigure(0) == 0 && tuple_is_empty());
    PagesGive(own);
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    baseline.symbols++; /* PairForeign's withdrawn entry stays in the symbol table. */
    CHECK(load_unchanged(&baseline));
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
